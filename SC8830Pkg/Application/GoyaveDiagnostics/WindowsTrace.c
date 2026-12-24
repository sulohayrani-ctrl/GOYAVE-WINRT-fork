/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/DevicePathLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootManagerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Guid/EventGroup.h>
#include <Protocol/GraphicsOutput.h>

#define STAMP_WIDTH 32
#define STAMP_HEIGHT 12

typedef struct {
  EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop;
  EFI_PHYSICAL_ADDRESS Base;
  UINTN Size;
  UINTN Stride;
  UINTN Height;
  UINTN PixelBytes;
} TRACE_STAMP;

STATIC
BOOLEAN
GetStamp (
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop,
  OUT TRACE_STAMP *Stamp
  )
{
  EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *Info;
  UINTN Bytes;

  if ((Gop == NULL) || (Gop->Mode == NULL) || (Gop->Mode->Info == NULL)) {
    return FALSE;
  }
  Info = Gop->Mode->Info;
  if (Info->PixelFormat == PixelBlueGreenRedReserved8BitPerColor) {
    Bytes = 4;
  } else if ((Info->PixelFormat == PixelBitMask) &&
             (Info->PixelInformation.RedMask == 0xf800) &&
             (Info->PixelInformation.GreenMask == 0x07e0) &&
             (Info->PixelInformation.BlueMask == 0x001f)) {
    Bytes = 2;
  } else {
    return FALSE;
  }

  if ((Gop->Mode->FrameBufferBase == 0) ||
      (Gop->Mode->FrameBufferBase > MAX_UINTN - Gop->Mode->FrameBufferSize) ||
      ((Gop->Mode->FrameBufferBase & (Bytes - 1)) != 0) ||
      (Info->HorizontalResolution < STAMP_WIDTH) ||
      (Info->VerticalResolution < STAMP_HEIGHT) ||
      (Info->PixelsPerScanLine < Info->HorizontalResolution) ||
      (Gop->Mode->FrameBufferSize / Bytes / Info->PixelsPerScanLine < Info->VerticalResolution)) {
    return FALSE;
  }
  Stamp->Gop = Gop;
  Stamp->Base = Gop->Mode->FrameBufferBase;
  Stamp->Size = Gop->Mode->FrameBufferSize;
  Stamp->Stride = Info->PixelsPerScanLine;
  Stamp->Height = Info->VerticalResolution;
  Stamp->PixelBytes = Bytes;
  return TRUE;
}

STATIC
VOID
EFIAPI
OnOsHandoff (
  IN EFI_EVENT Event,
  IN VOID *Context
  )
{
  CONST TRACE_STAMP *Armed = Context;
  TRACE_STAMP Current;
  UINT8 *Row;

  // No Boot Services or GOP methods here. Only write if the loader left
  // the previously validated physical mode and address intact.
  if (!GetStamp (Armed->Gop, &Current) ||
      (Current.Base != Armed->Base) || (Current.Size != Armed->Size) ||
      (Current.Stride != Armed->Stride) || (Current.Height != Armed->Height) ||
      (Current.PixelBytes != Armed->PixelBytes)) {
    return;
  }

  Row = (UINT8 *)(UINTN)Current.Base +
        (Current.Height - STAMP_HEIGHT) * Current.Stride * Current.PixelBytes;
  for (UINTN Y = 0; Y < STAMP_HEIGHT; Y++) {
    for (UINTN X = 0; X < STAMP_WIDTH; X++) {
      if (Current.PixelBytes == 4) {
        ((UINT32 *)Row)[X] = X < STAMP_WIDTH / 2 ? 0x0000ff00 : 0x00ff00ff;
      } else {
        ((UINT16 *)Row)[X] = X < STAMP_WIDTH / 2 ? 0x07e0 : 0xf81f;
      }
    }
    WriteBackDataCacheRange (Row, STAMP_WIDTH * Current.PixelBytes);
    Row += Current.Stride * Current.PixelBytes;
  }
}

STATIC
BOOLEAN
IsWindowsOption (
  IN EFI_BOOT_MANAGER_LOAD_OPTION *Option
  )
{
  EFI_DEVICE_PATH_PROTOCOL *Node;
  CONST CHAR16 *Path = L"\\EFI\\Microsoft\\Boot\\bootmgfw.efi";
  UINTN PathBytes = StrSize (Path);

  if (((Option->Attributes & LOAD_OPTION_ACTIVE) == 0) || (Option->FilePath == NULL)) {
    return FALSE;
  }
  for (Node = Option->FilePath; !IsDevicePathEnd (Node); Node = NextDevicePathNode (Node)) {
    if ((DevicePathType (Node) == MEDIA_DEVICE_PATH) &&
        (DevicePathSubType (Node) == MEDIA_FILEPATH_DP) &&
        (DevicePathNodeLength (Node) == OFFSET_OF (FILEPATH_DEVICE_PATH, PathName) + PathBytes) &&
        IsDevicePathEnd (NextDevicePathNode (Node))) {
      for (UINTN Offset = 0; Offset < PathBytes; Offset += sizeof (CHAR16)) {
        UINT16 Ch = ReadUnaligned16 ((CONST UINT16 *)((CONST UINT8 *)Node +
                                    OFFSET_OF (FILEPATH_DEVICE_PATH, PathName) + Offset));
        UINT16 Match = Path[Offset / sizeof (CHAR16)];
        if (Ch >= L'a' && Ch <= L'z') {
          Ch -= L'a' - L'A';
        }
        if (Match >= L'a' && Match <= L'z') {
          Match -= L'a' - L'A';
        }
        if (Ch != Match) {
          return FALSE;
        }
      }
      return TRUE;
    }
  }
  return FALSE;
}

VOID
TraceWindows (
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop
  )
{
  EFI_BOOT_MANAGER_LOAD_OPTION *Options;
  EFI_BOOT_MANAGER_LOAD_OPTION *Windows = NULL;
  UINTN Count;
  TRACE_STAMP Stamp;
  EFI_EVENT Event;
  EFI_STATUS Status;

  Options = EfiBootManagerGetLoadOptions (&Count, LoadOptionTypeBoot);
  for (UINTN Index = 0; Index < Count; Index++) {
    if (IsWindowsOption (&Options[Index])) {
      if (Windows != NULL) {
        Print (L"More than one Windows loader. Trace requires one active bootmgfw.efi option.\n");
        goto Done;
      }
      Windows = &Options[Index];
    }
  }
  if (Windows == NULL) {
    Print (L"No active Windows Boot Manager option at the standard Microsoft path.\n");
    goto Done;
  }
  if (!GetStamp (Gop, &Stamp)) {
    Print (L"Trace needs an active RGB565 or 32-bit BGR framebuffer.\n");
    goto Done;
  }

  Status = gBS->CreateEventEx (EVT_NOTIFY_SIGNAL, TPL_NOTIFY, OnOsHandoff,
                              &Stamp, &gEfiEventExitBootServicesGuid, &Event);
  if (EFI_ERROR (Status)) {
    Print (L"Cannot arm handoff marker: %r\n", Status);
    goto Done;
  }
  Print (L"Tracing %s. Watch for green/magenta at bottom left.\n", Windows->Description);
  EfiBootManagerBoot (Windows);
  gBS->CloseEvent (Event);
  Print (L"Windows boot option returned: %r (0x%08x).\n", Windows->Status, (UINT32)Windows->Status);
  if (Windows->ExitData != NULL) {
    FreePool (Windows->ExitData);
  }

Done:
  EfiBootManagerFreeLoadOptions (Options, Count);
}
