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
#include <Protocol/AcpiSystemDescriptionTable.h>
#include <IndustryStandard/Acpi50.h>

VOID TraceWindows (IN EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop);

STATIC
VOID
ShowAcpi (
  VOID
  )
{
  EFI_ACPI_SDT_PROTOCOL *Sdt;
  EFI_ACPI_SDT_HEADER *Table;
  EFI_ACPI_TABLE_VERSION Version;
  UINTN Key;
  BOOLEAN Fadt = FALSE;
  BOOLEAN Madt = FALSE;
  BOOLEAN Gtdt = FALSE;

  if (EFI_ERROR (gBS->LocateProtocol (&gEfiAcpiSdtProtocolGuid, NULL, (VOID **)&Sdt))) {
    Print (L"Experimental ACPI table list unavailable\n");
    return;
  }
  for (UINTN Index = 0; !EFI_ERROR (Sdt->GetAcpiTable (Index, &Table, &Version, &Key)); Index++) {
    Fadt |= Table->Signature == EFI_ACPI_5_0_FIXED_ACPI_DESCRIPTION_TABLE_SIGNATURE;
    Madt |= Table->Signature == EFI_ACPI_5_0_MULTIPLE_APIC_DESCRIPTION_TABLE_SIGNATURE;
    Gtdt |= Table->Signature == EFI_ACPI_5_0_GENERIC_TIMER_DESCRIPTION_TABLE_SIGNATURE;
  }
  Print (L"ACPI: FADT %s, MADT %s, GTDT %s\n",
         Fadt ? L"yes" : L"no", Madt ? L"yes" : L"no", Gtdt ? L"yes" : L"no");
}

STATIC
VOID
TestColors (
  IN EFI_SYSTEM_TABLE *SystemTable,
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop
  )
{
  static EFI_GRAPHICS_OUTPUT_BLT_PIXEL Colors[] = {
    { .Red = 255 }, { .Green = 255 }, { .Blue = 255 },
    { .Red = 255, .Green = 255, .Blue = 255 }
  };
  EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *Info;
  EFI_STATUS Status = EFI_SUCCESS;
  EFI_INPUT_KEY Key;
  UINTN EventIndex;

  if ((Gop == NULL) || (Gop->Mode == NULL) || (Gop->Mode->Info == NULL)) {
    Print (L"Color test unavailable: no graphics console.\n");
    return;
  }
  Info = Gop->Mode->Info;
  if (Info->HorizontalResolution < ARRAY_SIZE (Colors)) {
    return;
  }
  for (UINTN Index = 0; Index < ARRAY_SIZE (Colors); Index++) {
    UINTN Left = (UINTN)Info->HorizontalResolution * Index / ARRAY_SIZE (Colors);
    UINTN Right = (UINTN)Info->HorizontalResolution * (Index + 1) / ARRAY_SIZE (Colors);
    Status = Gop->Blt (Gop, &Colors[Index], EfiBltVideoFill, 0, 0,
                       Left, 0, Right - Left, Info->VerticalResolution, 0);
    if (EFI_ERROR (Status)) {
      break;
    }
  }
  if (!EFI_ERROR (Status)) {
    do {
      Status = gBS->WaitForEvent (1, &SystemTable->ConIn->WaitForKey, &EventIndex);
      if (EFI_ERROR (Status)) {
        break;
      }
      Status = SystemTable->ConIn->ReadKeyStroke (SystemTable->ConIn, &Key);
    } while (Status == EFI_NOT_READY);
  }
  SystemTable->ConOut->ClearScreen (SystemTable->ConOut);
  if (EFI_ERROR (Status)) {
    Print (L"Color test: %r\n", Status);
  }
}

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
  EFI_GRAPHICS_OUTPUT_PROTOCOL  *Gop = NULL;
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
  ShowAcpi ();
  Print (L"\nVolume Up: color bars (red, green, blue, white).\n");
  Print (L"Volume Down: trace Windows boot. Home/Enter or Escape: exit.\n");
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

    if (Key.ScanCode == SCAN_UP) {
      TestColors (SystemTable, Gop);
      Print (L"Volume Up: color bars. Volume Down: trace Windows. Home: exit.\n");
    } else if (Key.ScanCode == SCAN_DOWN) {
      TraceWindows (Gop);
    }
  }
}
