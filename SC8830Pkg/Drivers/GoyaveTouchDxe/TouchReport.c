/** @file
  Decode the touch reports used by the Goyave Wi-Fi board revisions.
  Hardware formats are documented in the vendor Linux touchscreen sources.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include "TouchReport.h"

TOUCH_REPORT
DecodeBt532 (
  IN CONST UINT8   *Data,
  IN UINTN         Size,
  IN UINTN         Mode,
  OUT TOUCH_POINT  *Point
  )
{
  UINTN  Stride;
  UINTN  Offset;
  UINT16 Status;
  UINT16 X;
  UINT16 Y;
  UINTN  Contacts;

  if ((Mode != 0) && (Mode != 2)) {
    return TouchCancel;
  }

  Stride = (Mode == 2) ? 8 : 6;
  if (Size != 4 + 5 * Stride) {
    return TouchCancel;
  }

  Status = Data[0] | (Data[1] << 8);
  if ((Status & (BIT13 | BIT10 | BIT5 | BIT4)) != 0) { // Invalid, rejected or palm.
    return TouchCancel;
  }

  Contacts = 0;
  for (Offset = 4; Offset < Size; Offset += Stride) {
    if ((Data[Offset + 5] & BIT0) == 0) {
      continue;
    }
    if (++Contacts != 1) {
      return TouchCancel;
    }

    X = Data[Offset] | (Data[Offset + 1] << 8);
    Y = Data[Offset + 2] | (Data[Offset + 3] << 8);
    if ((X > TOUCH_MAX_Y) || (Y > TOUCH_MAX_X)) {
      return TouchCancel;
    }

    // BT532 reports portrait coordinates; the boot framebuffer is landscape.
    Point->X = Y;
    Point->Y = TOUCH_MAX_Y - X;
  }

  return (Contacts == 1) ? TouchContact : TouchRelease;
}

TOUCH_REPORT
DecodeMelfas (
  IN CONST UINT8   *Data,
  IN UINTN         Size,
  IN OUT UINT8     *ActiveId,
  OUT TOUCH_POINT  *Point
  )
{
  UINTN         Offset;
  UINT8         Id;
  UINT16        X;
  UINT16        Y;
  TOUCH_REPORT  Result;

  if (Size == 0) {
    return TouchNoReport;
  }
  if (Data[0] == 0x0e) { // Noise mode notification; keep the current contact.
    return TouchNoReport;
  }
  if ((Size > MMS_REPORT_SIZE) || (Size % 6 != 0)) {
    *ActiveId = 0;
    return TouchCancel;
  }

  Result = TouchNoReport;
  for (Offset = 0; Offset < Size; Offset += 6) {
    if ((Data[Offset] & BIT6) != 0) {
      continue; // Capacitive key record, not a position.
    }

    Id = Data[Offset] & 0xf;
    if ((Id == 0) || (Id > 5) || ((Result != TouchNoReport) && (*ActiveId != Id))) {
      *ActiveId = 0;
      return TouchCancel;
    }
    if ((*ActiveId != 0) && (*ActiveId != Id)) {
      *ActiveId = 0;
      return TouchCancel;
    }

    if ((Data[Offset] & BIT7) == 0) {
      if ((*ActiveId == Id) || (*ActiveId == 0)) {
        *ActiveId = 0;
        Result = TouchRelease;
      }
      continue;
    }

    X = Data[Offset + 2] | ((Data[Offset + 1] & 0xf) << 8);
    Y = Data[Offset + 3] | ((Data[Offset + 1] & 0xf0) << 4);
    if ((X > TOUCH_MAX_X) || (Y > TOUCH_MAX_Y)) {
      *ActiveId = 0;
      return TouchCancel;
    }
    *ActiveId = Id;
    Point->X = X;
    Point->Y = Y;
    Result = TouchContact;
  }

  return Result;
}

EFI_INPUT_KEY
TouchNavigationKey (
  IN TOUCH_POINT  Start,
  IN TOUCH_POINT  End
  )
{
  INTN          Dy;
  UINTN         Dx;
  EFI_INPUT_KEY Key = { SCAN_NULL, CHAR_NULL };

  Dx = (Start.X > End.X) ? Start.X - End.X : End.X - Start.X;
  Dy = (INTN)End.Y - (INTN)Start.Y;
  if ((Dx <= 30) && (Dy >= -30) && (Dy <= 30)) {
    Key.UnicodeChar = CHAR_CARRIAGE_RETURN;
  } else if ((Dy < -60) && ((UINTN)-Dy > Dx)) {
    Key.ScanCode = SCAN_UP;
  } else if ((Dy > 60) && ((UINTN)Dy > Dx)) {
    Key.ScanCode = SCAN_DOWN;
  } else if ((Start.X > End.X) && (Dx > 100) && (Dy >= -30) && (Dy <= 30)) {
    Key.ScanCode = SCAN_ESC;
  }

  return Key;
}

/**
  MIP event records as used by the vendor MMS449 driver. The packet header
  specifies the payload length and whether this is an alert. Firmware does
  not reset or update the controller in response to alerts.
**/
TOUCH_REPORT
DecodeMms449 (
  IN UINT8         Header,
  IN CONST UINT8   *Data,
  IN UINTN         Size,
  IN UINT16        MaxX,
  IN UINT16        MaxY,
  IN OUT UINT8     *ActiveId,
  OUT TOUCH_POINT  *Point
  )
{
  TOUCH_REPORT Result = TouchNoReport;

  if ((Header & BIT7) != 0 || Size != (Header & 0x7f) || MaxX == 0 || MaxY == 0 ||
      (Size > 60) || (Size % 6 != 0)) {
    *ActiveId = 0;
    return TouchCancel;
  }

  for (UINTN Offset = 0; Offset < Size; Offset += 6) {
    UINT8 Flags = Data[Offset];
    UINT8 Id = Flags & 0x0f;
    // In MIP, bit 6 is SET for screen contacts (unlike legacy MMS).
    if ((Flags & BIT6) == 0) {
      continue;
    }
    if (Id == 0 || Id > 10 || (*ActiveId != 0 && *ActiveId != Id)) {
      *ActiveId = 0;
      return TouchCancel;
    }
    if ((Flags & BIT7) == 0) {
      *ActiveId = 0;
      Result = TouchRelease;
      continue;
    }

    UINT16 X = Data[Offset + 2] | ((Data[Offset + 1] & 0x0f) << 8);
    UINT16 Y = Data[Offset + 3] | ((Data[Offset + 1] & 0xf0) << 4);
    if (X > MaxX + 1 || Y > MaxY + 1) {
      *ActiveId = 0;
      return TouchCancel;
    }
    X = MIN (X, MaxX);
    Y = MIN (Y, MaxY);
    if (MaxX < MaxY) {
      // Match the other portrait-to-landscape panel mapping on Goyave.
      Point->X = (UINT32)Y * TOUCH_MAX_X / MaxY;
      Point->Y = TOUCH_MAX_Y - (UINT32)X * TOUCH_MAX_Y / MaxX;
    } else {
      Point->X = (UINT32)X * TOUCH_MAX_X / MaxX;
      Point->Y = (UINT32)Y * TOUCH_MAX_Y / MaxY;
    }
    *ActiveId = Id;
    Result = TouchContact;
  }

  return Result;
}
