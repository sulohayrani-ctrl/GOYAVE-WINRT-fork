/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/DevicePathLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Guid/EventGroup.h>
#include <Protocol/GraphicsOutput.h>
#include <Protocol/SimpleFileSystem.h>
#include "DiagMenu.h"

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

#define MAX_TRACE_FILES 32

STATIC CONST CHAR16 *CONST mLoaderPaths[] = {
  L"\\bootmgr.efi",
  L"\\bootarm.efi",
  L"\\boot\\bootmgr.efi",
  L"\\boot\\bootarm.efi",
  L"\\EFI\\BOOT\\BOOTARM.EFI",
  L"\\EFI\\Microsoft\\Boot\\bootmgfw.efi",
  L"\\EFI\\Microsoft\\Boot\\bootmgr.efi"
};

typedef struct {
  EFI_HANDLE Volume;
  CONST CHAR16 *Path;
  CHAR16 Label[80];
} TRACE_FILE;

STATIC UINTN
FindLoaders (
  OUT TRACE_FILE *Files
  )
{
  EFI_HANDLE *Volumes;
  UINTN VolumeCount;
  UINTN Found = 0;

  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleFileSystemProtocolGuid,
                                          NULL, &VolumeCount, &Volumes))) {
    return 0;
  }
  for (UINTN Index = 0; Index < VolumeCount && Found < MAX_TRACE_FILES; Index++) {
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs;
    EFI_FILE_PROTOCOL *Root;
    if (EFI_ERROR (gBS->HandleProtocol (Volumes[Index], &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs)) ||
        EFI_ERROR (Fs->OpenVolume (Fs, &Root))) {
      continue;
    }
    for (UINTN Candidate = 0; Candidate < ARRAY_SIZE (mLoaderPaths) && Found < MAX_TRACE_FILES; Candidate++) {
      EFI_FILE_PROTOCOL *File;
      if (EFI_ERROR (Root->Open (Root, &File, (CHAR16 *)mLoaderPaths[Candidate], EFI_FILE_MODE_READ, 0))) {
        continue;
      }
      File->Close (File);
      Files[Found].Volume = Volumes[Index];
      Files[Found].Path = mLoaderPaths[Candidate];
      UnicodeSPrint (Files[Found].Label, sizeof (Files[Found].Label), L"Volume %u: %s",
                     Index + 1, Files[Found].Path);
      Found++;
    }
    Root->Close (Root);
  }
  FreePool (Volumes);
  return Found;
}

VOID
TraceWindows (
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop OPTIONAL
  )
{
  TRACE_FILE *Files;
  CONST CHAR16 *Labels[MAX_TRACE_FILES + 1];
  UINTN Count;
  UINTN Selected;
  EFI_DEVICE_PATH_PROTOCOL *DevicePath;
  EFI_HANDLE Image;
  TRACE_STAMP Stamp;
  EFI_EVENT Event = NULL;
  EFI_STATUS Status;
  CHAR16 *ExitData = NULL;
  UINTN ExitDataSize = 0;

  Files = AllocatePool (MAX_TRACE_FILES * sizeof (*Files));
  if (Files == NULL) {
    Print (L"Not enough memory to list EFI loaders. Press a key to return.\n");
    WaitDiagnosticInput ();
    return;
  }
  Count = FindLoaders (Files);
  if (Count == 0) {
    FreePool (Files);
    Print (L"No bootmgr.efi or bootarm.efi found on readable volumes.\n");
    Print (L"Check the FAT volume in UEFI Shell with map -r. Press a key to return.\n");
    WaitDiagnosticInput ();
    return;
  }
  for (UINTN Index = 0; Index < Count; Index++) {
    Labels[Index] = Files[Index].Label;
  }
  Labels[Count] = L"Back";
  Selected = ChooseDiagnostic (Gop, L"Trace an EFI loader", L"Pick the file you use to start WinPE.",
                               Labels, Count + 1, FALSE);
  gST->ConOut->ClearScreen (gST->ConOut);
  if (Selected >= Count) {
    FreePool (Files);
    return;
  }

  Print (L"Selected %s\n", Files[Selected].Label);
  DevicePath = FileDevicePath (Files[Selected].Volume, Files[Selected].Path);
  FreePool (Files);
  if (DevicePath == NULL) {
    Print (L"Cannot construct the loader device path. Press a key to return.\n");
    WaitDiagnosticInput ();
    return;
  }
  // Use the selected filesystem's device path so the loader can find
  // files on the same volume, just as when it is run from the shell.
  Image = NULL;
  Status = gBS->LoadImage (FALSE, gImageHandle, DevicePath, NULL, 0, &Image);
  FreePool (DevicePath);
  if (EFI_ERROR (Status)) {
    Print (L"LoadImage failed: %r (0x%08x).\n", Status, (UINT32)Status);
    if ((Status == EFI_SECURITY_VIOLATION) && (Image != NULL)) {
      gBS->UnloadImage (Image);
    }
    WaitDiagnosticInput ();
    return;
  }

  if (GetStamp (Gop, &Stamp)) {
    Status = gBS->CreateEventEx (EVT_NOTIFY_SIGNAL, TPL_NOTIFY, OnOsHandoff,
                                &Stamp, &gEfiEventExitBootServicesGuid, &Event);
    if (EFI_ERROR (Status)) {
      Event = NULL;
    }
  }
  Print (Event != NULL ? L"Loader accepted. Watch for green and magenta at bottom left.\n" :
                         L"Loader accepted. Handoff marker unavailable in this mode.\n");
  Status = gBS->StartImage (Image, &ExitDataSize, &ExitData);
  if (Event != NULL) {
    gBS->CloseEvent (Event);
  }
  Print (L"StartImage returned: %r (0x%08x).\n", Status, (UINT32)Status);
  if (ExitData != NULL) {
    FreePool (ExitData);
  }
  Print (L"Press a key to return.\n");
  WaitDiagnosticInput ();
}
