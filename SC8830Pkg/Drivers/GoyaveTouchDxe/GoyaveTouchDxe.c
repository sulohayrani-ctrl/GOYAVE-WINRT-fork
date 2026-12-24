/** @file
  Poll the Goyave touchscreen over SC8830 I2C1 and expose UEFI pointer input.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <PiDxe.h>
#include <Uefi.h>
#include <Guid/GoyaveTouchHandoff.h>
#include <Library/HobLib.h>
#include <Guid/EventGroup.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/AbsolutePointer.h>
#include <Protocol/DevicePath.h>
#include <Protocol/SimpleTextIn.h>
#include <Protocol/SimpleTextInEx.h>
#include <Protocol/SprdGpio.h>

#include "../SprdI2CDxe/I2C.h"
#include "TouchReport.h"
#include "TouchPower.h"

#define I2C1_BASE     0x70600000U
#define TOUCH_IRQ_PIN 82U
#define BT532_ADDR    0x20U
#define MMS_ADDR      0x48U
#define MIP_RESOLUTION 0x0110U
#define MIP_PACKET     0x0210U
#define MIP_READY      0x0600U
#define MIP_READY_OK   0xa0U

STATIC SPRD_GPIO                   *mGpio;
STATIC UINT8                       mAddress;
STATIC UINT8                       mMelfasId;
STATIC BOOLEAN                     mMms449;
STATIC EFI_STATUS                  mMipProbeStatus;
STATIC UINT16                      mMmsMaxX;
STATIC UINT16                      mMmsMaxY;
STATIC UINT16                      mRawWidth;
STATIC UINT16                      mRawHeight;
STATIC UINT8                       mNodesX;
STATIC UINT8                       mNodesY;
STATIC UINT8                       mReadyCode = 0xff;
STATIC BOOLEAN                     mGeometryFromDt;
STATIC UINTN                       mBtMode;
STATIC EFI_EVENT                   mPollEvent;
STATIC TOUCH_POINT                 mStart;
STATIC TOUCH_POINT                 mLast;
STATIC EFI_ABSOLUTE_POINTER_STATE  mState;
STATIC EFI_INPUT_KEY               mKey;
STATIC BOOLEAN                     mPointerPending;
STATIC BOOLEAN                     mTouching;
STATIC BOOLEAN                     mSuppressGesture;

STATIC struct {
  EFI_KEY_DATA          Data;
  EFI_KEY_NOTIFY_FUNCTION Notify;
} mNotifications[8];

STATIC EFI_ABSOLUTE_POINTER_MODE mMode = { 0, 0, 0, TOUCH_MAX_X, TOUCH_MAX_Y, 0, 0 };

#pragma pack(1)
STATIC struct {
  VENDOR_DEVICE_PATH        Vendor;
  EFI_DEVICE_PATH_PROTOCOL  End;
} mPath = {
  {
    { HARDWARE_DEVICE_PATH, HW_VENDOR_DP, { sizeof (VENDOR_DEVICE_PATH), 0 } },
    { 0x720ed447, 0x0bbd, 0x4f9f, { 0xa2, 0x42, 0x09, 0xb5, 0xf3, 0xf0, 0x7d, 0x8b } }
  },
  { END_DEVICE_PATH_TYPE, END_ENTIRE_DEVICE_PATH_SUBTYPE, { sizeof (EFI_DEVICE_PATH_PROTOCOL), 0 } }
};
#pragma pack()

STATIC EFI_STATUS
I2cCommand (
  IN UINT32  Command,
  OUT UINT8  *Data OPTIONAL
  )
{
  UINT32  Result;
  UINTN   Retry;

  MmioWrite32 (I2C1_BASE + I2C_CMD, Command);
  for (Retry = 0; Retry < 500; Retry++) {
    Result = MmioRead32 (I2C1_BASE + I2C_CMD);
    if (((Result & I2C_CMD_BUSY) == 0) &&
        ((MmioRead32 (I2C1_BASE + I2C_CTL) & I2CCTL_INT) != 0)) {
      MmioWrite32 (I2C1_BASE + I2C_CMD, (Result & I2C_CMD_DATA) | I2C_CMD_INT_ACK);
      if (Data != NULL) {
        *Data = (UINT8)(Result >> 8);
      }
      return (((Command & I2C_CMD_WRITE) != 0) && ((Result & I2C_CMD_ACK) != 0))
             ? EFI_NO_RESPONSE : EFI_SUCCESS;
    }
    MicroSecondDelay (2);
  }
  return EFI_TIMEOUT;
}

STATIC EFI_STATUS
ReadI2cBytes (
  IN UINT8 Address,
  OUT UINT8 *Data,
  IN UINTN Size
  )
{
  EFI_STATUS Status = I2cCommand ((Address << 9) | BIT8 | I2C_CMD_START | I2C_CMD_WRITE, NULL);
  for (UINTN Index = 0; (Index < Size) && !EFI_ERROR (Status); Index++) {
    Status = I2cCommand (
               I2C_CMD_READ | ((Index + 1 == Size) ? I2C_CMD_STOP | I2C_CMD_TX_ACK : 0),
               &Data[Index]
               );
  }
  if (EFI_ERROR (Status)) {
    I2cCommand (I2C_CMD_STOP, NULL);
  }
  return Status;
}

STATIC EFI_STATUS
TouchTransfer (
  IN UINT8   Address,
  IN UINT16  Register,
  OUT UINT8  *Data OPTIONAL,
  IN UINTN   Size
  )
{
  EFI_STATUS  Status;
  BOOLEAN     WideRegister;
  BOOLEAN     MipRegister;

  WideRegister = (Address == BT532_ADDR);
  MipRegister = (Address == MMS_ADDR) && (Register > 0xff);
  Status = I2cCommand ((Address << 9) | I2C_CMD_START | I2C_CMD_WRITE, NULL);
  if (!EFI_ERROR (Status)) {
    Status = I2cCommand ((MipRegister ? (Register & 0xff00U) : ((Register & 0xffU) << 8)) |
                         I2C_CMD_WRITE, NULL);
  }
  if (WideRegister && !EFI_ERROR (Status)) {
    // Zinitix uses a separate read transaction after writing its LE register.
    Status = I2cCommand ((Register & 0xff00U) | I2C_CMD_WRITE | I2C_CMD_STOP, NULL);
    if (!EFI_ERROR (Status)) {
      MicroSecondDelay (50);
    }
  }
  if (MipRegister && !EFI_ERROR (Status)) {
    // MMS449 uses bank then register, followed by a repeated start.
    Status = I2cCommand (((Register & 0xffU) << 8) | I2C_CMD_WRITE, NULL);
  }
  if ((Size != 0) && !EFI_ERROR (Status)) {
    return ReadI2cBytes (Address, Data, Size);
  }
  if (EFI_ERROR (Status)) {
    I2cCommand (I2C_CMD_STOP, NULL);
  }
  return Status;
}

STATIC TOUCH_REPORT
ReadTouch (
  OUT TOUCH_POINT  *Point
  )
{
  UINT8    Data[44];
  UINT8    Size;
  BOOLEAN  ReadOk;

  if (mAddress == BT532_ADDR) {
    Size = (mBtMode == 2) ? 44 : 34;
    ReadOk = !EFI_ERROR (TouchTransfer (mAddress, 0x80, Data, Size));
    if (EFI_ERROR (TouchTransfer (mAddress, 0x03, NULL, 0)) || !ReadOk) {
      return TouchCancel;
    }
    return DecodeBt532 (Data, Size, mBtMode, Point);
  }

  if (mMms449) {
    UINT8 Packet[128];
    // Follow the vendor sequence: read header and first record together,
    // then continue from the device's current read position.
    if (EFI_ERROR (TouchTransfer (MMS_ADDR, MIP_PACKET, Packet, 7))) {
      mMelfasId = 0;
      return TouchCancel;
    }
    Size = Packet[0] & 0x7f;
    if (Size > 6 && EFI_ERROR (ReadI2cBytes (MMS_ADDR, Packet + 7, Size - 6))) {
      mMelfasId = 0;
      return TouchCancel;
    }
    return DecodeMms449 (Packet[0], Packet + 1, Size, mMmsMaxX, mMmsMaxY, &mMelfasId, Point);
  }

  if (EFI_ERROR (TouchTransfer (mAddress, 0x0f, &Size, 1))) {
    mMelfasId = 0;
    return TouchCancel;
  }
  if (Size == 0) {
    return TouchNoReport;
  }
  if ((Size > sizeof (Data)) || EFI_ERROR (TouchTransfer (mAddress, 0x10, Data, Size))) {
    mMelfasId = 0;
    return TouchCancel;
  }
  return DecodeMelfas (Data, Size, &mMelfasId, Point);
}

STATIC VOID
NotifyGesture (
  IN EFI_INPUT_KEY  Key
  )
{
  UINTN        Index;
  EFI_KEY_DATA Data = { Key, { EFI_SHIFT_STATE_VALID, EFI_TOGGLE_STATE_VALID } };

  for (Index = 0; Index < ARRAY_SIZE (mNotifications); Index++) {
    if ((mNotifications[Index].Notify != NULL) &&
        (mNotifications[Index].Data.Key.ScanCode == Key.ScanCode) &&
        (mNotifications[Index].Data.Key.UnicodeChar == Key.UnicodeChar) &&
        ((mNotifications[Index].Data.KeyState.KeyShiftState & ~EFI_SHIFT_STATE_VALID) == 0) &&
        ((mNotifications[Index].Data.KeyState.KeyToggleState & ~EFI_TOGGLE_STATE_VALID) == 0)) {
      mNotifications[Index].Notify (&Data);
    }
  }
}

STATIC VOID EFIAPI
PollTouch (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  TOUCH_POINT   Point;
  TOUCH_REPORT  Report;
  EFI_INPUT_KEY Gesture;

  if (mGpio->Get (TOUCH_IRQ_PIN) != 0) {
    return;
  }

  Report = ReadTouch (&Point);
  if (Report == TouchContact) {
    if (!mTouching) {
      mStart = Point;
      mTouching = TRUE;
    }
    mLast = Point;
    mState.CurrentX = Point.X;
    mState.CurrentY = Point.Y;
    mState.ActiveButtons = EFI_ABSP_TouchActive;
    mPointerPending = TRUE;
  } else if (Report == TouchCancel) {
    mSuppressGesture = TRUE;
    if (mTouching) {
      // Move the canceled release outside the tap targets.
      mState.CurrentX = TOUCH_MAX_X;
      mState.CurrentY = TOUCH_MAX_Y;
      mState.ActiveButtons = 0;
      mPointerPending = TRUE;
      mTouching = FALSE;
    }
  } else if (Report == TouchRelease) {
    if (mTouching) {
      mState.ActiveButtons = 0;
      mPointerPending = TRUE;
      mTouching = FALSE;
      Gesture = TouchNavigationKey (mStart, mLast);
      if (!mSuppressGesture && (mKey.ScanCode == SCAN_NULL) && (mKey.UnicodeChar == CHAR_NULL)) {
        mKey = Gesture;
        if ((Gesture.ScanCode != SCAN_NULL) || (Gesture.UnicodeChar != CHAR_NULL)) {
          NotifyGesture (Gesture);
        }
      }
    }
    mSuppressGesture = FALSE;
  }
}

STATIC VOID EFIAPI
NotifyWait (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  if ((Context != NULL) ? mPointerPending : (mKey.ScanCode != SCAN_NULL || mKey.UnicodeChar != CHAR_NULL)) {
    gBS->SignalEvent (Event);
  }
}

STATIC EFI_STATUS EFIAPI
ResetPointer (
  IN EFI_ABSOLUTE_POINTER_PROTOCOL  *This,
  IN BOOLEAN                        ExtendedVerification
  )
{
  EFI_TPL Tpl = gBS->RaiseTPL (TPL_NOTIFY);
  mPointerPending = FALSE;
  gBS->RestoreTPL (Tpl);
  return EFI_SUCCESS;
}

STATIC EFI_STATUS EFIAPI
GetPointer (
  IN EFI_ABSOLUTE_POINTER_PROTOCOL  *This,
  OUT EFI_ABSOLUTE_POINTER_STATE    *State
  )
{
  EFI_STATUS Status;
  EFI_TPL    Tpl;

  if (State == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Tpl = gBS->RaiseTPL (TPL_NOTIFY);
  Status = EFI_NOT_READY;
  if (mPointerPending) {
    *State = mState;
    mPointerPending = FALSE;
    Status = EFI_SUCCESS;
  }
  gBS->RestoreTPL (Tpl);
  return Status;
}

STATIC EFI_STATUS EFIAPI
ResetKeyboard (
  IN EFI_SIMPLE_TEXT_INPUT_PROTOCOL  *This,
  IN BOOLEAN                         ExtendedVerification
  )
{
  EFI_TPL Tpl = gBS->RaiseTPL (TPL_NOTIFY);
  mKey.ScanCode = SCAN_NULL;
  mKey.UnicodeChar = CHAR_NULL;
  gBS->RestoreTPL (Tpl);
  return EFI_SUCCESS;
}

STATIC EFI_STATUS EFIAPI
ReadKey (
  IN EFI_SIMPLE_TEXT_INPUT_PROTOCOL  *This,
  OUT EFI_INPUT_KEY                  *Key
  )
{
  EFI_STATUS Status;
  EFI_TPL    Tpl;

  if (Key == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Status = EFI_NOT_READY;
  Tpl = gBS->RaiseTPL (TPL_NOTIFY);
  if ((mKey.ScanCode != SCAN_NULL) || (mKey.UnicodeChar != CHAR_NULL)) {
    *Key = mKey;
    mKey.ScanCode = SCAN_NULL;
    mKey.UnicodeChar = CHAR_NULL;
    Status = EFI_SUCCESS;
  }
  gBS->RestoreTPL (Tpl);
  return Status;
}

STATIC EFI_STATUS EFIAPI
ResetKeyboardEx (
  IN EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL  *This,
  IN BOOLEAN                            ExtendedVerification
  )
{
  return ResetKeyboard (NULL, ExtendedVerification);
}

STATIC EFI_STATUS EFIAPI
ReadKeyEx (
  IN EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL  *This,
  OUT EFI_KEY_DATA                     *KeyData
  )
{
  if (KeyData == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  KeyData->KeyState.KeyShiftState = EFI_SHIFT_STATE_VALID;
  KeyData->KeyState.KeyToggleState = EFI_TOGGLE_STATE_VALID;
  return ReadKey (NULL, &KeyData->Key);
}

STATIC EFI_STATUS EFIAPI
SetKeyState (
  IN EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL  *This,
  IN EFI_KEY_TOGGLE_STATE               *State
  )
{
  return EFI_UNSUPPORTED;
}

STATIC EFI_STATUS EFIAPI
RegisterGesture (
  IN EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL  *This,
  IN EFI_KEY_DATA                      *KeyData,
  IN EFI_KEY_NOTIFY_FUNCTION           Notify,
  OUT VOID                             **Handle
  )
{
  UINTN    Index;
  UINTN    FreeIndex;
  EFI_TPL  Tpl;

  if ((KeyData == NULL) || (Notify == NULL) || (Handle == NULL)) {
    return EFI_INVALID_PARAMETER;
  }

  FreeIndex = ARRAY_SIZE (mNotifications);
  Tpl = gBS->RaiseTPL (TPL_NOTIFY);
  for (Index = 0; Index < ARRAY_SIZE (mNotifications); Index++) {
    if ((mNotifications[Index].Notify == Notify) &&
        (mNotifications[Index].Data.Key.ScanCode == KeyData->Key.ScanCode) &&
        (mNotifications[Index].Data.Key.UnicodeChar == KeyData->Key.UnicodeChar) &&
        (mNotifications[Index].Data.KeyState.KeyShiftState == KeyData->KeyState.KeyShiftState) &&
        (mNotifications[Index].Data.KeyState.KeyToggleState == KeyData->KeyState.KeyToggleState)) {
      FreeIndex = Index;
      break;
    }
    if ((mNotifications[Index].Notify == NULL) && (FreeIndex == ARRAY_SIZE (mNotifications))) {
      FreeIndex = Index;
    }
  }

  if (FreeIndex == ARRAY_SIZE (mNotifications)) {
    gBS->RestoreTPL (Tpl);
    return EFI_OUT_OF_RESOURCES;
  }
  mNotifications[FreeIndex].Data = *KeyData;
  mNotifications[FreeIndex].Notify = Notify;
  *Handle = &mNotifications[FreeIndex];
  gBS->RestoreTPL (Tpl);
  return EFI_SUCCESS;
}

STATIC EFI_STATUS EFIAPI
UnregisterGesture (
  IN EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL *This,
  IN VOID                             *Handle
  )
{
  UINTN    Index;
  EFI_TPL  Tpl;

  Tpl = gBS->RaiseTPL (TPL_NOTIFY);
  for (Index = 0; Index < ARRAY_SIZE (mNotifications); Index++) {
    if ((Handle == &mNotifications[Index]) && (mNotifications[Index].Notify != NULL)) {
      mNotifications[Index].Notify = NULL;
      gBS->RestoreTPL (Tpl);
      return EFI_SUCCESS;
    }
  }
  gBS->RestoreTPL (Tpl);
  return EFI_INVALID_PARAMETER;
}

STATIC EFI_ABSOLUTE_POINTER_PROTOCOL mPointer = { ResetPointer, GetPointer, NULL, &mMode };
STATIC EFI_SIMPLE_TEXT_INPUT_PROTOCOL mKeyboard = { ResetKeyboard, ReadKey, NULL };
STATIC EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL mKeyboardEx = {
  ResetKeyboardEx, ReadKeyEx, NULL, SetKeyState, RegisterGesture, UnregisterGesture
};

// The MELFAS DT attaches the panel at 0x48 on I2C1. Preserve the
// bootloader's I2C configuration for the OS when firmware polling ends.
STATIC UINT32 mI2cClock;
STATIC UINT32 mI2cControl;
STATIC UINT32 mI2cDivider0;
STATIC UINT32 mI2cDivider1;
#ifdef GOYAVE_MMS449_POWER
STATIC GOYAVE_TOUCH_POWER mPower;
#endif

STATIC VOID EFIAPI
RestoreTouchBus (
  IN EFI_EVENT Event,
  IN VOID *Context
  )
{
  MmioWrite32 (I2C1_BASE + I2C_CTL, 0);
  MmioWrite32 (I2C1_BASE + I2C_CLKD0, mI2cDivider0);
  MmioWrite32 (I2C1_BASE + I2C_CLKD1, mI2cDivider1);
  MmioWrite32 (I2C1_BASE + I2C_CTL, mI2cControl);
  if ((mI2cClock & GEN0_I2C1_EN) == 0) {
    MmioAnd32 (GR_GEN0, ~GEN0_I2C1_EN);
  }
#ifdef GOYAVE_MMS449_POWER
  // This callback already runs at TPL_NOTIFY at ExitBootServices.
  // On the failed initialization path the caller rolls it back first.
  if (Event != NULL) {
    RestoreMms449Rail (&mPower);
  }
#endif
}

STATIC BOOLEAN
ProbeMelfas (VOID)
{
  UINT8 Geometry[7];
  UINT8 Version[2];
  BOOLEAN GeometryOk = FALSE;
  mRawWidth = mRawHeight = mNodesX = mNodesY = 0;
  mReadyCode = 0xff;
  mGeometryFromDt = FALSE;
  mMipProbeStatus = TouchTransfer (MMS_ADDR, MIP_RESOLUTION, Geometry, sizeof (Geometry));
  if (!EFI_ERROR (mMipProbeStatus)) {
    mRawWidth = Geometry[0] | (Geometry[1] << 8);
    mRawHeight = Geometry[2] | (Geometry[3] << 8);
    mNodesX = Geometry[4];
    mNodesY = Geometry[5];
    GeometryOk = mRawWidth >= 128 && mRawWidth <= 4095 && mRawHeight >= 128 && mRawHeight <= 4095;
    BOOLEAN LargeX = mRawWidth == TOUCH_MAX_X || mRawWidth == TOUCH_MAX_X + 1;
    BOOLEAN SmallX = mRawWidth == TOUCH_MAX_Y || mRawWidth == TOUCH_MAX_Y + 1;
    BOOLEAN LargeY = mRawHeight == TOUCH_MAX_X || mRawHeight == TOUCH_MAX_X + 1;
    BOOLEAN SmallY = mRawHeight == TOUCH_MAX_Y || mRawHeight == TOUCH_MAX_Y + 1;

    // Some MMS449 units return the documented idle code 0x05 while
    // already reporting valid portrait geometry. The six-byte input
    // records remain usable; don't require 0xa0 for a known panel shape.
    if (((LargeX && SmallY) || (SmallX && LargeY)) &&
        mNodesX != 0 && mNodesX < 128 && mNodesY != 0 && mNodesY < 128) {
      mMmsMaxX = LargeX ? TOUCH_MAX_X : TOUCH_MAX_Y;
      mMmsMaxY = LargeY ? TOUCH_MAX_X : TOUCH_MAX_Y;
      mMms449 = TRUE;
      return TRUE;
    }
    mMipProbeStatus = EFI_UNSUPPORTED;
  }
  // Some MMS449 firmware reports different raw coordinates or no geometry.
  // Confirm the separate MIP ready register before interpreting those data.
  if (!EFI_ERROR (TouchTransfer (MMS_ADDR, MIP_READY, &mReadyCode, 1)) && mReadyCode == MIP_READY_OK) {
    if (GeometryOk) {
      mMmsMaxX = mRawWidth - 1;
      mMmsMaxY = mRawHeight - 1;
    }
#ifdef GOYAVE_SM_T116_1GB
    else {
      // This profile's MELFAS device tree describes a 1024x600 touch area.
      mMmsMaxX = TOUCH_MAX_X;
      mMmsMaxY = TOUCH_MAX_Y;
      mGeometryFromDt = TRUE;
      GeometryOk = TRUE;
    }
#endif
    if (GeometryOk) {
      mMipProbeStatus = EFI_SUCCESS;
      mMms449 = TRUE;
      return TRUE;
    }
  }
  return !EFI_ERROR (TouchTransfer (MMS_ADDR, 0xe1, Version, sizeof (Version))) &&
         ((Version[0] | Version[1]) != 0) && ((Version[0] & Version[1]) != 0xff);
}

EFI_STATUS EFIAPI
GoyaveTouchInitialize (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;
  EFI_HANDLE  Handle;
  UINT8       Data[2];
  EFI_EVENT   ExitEvent = NULL;
  EFI_HOB_GUID_TYPE *Hob = GetFirstGuidHob (&gGoyaveTouchHandoffGuid);
  GOYAVE_TOUCH_HANDOFF *Touch = (Hob != NULL && GET_GUID_HOB_DATA_SIZE (Hob) >= sizeof (*Touch)) ?
                                GET_GUID_HOB_DATA (Hob) : NULL;

  Status = gBS->LocateProtocol (&gSprdGpioProtocolGuid, NULL, (VOID **)&mGpio);
  if (EFI_ERROR (Status)) {
    if (Touch != NULL) {
      Touch->DriverStatus = Status;
    }
    return Status;
  }

  mI2cClock = MmioRead32 (GR_GEN0);
  MmioOr32 (GR_GEN0, GEN0_I2C1_EN);
  mI2cControl = MmioRead32 (I2C1_BASE + I2C_CTL);
  mI2cDivider0 = MmioRead32 (I2C1_BASE + I2C_CLKD0);
  mI2cDivider1 = MmioRead32 (I2C1_BASE + I2C_CLKD1);
  MmioWrite32 (I2C1_BASE + I2C_CTL, 0);
  MmioWrite32 (I2C1_BASE + I2C_CLKD0, ARM_CLK_26M / (4 * 100000) - 1);
  MmioWrite32 (I2C1_BASE + I2C_CLKD1, 0);
  MmioWrite32 (I2C1_BASE + I2C_CMD, I2C_CMD_INT_ACK);
  MmioWrite32 (I2C1_BASE + I2C_CTL, I2CCTL_EN | I2CCTL_IE);

#ifdef GOYAVE_SM_T116_1GB
  if (ProbeMelfas ()) {
    mAddress = MMS_ADDR;
  }
#endif
#ifdef GOYAVE_MMS449_POWER
  if (mAddress == 0) {
    EFI_TPL OldTpl = gBS->RaiseTPL (TPL_NOTIFY);
    Status = EnableMms449Rail (&mPower);
    gBS->RestoreTPL (OldTpl);
    if (Touch != NULL) {
      Touch->PowerStatus = Status;
    }
    if (!EFI_ERROR (Status) || Status == EFI_ALREADY_STARTED) {
      MicroSecondDelay (50000);
      if (ProbeMelfas () && mMms449) {
        mAddress = MMS_ADDR;
      }
    }
    if (mAddress == 0 && mPower.Changed) {
      OldTpl = gBS->RaiseTPL (TPL_NOTIFY);
      BOOLEAN Restored = RestoreMms449Rail (&mPower);
      gBS->RestoreTPL (OldTpl);
      if (!Restored && Touch != NULL) {
        Touch->PowerStatus = EFI_DEVICE_ERROR;
      }
    }
  }
#endif
  if (mAddress == 0 && !EFI_ERROR (TouchTransfer (BT532_ADDR, 0x12, Data, 2)) &&
      ((Data[0] | Data[1]) != 0) && ((Data[0] & Data[1]) != 0xff) &&
      !EFI_ERROR (TouchTransfer (BT532_ADDR, 0x10, Data, 2)) &&
      (Data[1] == 0) && ((Data[0] == 0) || (Data[0] == 2))) {
    mAddress = BT532_ADDR;
    mBtMode = Data[0];
  }
#ifndef GOYAVE_SM_T116_1GB
  if (mAddress == 0 && ProbeMelfas ()) {
    mAddress = MMS_ADDR;
  }
#endif
  if (Touch != NULL && mAddress != BT532_ADDR) {
    Touch->ProbeStatus = mMipProbeStatus;
    Touch->Mip = mMms449;
    Touch->GeometryFromDt = mGeometryFromDt;
    Touch->RawWidth = mRawWidth;
    Touch->RawHeight = mRawHeight;
    Touch->NodesX = mNodesX;
    Touch->NodesY = mNodesY;
    Touch->ReadyCode = mReadyCode;
  }
  if (mAddress == 0) {
    DEBUG ((DEBUG_WARN, "Goyave touch: no initialized panel at the board's I2C addresses\n"));
    Status = EFI_NOT_FOUND;
    goto RestoreBus;
  }

  if (mGpio->SetDirection (TOUCH_IRQ_PIN, GPIO_INPUT) != 0) {
    Status = EFI_DEVICE_ERROR;
    goto RestoreBus;
  }

  Status = gBS->CreateEvent (EVT_NOTIFY_WAIT, TPL_NOTIFY, NotifyWait, &mPointer, &mPointer.WaitForInput);
  if (!EFI_ERROR (Status)) {
    Status = gBS->CreateEvent (EVT_NOTIFY_WAIT, TPL_NOTIFY, NotifyWait, NULL, &mKeyboard.WaitForKey);
  }
  if (!EFI_ERROR (Status)) {
    Status = gBS->CreateEvent (EVT_TIMER | EVT_NOTIFY_SIGNAL, TPL_CALLBACK, PollTouch, NULL, &mPollEvent);
  }
  if (!EFI_ERROR (Status)) {
    Status = gBS->SetTimer (mPollEvent, TimerPeriodic, 300000); // 30 ms
  }
  if (!EFI_ERROR (Status)) {
    Status = gBS->CreateEventEx (EVT_NOTIFY_SIGNAL, TPL_NOTIFY, RestoreTouchBus, NULL,
                                 &gEfiEventExitBootServicesGuid, &ExitEvent);
  }
  if (!EFI_ERROR (Status)) {
    mKeyboardEx.WaitForKeyEx = mKeyboard.WaitForKey;
    Handle = NULL;
    Status = gBS->InstallMultipleProtocolInterfaces (
                    &Handle, &gEfiDevicePathProtocolGuid, &mPath,
                    &gEfiAbsolutePointerProtocolGuid, &mPointer,
                    &gEfiSimpleTextInProtocolGuid, &mKeyboard,
                    &gEfiSimpleTextInputExProtocolGuid, &mKeyboardEx, NULL
                    );
  }
  if (!EFI_ERROR (Status)) {
    DEBUG ((DEBUG_INFO, "Goyave touch: ready at I2C address 0x%x\n", mAddress));
    if (Touch != NULL) {
      Touch->DriverStatus = EFI_SUCCESS;
    }
    return EFI_SUCCESS;
  }

  if (ExitEvent != NULL) {
    gBS->CloseEvent (ExitEvent);
  }
  if (mPollEvent != NULL) {
    gBS->CloseEvent (mPollEvent);
  }
  if (mKeyboard.WaitForKey != NULL) {
    gBS->CloseEvent (mKeyboard.WaitForKey);
  }
  if (mPointer.WaitForInput != NULL) {
    gBS->CloseEvent (mPointer.WaitForInput);
  }

RestoreBus:
#ifdef GOYAVE_MMS449_POWER
  if (mPower.Changed) {
    EFI_TPL OldTpl = gBS->RaiseTPL (TPL_NOTIFY);
    BOOLEAN Restored = RestoreMms449Rail (&mPower);
    gBS->RestoreTPL (OldTpl);
    if (!Restored && Touch != NULL) {
      Touch->PowerStatus = EFI_DEVICE_ERROR;
    }
  }
#endif
  if (Touch != NULL) {
    Touch->DriverStatus = Status;
  }
  RestoreTouchBus (NULL, NULL);
  return Status;
}
