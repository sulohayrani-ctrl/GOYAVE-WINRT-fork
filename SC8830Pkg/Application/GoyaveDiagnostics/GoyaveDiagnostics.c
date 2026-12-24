/** @file
  Adapted from GoyaWifiDiag in samsung-goya/edk2-goyawifi, which was inspired
  by RossaDiag. Use UEFI protocols to avoid touching Goya-specific registers.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>
#include <PiDxe.h>
#include <Library/BaseLib.h>
#include <Library/ArmLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/GraphicsOutput.h>
#include <Protocol/AcpiSystemDescriptionTable.h>
#include <IndustryStandard/Acpi50.h>

#include "DiagMenu.h"
#include <Library/HobLib.h>
#include <Guid/GoyaveFramebufferHandoff.h>
#include <Guid/GoyaveTouchHandoff.h>

STATIC
VOID
ShowCounter (
  VOID
  )
{
  if (ArmIsArchTimerImplemented () == 0) {
    Print (L"ARM generic timer: not reported by the CPU.\n");
    return;
  }
  UINT32 Frequency = ArmReadCntFrq ();
  UINT64 Counter = ArmReadCntPct ();
  UINT32 Reference = MmioRead32 (0x40230004U); // Spreadtrum 1 kHz SYSCNT.
  UINT32 Elapsed = 0;

  // The physical counter is already read by this platform's TimerLib.
  // Measure it independently of CNTFRQ, but never use the estimate to
  // configure a privileged timer or advertise an unverified GTDT.
  for (UINTN Poll = 0; (Poll < 200000) && (Elapsed < 16); Poll++) {
    Elapsed = MmioRead32 (0x40230004U) - Reference;
  }
  UINT64 Ticks = ArmReadCntPct () - Counter;
  Print (L"ARM generic timer frequency: %u Hz%s\n", Frequency,
         Frequency == 0 ? L" (not initialized)" : L"");
  if ((Elapsed >= 16) && (Elapsed <= 250) && (Ticks <= MAX_UINT32)) {
    UINT64 Estimate = DivU64x32 (MultU64x32 (Ticks, 1000), Elapsed);
    Print (L"ARM counter: %s / measured ~%Lu Hz\n",
           Ticks != 0 ? L"advancing" : L"stationary", Estimate);
  } else {
    Print (L"ARM counter: %s / SYSCNT reference unavailable\n",
           Ticks != 0 ? L"advancing" : L"no observed change");
  }
}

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
  ShowCounter ();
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

STATIC
VOID
ShowDisplay (
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop OPTIONAL
  )
{
  CONST CHAR16 *Format = L"other";
  if ((Gop == NULL) || (Gop->Mode == NULL) || (Gop->Mode->Info == NULL)) {
    Print (L"Console graphics unavailable\n");
    return;
  }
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
  EFI_HOB_GUID_TYPE *Hob = GetFirstGuidHob (&gGoyaveFramebufferHandoffGuid);
  if ((Hob != NULL) && (GET_GUID_HOB_DATA_SIZE (Hob) >= sizeof (GOYAVE_FRAMEBUFFER_HANDOFF))) {
    CONST GOYAVE_FRAMEBUFFER_HANDOFF *Display = GET_GUID_HOB_DATA (Hob);
    static CONST CHAR16 *CONST Results[] = {
      L"not requested", L"configuration failed", L"display pipeline not ready",
      L"stock framebuffer address differs", L"stock geometry differs",
      L"stock layer format differs", L"switch timed out", L"active",
      L"rollback failed"
    };
    if (Display->BgrxResult < ARRAY_SIZE (Results)) {
      Print (L"32-bit scanout: %s%s\n", Results[Display->BgrxResult],
             Display->ConfirmedByIrq ? L" (fresh update IRQ)" : L"");
      if (Display->BgrxResult >= GoyaveBgrxPipeline) {
        Print (L"Stock scanout: programmed 0x%08x, shadow 0x%08x\n",
               Display->ProgrammedBase, Display->ShadowBase);
      }
      if (Display->BgrxResult >= GoyaveBgrxTimeout) {
        Print (L"32-bit trial: shadow 0x%08x, layer 0x%08x, IRQ 0x%08x\n",
               Display->TrialShadow, Display->TrialLayer, Display->TrialIrq);
      }
    }
  }
}

EFI_STATUS
EFIAPI
GoyaveDiagnosticsMain (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop = NULL;
  static CONST CHAR16 *CONST Items[] = {
    L"Color bars",
    L"Touch tracker",
    L"Display and ACPI",
    L"Timer and storage",
    L"Trace WinPE",
    L"Back to setup"
  };

  if ((SystemTable->ConOut == NULL) || (SystemTable->ConIn == NULL)) {
    return EFI_UNSUPPORTED;
  }
  gBS->HandleProtocol (SystemTable->ConsoleOutHandle, &gEfiGraphicsOutputProtocolGuid, (VOID **)&Gop);
  for ( ; ; ) {
    UINTN Choice = ChooseDiagnostic (Gop, L"Goyave Diagnostics", L"SC8830  /  Select a diagnostic",
                                     Items, ARRAY_SIZE (Items), TRUE);
    SystemTable->ConOut->ClearScreen (SystemTable->ConOut);
    switch (Choice) {
      case 0:
        TestColors (SystemTable, Gop);
        break;
      case 1:
        TestTouchTracking (Gop);
        break;
      case 2:
        ShowDisplay (Gop);
        ShowAcpi ();
        EFI_HOB_GUID_TYPE *TouchHob = GetFirstGuidHob (&gGoyaveTouchHandoffGuid);
        if (TouchHob != NULL && GET_GUID_HOB_DATA_SIZE (TouchHob) >= sizeof (GOYAVE_TOUCH_HANDOFF)) {
          CONST GOYAVE_TOUCH_HANDOFF *Touch = GET_GUID_HOB_DATA (TouchHob);
          Print (L"Touch: driver %r / MIP %r / power %r%s\n",
                 Touch->DriverStatus, Touch->ProbeStatus, Touch->PowerStatus,
                 Touch->Mip ? L" (MMS449 detected)" : L"");
          if (Touch->ProbeStatus != EFI_NOT_STARTED) {
            Print (L"MIP geometry %u x %u, nodes %u/%u, ready 0x%02x%s\n",
                   Touch->RawWidth, Touch->RawHeight, Touch->NodesX, Touch->NodesY, Touch->ReadyCode,
                   Touch->GeometryFromDt ? L" (using DT dimensions)" : L"");
          }
        }
        Print (L"\nTap or press a key to return.\n");
        WaitDiagnosticInput ();
        break;
      case 3:
        ShowTimerIrq ();
        ShowStorage ();
        Print (L"\nTap or press a key to return.\n");
        WaitDiagnosticInput ();
        break;
      case 4:
        TraceWindows (Gop);
        break;
      default:
        return EFI_SUCCESS;
    }
  }
}
