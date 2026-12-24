/** @file Host tests for Goyave touch reports and framebuffer operations.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <assert.h>
#include <stdlib.h>
#include <string.h>
#undef NULL
#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/FrameBufferBltLib.h>
#include "../SC8830Pkg/Drivers/GoyaveTouchDxe/TouchReport.h"

VOID *EFIAPI CopyMem (VOID *Dst, CONST VOID *Src, UINTN Size) {
  return memmove (Dst, Src, Size);
}

VOID *EFIAPI SetMem (VOID *Buffer, UINTN Length, UINT8 Value) {
  return memset (Buffer, Value, Length);
}

VOID *EFIAPI SetMem32 (VOID *Buffer, UINTN Length, UINT32 Value) {
  for (UINTN Offset = 0; Offset < Length; Offset += sizeof (Value)) {
    memcpy ((UINT8 *)Buffer + Offset, &Value, sizeof (Value));
  }
  return Buffer;
}

VOID *EFIAPI SetMem64 (VOID *Buffer, UINTN Length, UINT64 Value) {
  for (UINTN Offset = 0; Offset < Length; Offset += sizeof (Value)) {
    memcpy ((UINT8 *)Buffer + Offset, &Value, sizeof (Value));
  }
  return Buffer;
}

INTN EFIAPI HighBitSet32 (UINT32 Value) {
  return Value == 0 ? -1 : 31 - __builtin_clz (Value);
}

static void TestReports (void) {
  // Portrait bottom-right becomes the landscape top-right.
  UINT8 BtMode0[34] = { [1] = 8, [4] = 0x57, [5] = 2, [6] = 0xff, [7] = 3, [9] = 1 };
  UINT8 BtMode2[44] = { [1] = 8, [12] = 0x2b, [13] = 1, [14] = 0x80, [15] = 2, [17] = 1 };
  UINT8 Mms[6] = { 0xa1, 0x23, 0xff, 0x57, 7, 21 };
  TOUCH_POINT Point;
  UINT8 Id = 0;

  assert (DecodeBt532 (BtMode0, sizeof (BtMode0), 0, &Point) == TouchContact);
  assert (Point.X == 1023 && Point.Y == 0);
  assert (DecodeBt532 (BtMode2, sizeof (BtMode2), 2, &Point) == TouchContact);
  assert (Point.X == 640 && Point.Y == 300);
  BtMode2[1] = BIT5;
  assert (DecodeBt532 (BtMode2, sizeof (BtMode2), 2, &Point) == TouchCancel);
  BtMode0[9] = 0;
  assert (DecodeBt532 (BtMode0, sizeof (BtMode0), 0, &Point) == TouchRelease);
  assert (DecodeBt532 (BtMode0, 8, 0, &Point) == TouchCancel);

  assert (DecodeMelfas (Mms, sizeof (Mms), &Id, &Point) == TouchContact);
  assert (Point.X == 1023 && Point.Y == 599 && Id == 1);
  Mms[0] = 0x41; // Capacitive key, not a touch or release.
  assert (DecodeMelfas (Mms, sizeof (Mms), &Id, &Point) == TouchNoReport && Id == 1);
  Mms[0] = 0x21;
  assert (DecodeMelfas (Mms, sizeof (Mms), &Id, &Point) == TouchRelease && Id == 0);
  assert (DecodeMelfas (Mms, 3, &Id, &Point) == TouchCancel);
  Mms[0] = 0xa1;
  assert (DecodeMelfas (Mms, sizeof (Mms), &Id, &Point) == TouchContact);
  UINT8 Noise = 0x0e;
  assert (DecodeMelfas (&Noise, 1, &Id, &Point) == TouchNoReport && Id == 1);
  assert (DecodeMelfas (Mms, 3, &Id, &Point) == TouchCancel && Id == 0);
  Mms[0] = 0x21;
  assert (DecodeMelfas (Mms, sizeof (Mms), &Id, &Point) == TouchRelease && Id == 0);

  assert (TouchNavigationKey ((TOUCH_POINT){ 200, 250 }, (TOUCH_POINT){ 210, 260 }).UnicodeChar == '\r');
  assert (TouchNavigationKey ((TOUCH_POINT){ 200, 250 }, (TOUCH_POINT){ 210, 120 }).ScanCode == SCAN_UP);
  assert (TouchNavigationKey ((TOUCH_POINT){ 200, 120 }, (TOUCH_POINT){ 210, 250 }).ScanCode == SCAN_DOWN);
  assert (TouchNavigationKey ((TOUCH_POINT){ 400, 250 }, (TOUCH_POINT){ 200, 240 }).ScanCode == SCAN_ESC);
  EFI_INPUT_KEY Key = TouchNavigationKey ((TOUCH_POINT){ 200, 250 }, (TOUCH_POINT){ 400, 240 });
  assert (Key.ScanCode == SCAN_NULL && Key.UnicodeChar == CHAR_NULL);
}

static void TestMms449 (void) {
  UINT8 Report[12] = { 0xc1, 0x12, 0x23, 0x34, 7, 12 };
  UINT8 Id = 0;
  TOUCH_POINT Point;
  assert (DecodeMms449 (6, Report, 6, TOUCH_MAX_X, TOUCH_MAX_Y, &Id, &Point) == TouchContact);
  assert (Id == 1 && Point.X == 0x223 && Point.Y == 0x134);
  Report[0] = 0x81;
  assert (DecodeMms449 (6, Report, 6, TOUCH_MAX_X, TOUCH_MAX_Y, &Id, &Point) == TouchNoReport && Id == 1);
  Report[0] = 0x41;
  assert (DecodeMms449 (6, Report, 6, TOUCH_MAX_X, TOUCH_MAX_Y, &Id, &Point) == TouchRelease && Id == 0);
  Report[0] = 0xc1;
  Report[6] = 0xc2;
  assert (DecodeMms449 (12, Report, 12, TOUCH_MAX_X, TOUCH_MAX_Y, &Id, &Point) == TouchCancel);
  assert (DecodeMms449 (0x86, Report, 6, TOUCH_MAX_X, TOUCH_MAX_Y, &Id, &Point) == TouchCancel);
  assert (DecodeMms449 (7, Report, 7, TOUCH_MAX_X, TOUCH_MAX_Y, &Id, &Point) == TouchCancel);
  assert (DecodeMms449 (6, Report, 0, TOUCH_MAX_X, TOUCH_MAX_Y, &Id, &Point) == TouchCancel);
  // A portrait controller's bottom-left becomes the landscape bottom-right.
  UINT8 Portrait[] = {0xc1, 0x30, 0, 0xff, 7, 12};
  assert (DecodeMms449 (6, Portrait, 6, 599, 1023, &Id, &Point) == TouchContact);
  assert (Point.X == 1023 && Point.Y == 599);
}

static void TestFramebuffer (void) {
  // Last row is a guard: scrolling down must not read or write past row 2.
  UINT16 Pixels[16] = { 1,2,3,4, 5,6,7,8, 9,10,11,12, 0x1111,0x2222,0x3333,0x4444 };
  UINT16 Expected[16] = { 1,2,3,4, 1,2,3,4, 5,6,7,8, 0x1111,0x2222,0x3333,0x4444 };
  EFI_GRAPHICS_OUTPUT_MODE_INFORMATION Info = {
    .HorizontalResolution = 4, .VerticalResolution = 3, .PixelFormat = PixelBitMask,
    .PixelInformation = { 0xf800, 0x07e0, 0x001f, 0 }, .PixelsPerScanLine = 4
  };
  UINTN Size = 0;
  assert (FrameBufferBltConfigure (Pixels, &Info, NULL, &Size) == RETURN_BUFFER_TOO_SMALL);
  FRAME_BUFFER_CONFIGURE *Config = malloc (Size);
  assert (Config != NULL);
  assert (FrameBufferBltConfigure (Pixels, &Info, Config, &Size) == RETURN_SUCCESS);
  assert (FrameBufferBlt (Config, NULL, EfiBltVideoToVideo, 0,0, 0,1, 4,2, 0) == RETURN_SUCCESS);
  assert (memcmp (Pixels, Expected, sizeof (Pixels)) == 0);
  assert (FrameBufferBlt (Config, NULL, EfiBltVideoToVideo, MAX_UINTN,0, 0,0, 2,1, 0)
          == RETURN_INVALID_PARAMETER);
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Red = { .Red = 255 };
  Info.HorizontalResolution = Info.PixelsPerScanLine = 3;
  assert (FrameBufferBltConfigure (Pixels, &Info, Config, &Size) == RETURN_SUCCESS);
  assert (FrameBufferBlt (Config, &Red, EfiBltVideoFill, 0,0, 0,0, 3,1, 0) == RETURN_SUCCESS);
  assert (Pixels[0] == 0xf800 && Pixels[1] == 0xf800 && Pixels[2] == 0xf800 && Pixels[3] == 4);
  assert (FrameBufferBlt (Config, &Red, EfiBltVideoFill, 0,0, 0,1, 3,2, 0) == RETURN_SUCCESS);
  assert (Pixels[3] == 0xf800 && Pixels[8] == 0xf800 && Pixels[9] == 6);
  free (Config);
}

static void TestBgrx (void) {
  UINT32 Pixels[4] = {0};
  EFI_GRAPHICS_OUTPUT_MODE_INFORMATION Info = {
    .HorizontalResolution = 2, .VerticalResolution = 2,
    .PixelFormat = PixelBlueGreenRedReserved8BitPerColor, .PixelsPerScanLine = 2
  };
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Colors[2] = {{.Red = 255}, {.Blue = 255}};
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Readback[2] = {{0}};
  UINTN Size = 0;

  assert (FrameBufferBltConfigure (Pixels, &Info, NULL, &Size) == RETURN_BUFFER_TOO_SMALL);
  FRAME_BUFFER_CONFIGURE *Config = malloc (Size);
  assert (Config != NULL);
  assert (FrameBufferBltConfigure (Pixels, &Info, Config, &Size) == RETURN_SUCCESS);
  assert (FrameBufferBlt (Config, Colors, EfiBltBufferToVideo, 0,0, 0,1, 2,1, 0) == RETURN_SUCCESS);
  assert (Pixels[0] == 0 && Pixels[1] == 0);
  assert (Pixels[2] == 0x00ff0000 && Pixels[3] == 0x000000ff);
  assert (FrameBufferBlt (Config, Readback, EfiBltVideoToBltBuffer, 0,1, 0,0, 2,1, 0) == RETURN_SUCCESS);
  assert (memcmp (Readback, Colors, sizeof (Colors)) == 0);
  free (Config);
}

int main (void) {
  TestReports ();
  TestMms449 ();
  TestFramebuffer ();
  TestBgrx ();
  return 0;
}
