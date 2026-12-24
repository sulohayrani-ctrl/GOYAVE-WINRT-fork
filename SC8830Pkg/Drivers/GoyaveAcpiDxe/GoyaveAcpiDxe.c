/** @file
  Publish a minimal ACPI 5.0 boot platform for the Goyave.
  Adapted from the GOYAVE-WINRT SM-T116 WinPE ACPI Test source release.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>
#include <IndustryStandard/Acpi50.h>
#include <Library/ArmLib.h>
#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/PcdLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/AcpiTable.h>

#define TABLE_HEADER(Signature, Type, Revision) \
  { Signature, sizeof (Type), Revision, 0, { 'G', 'O', 'Y', 'A', 'V', 'E' }, \
    SIGNATURE_64 ('G', 'O', 'Y', 'A', 'V', 'E', ' ', ' '), 1, SIGNATURE_32 ('E', 'D', 'K', '2'), 1 }

#pragma pack(1)
typedef struct {
  EFI_ACPI_DESCRIPTION_HEADER    Header;
  UINT8                          Aml[35];
} GOYAVE_DSDT;

typedef struct {
  EFI_ACPI_5_0_MULTIPLE_APIC_DESCRIPTION_TABLE_HEADER    Header;
  EFI_ACPI_5_0_GIC_STRUCTURE                            Gicc;
  EFI_ACPI_5_0_GIC_DISTRIBUTOR_STRUCTURE                Gicd;
} GOYAVE_MADT;
#pragma pack()

STATIC EFI_ACPI_5_0_FIRMWARE_ACPI_CONTROL_STRUCTURE  mFacs = {
  .Signature = EFI_ACPI_5_0_FIRMWARE_ACPI_CONTROL_STRUCTURE_SIGNATURE,
  .Length    = sizeof (mFacs),
  .Version   = EFI_ACPI_5_0_FIRMWARE_ACPI_CONTROL_STRUCTURE_VERSION
};

STATIC GOYAVE_DSDT  mDsdt = {
  TABLE_HEADER (EFI_ACPI_5_0_DIFFERENTIATED_SYSTEM_DESCRIPTION_TABLE_SIGNATURE,
                GOYAVE_DSDT, EFI_ACPI_5_0_DIFFERENTIATED_SYSTEM_DESCRIPTION_TABLE_REVISION),
  // Scope (\_SB) { Device (CPU0) { Name (_HID, "ACPI0007") Name (_UID, Zero) } }
  // Expose only the boot CPU until secondary CPU startup is implemented.
  { 0x10, 0x22, 0x5C, '_', 'S', 'B', '_', 0x5B, 0x82, 0x1A, 'C', 'P', 'U', '0',
    0x08, '_', 'H', 'I', 'D', 0x0D, 'A', 'C', 'P', 'I', '0', '0', '0', '7', 0,
    0x08, '_', 'U', 'I', 'D', 0 }
};

STATIC EFI_ACPI_5_0_FIXED_ACPI_DESCRIPTION_TABLE  mFadt = {
  .Header = TABLE_HEADER (EFI_ACPI_5_0_FIXED_ACPI_DESCRIPTION_TABLE_SIGNATURE,
                          EFI_ACPI_5_0_FIXED_ACPI_DESCRIPTION_TABLE,
                          EFI_ACPI_5_0_FIXED_ACPI_DESCRIPTION_TABLE_REVISION),
  .PreferredPmProfile = EFI_ACPI_5_0_PM_PROFILE_TABLET,
  .Flags              = EFI_ACPI_5_0_HW_REDUCED_ACPI
};

STATIC GOYAVE_MADT  mMadt = {
  .Header.Header = TABLE_HEADER (EFI_ACPI_5_0_MULTIPLE_APIC_DESCRIPTION_TABLE_SIGNATURE,
                                  GOYAVE_MADT, EFI_ACPI_5_0_MULTIPLE_APIC_DESCRIPTION_TABLE_REVISION),
  .Gicc = {
    .Type                = EFI_ACPI_5_0_GIC,
    .Length              = sizeof (EFI_ACPI_5_0_GIC_STRUCTURE),
    .Flags               = EFI_ACPI_5_0_GIC_ENABLED,
    .PhysicalBaseAddress = FixedPcdGet64 (PcdGicInterruptInterfaceBase)
  },
  .Gicd = {
    .Type                = EFI_ACPI_5_0_GICD,
    .Length              = sizeof (EFI_ACPI_5_0_GIC_DISTRIBUTOR_STRUCTURE),
    .PhysicalBaseAddress = FixedPcdGet64 (PcdGicDistributorBase)
  }
};

#define TIMER_FLAGS  EFI_ACPI_5_0_GTDT_TIMER_FLAG_TIMER_INTERRUPT_POLARITY

STATIC EFI_ACPI_5_0_GENERIC_TIMER_DESCRIPTION_TABLE  mGtdt = {
  .Header = TABLE_HEADER (EFI_ACPI_5_0_GENERIC_TIMER_DESCRIPTION_TABLE_SIGNATURE,
                          EFI_ACPI_5_0_GENERIC_TIMER_DESCRIPTION_TABLE,
                          EFI_ACPI_5_0_GENERIC_TIMER_DESCRIPTION_TABLE_REVISION),
  .PhysicalAddress           = MAX_UINT64,
  .SecurePL1TimerGSIV         = FixedPcdGet32 (PcdArmArchTimerSecIntrNum),
  .SecurePL1TimerFlags        = TIMER_FLAGS,
  .NonSecurePL1TimerGSIV      = FixedPcdGet32 (PcdArmArchTimerIntrNum),
  .NonSecurePL1TimerFlags     = TIMER_FLAGS,
  .VirtualTimerGSIV          = FixedPcdGet32 (PcdArmArchTimerVirtIntrNum),
  .VirtualTimerFlags         = TIMER_FLAGS,
  .NonSecurePL2TimerGSIV      = FixedPcdGet32 (PcdArmArchTimerHypIntrNum),
  .NonSecurePL2TimerFlags     = TIMER_FLAGS
};

STATIC
BOOLEAN
ArmCounterRuns (
  VOID
  )
{
  UINT64  Start;
  UINTN   Index;

  if ((ArmIsArchTimerImplemented () == 0) || (ArmReadCntFrq () == 0)) {
    return FALSE;
  }

  // No stalls or timer writes: the counter can be stopped on this platform.
  Start = ArmReadCntPct ();
  for (Index = 0; Index < 4096; ++Index) {
    if (ArmReadCntPct () != Start) {
      return TRUE;
    }
  }

  return FALSE;
}

EFI_STATUS
EFIAPI
GoyaveAcpiInitialize (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_ACPI_TABLE_PROTOCOL  *Acpi;
  EFI_STATUS               Status;
  UINTN                    Index;
  UINTN                    Count;
  STATIC CONST struct {
    VOID     *Data;
    UINTN    Size;
  } Tables[] = {
    { &mFacs, sizeof (mFacs) },
    { &mDsdt, sizeof (mDsdt) },
    { &mFadt, sizeof (mFadt) },
    { &mMadt, sizeof (mMadt) },
    { &mGtdt, sizeof (mGtdt) },
  };
  UINTN  Keys[ARRAY_SIZE (Tables)];

  Status = gBS->LocateProtocol (&gEfiAcpiTableProtocolGuid, NULL, (VOID **)&Acpi);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Count = ARRAY_SIZE (Tables);
  if (!ArmCounterRuns ()) {
    // The last table describes the architected timer, not the SPRD DXE timer.
    --Count;
    DEBUG ((DEBUG_WARN, "Goyave ACPI: ARM counter unavailable; GTDT omitted\n"));
  }

  for (Index = 0; Index < Count; ++Index) {
    if (Index != 0) {
      EFI_ACPI_DESCRIPTION_HEADER  *Header;

      Header = Tables[Index].Data;
      Header->Checksum = 0;
      Header->Checksum = CalculateCheckSum8 (Tables[Index].Data, Tables[Index].Size);
    }

    Status = Acpi->InstallAcpiTable (Acpi, Tables[Index].Data, Tables[Index].Size, &Keys[Index]);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "Goyave ACPI: table %u failed: %r\n", (UINT32)Index, Status));
      while (Index > 0) {
        --Index;
        Acpi->UninstallAcpiTable (Acpi, Keys[Index]);
      }

      return Status;
    }
  }

  DEBUG ((DEBUG_INFO, "Goyave ACPI: published %u tables\n", (UINT32)Count));
  return EFI_SUCCESS;
}
