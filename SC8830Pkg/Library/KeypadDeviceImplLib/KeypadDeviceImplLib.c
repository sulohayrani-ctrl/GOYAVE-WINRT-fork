/**
  Key source for the Galaxy Tab E 7.0 (goyavewifi / SM-T113NU, SC8830 "Shark").

  Keys (from the downstream DTS node "keypad@f5208000", a 2 row x 3 column
  matrix, plus the "gpio_keys" node):

      key           row col   Linux code   UEFI mapping
      volume down    1   0    114 (0x72)   SCAN_DOWN
      volume up      0   0    115 (0x73)   SCAN_UP
      volume up (2)  0   2    115 (0x73)   SCAN_UP
      home           0   1    102 (0x66)   Enter  (acts as the "power/select" key)
      home (gpio)    GPIO 113, active low    Enter

  The previous implementation treated the Linux key codes (114/115) as GPIO
  bit numbers of the keypad controller ("1 << 114" is undefined), read an
  arbitrary register at KPD+4, never initialised the Volume Up context and
  used the kernel's virtual address (0xF5208000) instead of the physical
  address 0x40250000.
**/

#include <PiDxe.h>

#include <Library/KeypadDeviceImplLib.h>
#include <Library/KeypadDeviceHelperLib.h>
#include <Library/SprdGpioLib.h>
#include <Protocol/KeypadDevice.h>
#include <Library/IoLib.h>
#include <Library/TimerLib.h>
#include <Library/DebugLib.h>

#include <Protocol/SimpleTextIn.h>

#include "KeypadMatrix.h"
#include "SprdPowerKey.h"

//
// SC8830 keypad and AON clock registers, from Samsung's sc_keypad.c.
// DTS selects rows 0/1 and columns 0/1/2.
#define SPRD_KPD_BASE              0x40250000UL
#define SPRD_AON_APB_BASE          0x402E0000UL
#define AON_APB_EB0                (SPRD_AON_APB_BASE + 0x00)
#define AON_APB_RST0               (SPRD_AON_APB_BASE + 0x08)
#define AON_APB_RTC_EB             (SPRD_AON_APB_BASE + 0x10)
#define KPD_CLOCK_BIT              BIT8
#define KPD_RTC_CLOCK_BIT          BIT1
#define KPD_CTRL                   0x00
#define KPD_INT_EN                 0x04
#define KPD_INT_RAW                0x08
#define KPD_INT_CLR                0x10
#define KPD_POLARITY               0x18
#define KPD_DEBOUNCE_CNT           0x1C
#define KPD_LONG_KEY_CNT           0x20
#define KPD_SLEEP_CNT              0x24
#define KPD_CLK_DIV_CNT            0x28
#define KPD_KEY_STATUS             0x2C
#define KPD_ALL_INTERRUPTS         0xFFF
#define KPD_PRESS_RELEASE_MASK     0xFF
#define KPD_CTRL_GOYAVE            (0x30000 | 0x700 | BIT1 | BIT0)

// The DXE driver polls the state instead of handling keypad IRQs. Program
// the scanner as in the kernel, but leave keypad interrupts masked.
STATIC
VOID
InitializeMatrix (
  VOID
  )
{
  MmioOr32 (AON_APB_RST0, KPD_CLOCK_BIT);
  MicroSecondDelay (2000);
  MmioAnd32 (AON_APB_RST0, ~KPD_CLOCK_BIT);
  MmioOr32 (AON_APB_EB0, KPD_CLOCK_BIT);
  MmioOr32 (AON_APB_RTC_EB, KPD_RTC_CLOCK_BIT);
  MmioWrite32 (SPRD_KPD_BASE + KPD_INT_EN, 0);
  MmioWrite32 (SPRD_KPD_BASE + KPD_INT_CLR, KPD_ALL_INTERRUPTS);
  MmioWrite32 (SPRD_KPD_BASE + KPD_POLARITY, 0xFFFF);
  MmioWrite32 (SPRD_KPD_BASE + KPD_CLK_DIV_CNT, 1);
  MmioWrite32 (SPRD_KPD_BASE + KPD_LONG_KEY_CNT, 0xC);
  MmioWrite32 (SPRD_KPD_BASE + KPD_DEBOUNCE_CNT, 5);
  MmioWrite32 (SPRD_KPD_BASE + KPD_SLEEP_CNT, 32767);
  MmioWrite32 (SPRD_KPD_BASE + KPD_CTRL, KPD_CTRL_GOYAVE);
}

#define HOME_GPIO                  113     // gpio_keys: gpio 0x71, active low
#define NO_GPIO                    0xFFFF

typedef struct {
  UINT8   Row;
  UINT8   Col;
} MATRIX_POS;

typedef struct {
  KEY_CONTEXT  Context;
  UINT16       ScanCode;
  CHAR16       UnicodeChar;
  UINT8        NumPos;
  MATRIX_POS   Pos[2];
  UINT16       Gpio;                       // NO_GPIO if the key has none
} KEY_DEF;

STATIC KEY_DEF  mKeys[] = {
  // Volume Down
  {
    .ScanCode    = SCAN_DOWN,
    .UnicodeChar = 0,
    .NumPos      = 1,
    .Pos         = { { 1, 0 } },
    .Gpio        = NO_GPIO,
  },
  // Volume Up (two matrix positions in the DTS)
  {
    .ScanCode    = SCAN_UP,
    .UnicodeChar = 0,
    .NumPos      = 2,
    .Pos         = { { 0, 0 }, { 0, 2 } },
    .Gpio        = NO_GPIO,
  },
  // Home -> Enter
  {
    .ScanCode    = SCAN_NULL,
    .UnicodeChar = CHAR_CARRIAGE_RETURN,
    .NumPos      = 1,
    .Pos         = { { 0, 1 } },
    .Gpio        = HOME_GPIO,
  },
};

STATIC
VOID
KeyDefInit (
  IN OUT KEY_DEF  *Key
  )
{
  LibKeyInitializeKeyContext (&Key->Context);
  Key->Context.KeyData.Key.ScanCode    = Key->ScanCode;
  Key->Context.KeyData.Key.UnicodeChar = Key->UnicodeChar;
  // These physical keys have no modifier keys; report a valid, unshifted state.
  Key->Context.KeyData.KeyState.KeyShiftState = EFI_SHIFT_STATE_VALID;
}

RETURN_STATUS
EFIAPI
KeypadDeviceImplConstructor (
  VOID
  )
{
  UINTN  Index;

  InitializeMatrix ();
  SprdPowerKeyInitialize ();

  for (Index = 0; Index < ARRAY_SIZE (mKeys); Index++) {
    KeyDefInit (&mKeys[Index]);

    if (mKeys[Index].Gpio != NO_GPIO) {
      SprdGpioSetDirection (mKeys[Index].Gpio, FALSE);   // input
    }
  }

  return RETURN_SUCCESS;
}

EFI_STATUS
EFIAPI
KeypadDeviceImplReset (
  IN KEYPAD_DEVICE_PROTOCOL  *This
  )
{
  UINTN  Index;

  for (Index = 0; Index < ARRAY_SIZE (mKeys); Index++) {
    KeyDefInit (&mKeys[Index]);
  }

  return EFI_SUCCESS;
}

EFI_STATUS
KeypadDeviceImplGetKeys (
  IN KEYPAD_DEVICE_PROTOCOL  *This,
  IN KEYPAD_RETURN_API       *KeypadReturnApi,
  IN UINT64                  Delta
  )
{
  UINT32   Matrix;
  UINT32   Status;
  UINT32   Edges;
  UINT32   Taps;
  UINTN    Index;
  UINTN    P;
  BOOLEAN  IsPressed;

  // Power is a separate input from Home and the keypad matrix.
  if (SprdPowerKeyReleased (Delta)) {
    EFI_KEY_DATA Select = {
      { SCAN_NULL, CHAR_CARRIAGE_RETURN },
      { EFI_SHIFT_STATE_VALID, 0 },
    };
    KeypadReturnApi->PushEfikeyBufTail (KeypadReturnApi, &Select);
  }

  // Read the latched edges before the matching slot data, as in sc_keypad.c.
  Edges = MmioRead32 (SPRD_KPD_BASE + KPD_INT_RAW);
  Status = MmioRead32 (SPRD_KPD_BASE + KPD_KEY_STATUS);
  if (Edges == MAX_UINT32 || Status == MAX_UINT32) {
    return EFI_NOT_READY;
  }

  Edges &= KPD_PRESS_RELEASE_MASK;
  if (Edges != 0) {
    MmioWrite32 (SPRD_KPD_BASE + KPD_INT_CLR, Edges);
  }
  Matrix = DecodeKeypadMatrix (Status);
  Taps = DecodeKeypadTaps (Status, Edges);

  for (Index = 0; Index < ARRAY_SIZE (mKeys); Index++) {
    KEY_DEF  *Key = &mKeys[Index];
    UINT32   KeyMask = 0;

    for (P = 0; P < Key->NumPos; P++) {
      KeyMask |= 1U << (Key->Pos[P].Row * 4 + Key->Pos[P].Col);
    }
    IsPressed = (Matrix & KeyMask) != 0;

    if (Key->Gpio == HOME_GPIO) {
      IsPressed = IsPressed || !SprdGpioRead (Key->Gpio);
    }

    // A complete tap between polls still has both edge bits set. If the
    // press was already seen, the normal release path emits it once.
    if (!IsPressed && (Taps & KeyMask) != 0 &&
        Key->Context.State != KEYSTATE_PRESSED) {
      LibKeyUpdateKeyStatus (&Key->Context, KeypadReturnApi, TRUE, 0);
      LibKeyUpdateKeyStatus (&Key->Context, KeypadReturnApi, FALSE, 0);
    } else {
      LibKeyUpdateKeyStatus (&Key->Context, KeypadReturnApi, IsPressed, Delta);
    }
  }

  return EFI_SUCCESS;
}
