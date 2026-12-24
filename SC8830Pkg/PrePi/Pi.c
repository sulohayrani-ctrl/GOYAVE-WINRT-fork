/** @file

  Copyright (c) 2011-2017, ARM Limited. All rights reserved.

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include <PiPei.h>
#include <Guid/GoyaveFramebufferHandoff.h>
#include <Guid/GoyaveTouchHandoff.h>

#include <Library/PrePiLib.h>
#include <Library/PrePiHobListPointerLib.h>

#include "Pi.h"

VOID
CEntryPoint (
  IN UINTN StackBase,
  IN UINTN StackSize
  )
{
  EFI_HOB_HANDOFF_INFO_TABLE  *HobList;
  EFI_STATUS                  Status;
  UINTN                       PoolBase;
  UINTN                       PoolSize;

  ArmEnableVFP ();
  ArmEnableBranchPrediction ();

  SerialPortInitialize ();
  DEBUG ((DEBUG_INFO, "\nGOYAVE-WINRT %s: PrePi (%a %a)\n",
          (CHAR16 *)PcdGetPtr (PcdFirmwareVersionString), __DATE__, __TIME__));

  PoolBase = FixedPcdGet32 (PcdUefiMemPoolBase);
  PoolSize = FixedPcdGet32 (PcdUefiMemPoolSize);
  DEBUG ((DEBUG_INFO, "PrePi: pool %p + %x, stack %p + %x\n",
          (VOID *)PoolBase, PoolSize, (VOID *)StackBase, StackSize));

  // The assembly stack is outside the PEI allocation pool.
  HobList = HobConstructor ((VOID *)PoolBase, PoolSize, (VOID *)PoolBase,
                            (VOID *)(PoolBase + PoolSize));
  PrePeiSetHobList (HobList);
  BuildStackHob (StackBase, StackSize);
  GOYAVE_FRAMEBUFFER_HANDOFF Display = { 0 };
  BuildGuidDataHob (&gGoyaveFramebufferHandoffGuid, &Display, sizeof (Display));
  GOYAVE_TOUCH_HANDOFF Touch = { .ProbeStatus = EFI_NOT_STARTED, .PowerStatus = EFI_NOT_STARTED,
                                .DriverStatus = EFI_NOT_STARTED, .ReadyCode = 0xff };
  BuildGuidDataHob (&gGoyaveTouchHandoffGuid, &Touch, sizeof (Touch));

  DEBUG ((DEBUG_INFO, "PrePi: configuring MMU\n"));
  Status = MemoryPeim ();
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "PrePi: MMU initialization failed: %r\n", Status));
    CpuDeadLoop ();
  }

  BuildCpuHob (32, PcdGet8 (PcdPrePiCpuIoSize));
  Status = PlatformPeim ();
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "PrePi: platform HOBs failed: %r\n", Status));
    CpuDeadLoop ();
  }

  // SEC needs to run library constructors by hand.
  DEBUG ((DEBUG_INFO, "PrePi: running library constructors\n"));
  ProcessLibraryConstructorList ();

  DEBUG ((DEBUG_INFO, "PrePi: decompressing DXE volume\n"));
  Status = DecompressFirstFv ();
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "PrePi: DXE volume decompression failed: %r\n", Status));
    CpuDeadLoop ();
  }

  DEBUG ((DEBUG_INFO, "PrePi: loading DXE core\n"));
  Status = LoadDxeCoreFromFv (NULL, 0);
  DEBUG ((DEBUG_ERROR, "PrePi: DXE core load returned: %r\n", Status));
  CpuDeadLoop ();
}
