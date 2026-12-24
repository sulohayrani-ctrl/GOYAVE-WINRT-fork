/** @file
  Adapted from GoyaWifiDiag in samsung-goya/edk2-goyawifi, which was inspired
  by RossaDiag. Use UEFI protocols to avoid touching Goya-specific registers.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/GraphicsOutput.h>

STATIC volatile UINTN  mTicks;

STATIC
VOID
EFIAPI
TickNotify (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  ++mTicks;
}

STATIC
VOID
ShowTimerIrq (
  VOID
  )
{
  EFI_EVENT   Event;
  EFI_STATUS  Status;

  mTicks = 0;
  Status = gBS->CreateEvent (EVT_TIMER | EVT_NOTIFY_SIGNAL, TPL_CALLBACK, TickNotify, NULL, &Event);
  if (!EFI_ERROR (Status)) {
    Status = gBS->SetTimer (Event, TimerPeriodic, 1000000); // 100 ms
    if (!EFI_ERROR (Status)) {
      Status = gBS->Stall (1000000); // 1 s, independent of timer events
    }

    gBS->CloseEvent (Event);
  }

  if (EFI_ERROR (Status)) {
    Print (L"Timer test unavailable: %r\n", Status);
    return;
  }

  Print (L"Timer: %u events in 1 s (expected about 10)\n", mTicks);
}

STATIC
VOID
ShowStorage (
  VOID
  )
{
  EFI_HANDLE             *Handles;
  EFI_BLOCK_IO_PROTOCOL  *BlockIo;
  EFI_BLOCK_IO_MEDIA     *Media;
  UINTN                  Count;
  UINTN                  Index;
  UINTN                  Disk;

  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &Count, &Handles))) {
    Print (L"No Block I/O handles\n");
    return;
  }

  for (Disk = 0, Index = 0; Index < Count; ++Index) {
    if (EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiBlockIoProtocolGuid, (VOID **)&BlockIo))) {
      continue;
    }

    Media = BlockIo->Media;
    if (Media->LogicalPartition) {
      continue;
    }

    Print (L"Disk %u: %s", ++Disk, Media->RemovableMedia ? L"removable" : L"fixed");
    if (Media->MediaPresent) {
      Print (L", %Lu MiB, %u-byte blocks%s\n",
             RShiftU64 (MultU64x32 (Media->LastBlock + 1, Media->BlockSize), 20),
             Media->BlockSize, Media->ReadOnly ? L", read-only" : L"");
    } else {
      Print (L", no media\n");
    }
  }

  if (Disk == 0) {
    Print (L"No whole-disk handles\n");
  }

  FreePool (Handles);
}

EFI_STATUS
EFIAPI
GoyaveDiagnosticsMain (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_GRAPHICS_OUTPUT_PROTOCOL  *Gop;
  EFI_INPUT_KEY                 Key;
  EFI_STATUS                    Status;
  UINTN                         Index;

  if ((SystemTable->ConOut == NULL) || (SystemTable->ConIn == NULL)) {
    return EFI_UNSUPPORTED;
  }

  Print (L"Goyave Diagnostics (SC8830)\n\n");
  Print (L"Firmware: %s\n", SystemTable->FirmwareVendor);
  if (!EFI_ERROR (gBS->HandleProtocol (
                        SystemTable->ConsoleOutHandle,
                        &gEfiGraphicsOutputProtocolGuid, (VOID **)&Gop
                        )) &&
      (Gop->Mode != NULL) && (Gop->Mode->Info != NULL))
  {
    CONST CHAR16 *Format = L"other";
    if (Gop->Mode->Info->PixelFormat == PixelBlueGreenRedReserved8BitPerColor) {
      Format = L"32-bit BGR";
    } else if ((Gop->Mode->Info->PixelFormat == PixelBitMask) &&
               (Gop->Mode->Info->PixelInformation.RedMask == 0xf800) &&
               (Gop->Mode->Info->PixelInformation.GreenMask == 0x07e0) &&
               (Gop->Mode->Info->PixelInformation.BlueMask == 0x001f)) {
      Format = L"RGB565";
    }
    Print (L"Display: %u x %u, %s (framebuffer 0x%Lx)\n",
           Gop->Mode->Info->HorizontalResolution, Gop->Mode->Info->VerticalResolution,
           Format, Gop->Mode->FrameBufferBase);
  } else {
    Print (L"Console graphics unavailable\n");
  }

  ShowTimerIrq ();
  ShowStorage ();
  Print (L"\nVolume keys: test input. Home/Enter or Escape: exit.\n");
  for ( ; ; ) {
    Status = gBS->WaitForEvent (1, &SystemTable->ConIn->WaitForKey, &Index);
    if (EFI_ERROR (Status)) {
      return Status;
    }

    Status = SystemTable->ConIn->ReadKeyStroke (SystemTable->ConIn, &Key);
    if (Status == EFI_NOT_READY) {
      continue;
    }

    if (EFI_ERROR (Status)) {
      return Status;
    }

    if ((Key.UnicodeChar == CHAR_CARRIAGE_RETURN) || (Key.ScanCode == SCAN_ESC)) {
      return EFI_SUCCESS;
    }

    Print (L"Key: scan 0x%04x, Unicode 0x%04x\n", Key.ScanCode, Key.UnicodeChar);
  }
}
