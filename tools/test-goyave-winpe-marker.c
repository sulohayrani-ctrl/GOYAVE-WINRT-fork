/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* Mock framebuffer and cache maintenance; no firmware services are installed. */
#include <assert.h>
#include "../SC8830Pkg/Application/GoyaveDiagnostics/WindowsTrace.c"

#define WIDTH 40
#define HEIGHT 24
static UINT32 Pixels[WIDTH * HEIGHT];
static UINTN Flushes;

VOID *EFIAPI WriteBackDataCacheRange (VOID *Address, UINTN Length) {
  assert (Address >= (VOID *)Pixels);
  assert ((UINT8 *)Address + Length <= (UINT8 *)(Pixels + ARRAY_SIZE (Pixels)));
  assert (Length == STAMP_WIDTH * 4 || Length == STAMP_WIDTH * 2);
  ++Flushes;
  return Address;
}

int main (void) {
  EFI_GRAPHICS_OUTPUT_MODE_INFORMATION Info = {
    .HorizontalResolution = WIDTH,
    .VerticalResolution = HEIGHT,
    .PixelsPerScanLine = WIDTH,
    .PixelFormat = PixelBlueGreenRedReserved8BitPerColor,
  };
  EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE Mode = {
    .Info = &Info,
    .FrameBufferBase = (UINTN)Pixels,
    .FrameBufferSize = sizeof (Pixels),
  };
  EFI_GRAPHICS_OUTPUT_PROTOCOL Gop = { .Mode = &Mode };
  TRACE_STAMP Arm;
  UINTN Start = WIDTH * (HEIGHT - STAMP_HEIGHT);
  UINT16 *Rgb565 = (UINT16 *)Pixels;

  assert (GetStamp (&Gop, &Arm));
  Mode.FrameBufferSize -= 4;
  OnOsHandoff (NULL, &Arm);
  assert (Flushes == 0);
  Mode.FrameBufferSize += 4;
  OnOsHandoff (NULL, &Arm);
  assert (Flushes == STAMP_HEIGHT);
  assert (Pixels[Start] == 0x0000ff00 && Pixels[Start + STAMP_WIDTH / 2] == 0x00ff00ff);
  assert (Pixels[Start - 1] == 0 && Pixels[Start + STAMP_WIDTH] == 0);

  Info.PixelFormat = PixelBitMask;
  Info.PixelInformation.RedMask = 0xf800;
  Info.PixelInformation.GreenMask = 0x07e0;
  Info.PixelInformation.BlueMask = 0x001f;
  Mode.FrameBufferSize /= 2;
  assert (GetStamp (&Gop, &Arm));
  OnOsHandoff (NULL, &Arm);
  assert (Flushes == 2 * STAMP_HEIGHT);
  assert (Rgb565[Start] == 0x07e0 && Rgb565[Start + STAMP_WIDTH / 2] == 0xf81f);
  assert (Rgb565[Start - 1] == 0 && Rgb565[Start + STAMP_WIDTH] == 0);

  Info.PixelFormat = PixelBltOnly;
  assert (!GetStamp (&Gop, &Arm));
  return 0;
}
