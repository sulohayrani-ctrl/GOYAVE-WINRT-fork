/** @file
  UEFI event timer for SC8830, using AP timer bank 0 channel 1.

  The Goyave stock Linux driver's broadcast clock event uses this 32 kHz
  channel, routed through AP INTC3 to GIC INTID 150 (SPI 118). The ARM generic counter
  used for delay and performance measurements is independent of this timer.

  Adapted from the GOYAVE-WINRT SM-T116 WinPE ACPI Test source release.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <PiDxe.h>

#include <Library/BaseLib.h>
#include <Library/IoLib.h>
#include <Library/PcdLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/HardwareInterrupt2.h>
#include <Protocol/Timer.h>

#define TIMER_LOAD        0x40220020U
#define TIMER_CONTROL     0x40220028U
#define TIMER_INTERRUPT   0x4022002CU
#define TIMER_IRQ_ENABLE  BIT0
#define TIMER_IRQ_CLEAR   BIT3
#define TIMER_LOAD_BUSY   BIT4
#define TIMER_PERIODIC    BIT6
#define TIMER_ENABLE      BIT7
#define TIMER_FREQUENCY   32768U
#define PERIOD_UNITS      10000000U

#define AON_APB_ENABLE    0x402E0000U
#define AP_APB_ENABLE     0x71300000U
#define AON_IRQ_ENABLE    0x40200008U
#define INTC3_IRQ_ENABLE  0x71700008U
#define INTC3_IRQ_DISABLE 0x7170000CU
#define TIMER_SPI         118U
#define TIMER_GIC_INTID   (32U + TIMER_SPI)
#define TIMER_INTC3_BIT   (1U << (TIMER_SPI - 96U))

STATIC EFI_HARDWARE_INTERRUPT2_PROTOCOL  *mInterrupt;
STATIC EFI_TIMER_NOTIFY                  mNotify;
STATIC UINT64                            mPeriod;

STATIC
EFI_STATUS
EFIAPI
RegisterHandler (
  IN EFI_TIMER_ARCH_PROTOCOL  *This,
  IN EFI_TIMER_NOTIFY         Notify
  )
{
  if ((Notify == NULL) && (mNotify == NULL)) {
    return EFI_INVALID_PARAMETER;
  }

  if ((Notify != NULL) && (mNotify != NULL)) {
    return EFI_ALREADY_STARTED;
  }

  mNotify = Notify;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
SetPeriod (
  IN EFI_TIMER_ARCH_PROTOCOL  *This,
  IN UINT64                   Period
  )
{
  EFI_TPL  OldTpl;
  UINT64   Ticks;
  UINTN    Attempt;

  // Reject an unrepresentable period before changing the current timer.
  if (Period > DivU64x32 (MultU64x32 (MAX_UINT32, PERIOD_UNITS), TIMER_FREQUENCY)) {
    return EFI_UNSUPPORTED;
  }

  Ticks = DivU64x32 (
            MultU64x32 (Period, TIMER_FREQUENCY) + PERIOD_UNITS - 1,
            PERIOD_UNITS
            );
  OldTpl = gBS->RaiseTPL (TPL_HIGH_LEVEL);
  if (Ticks != 0) {
    for (Attempt = 0; (MmioRead32 (TIMER_INTERRUPT) & TIMER_LOAD_BUSY) != 0; Attempt++) {
      if (Attempt == 4096) {
        gBS->RestoreTPL (OldTpl);
        return EFI_DEVICE_ERROR;
      }
    }
  }

  MmioWrite32 (TIMER_CONTROL, 0);
  MmioWrite32 (TIMER_INTERRUPT, TIMER_IRQ_CLEAR);
  mPeriod = DivU64x32 (MultU64x32 (Ticks, PERIOD_UNITS), TIMER_FREQUENCY);
  if (Ticks != 0) {
    MmioWrite32 (TIMER_LOAD, (UINT32)Ticks);
    MmioWrite32 (TIMER_INTERRUPT, TIMER_IRQ_ENABLE);
    MmioWrite32 (TIMER_CONTROL, TIMER_ENABLE | TIMER_PERIODIC);
  }

  gBS->RestoreTPL (OldTpl);
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
GetPeriod (
  IN  EFI_TIMER_ARCH_PROTOCOL  *This,
  OUT UINT64                   *Period
  )
{
  if (Period == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  *Period = mPeriod;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
GenerateSoftInterrupt (
  IN EFI_TIMER_ARCH_PROTOCOL  *This
  )
{
  return EFI_UNSUPPORTED;
}

STATIC EFI_TIMER_ARCH_PROTOCOL  mTimer = {
  RegisterHandler,
  SetPeriod,
  GetPeriod,
  GenerateSoftInterrupt
};

STATIC
VOID
EFIAPI
TimerInterrupt (
  IN HARDWARE_INTERRUPT_SOURCE  Source,
  IN EFI_SYSTEM_CONTEXT         Context
  )
{
  EFI_TPL  OldTpl;

  OldTpl = gBS->RaiseTPL (TPL_HIGH_LEVEL);
  // Deassert the timer before acknowledging its level interrupt at the GIC.
  MmioWrite32 (TIMER_INTERRUPT, TIMER_IRQ_CLEAR | ((mPeriod != 0) ? TIMER_IRQ_ENABLE : 0));
  MmioRead32 (TIMER_INTERRUPT);
  mInterrupt->EndOfInterrupt (mInterrupt, Source);
  if ((mNotify != NULL) && (mPeriod != 0)) {
    mNotify (mPeriod);
  }

  gBS->RestoreTPL (OldTpl);
}

STATIC
VOID
EFIAPI
StopAtExit (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  SetPeriod (&mTimer, 0);
  MmioWrite32 (INTC3_IRQ_DISABLE, TIMER_INTC3_BIT);
}

EFI_STATUS
EFIAPI
SprdTimerInitialize (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;
  EFI_HANDLE  Handle;
  EFI_EVENT   ExitEvent;

  Status = gBS->LocateProtocol (&gHardwareInterrupt2ProtocolGuid, NULL, (VOID **)&mInterrupt);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  MmioOr32 (AON_APB_ENABLE, BIT15 | BIT12); // AON interrupt mux and AP timer bank 0.
  MmioOr32 (AP_APB_ENABLE, BIT22);          // AP interrupt controller 3.
  StopAtExit (NULL, NULL);

  Status = mInterrupt->SetTriggerType (
                         mInterrupt,
                         TIMER_GIC_INTID,
                         EFI_HARDWARE_INTERRUPT2_TRIGGER_LEVEL_HIGH
                         );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = mInterrupt->RegisterInterruptSource (mInterrupt, TIMER_GIC_INTID, TimerInterrupt);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = gBS->CreateEvent (EVT_SIGNAL_EXIT_BOOT_SERVICES, TPL_NOTIFY, StopAtExit, NULL, &ExitEvent);
  if (!EFI_ERROR (Status)) {
    // The AON mux bit is shared by several timer sources; leave it enabled.
    MmioWrite32 (AON_IRQ_ENABLE, BIT2);
    MmioWrite32 (INTC3_IRQ_ENABLE, TIMER_INTC3_BIT);
    Status = SetPeriod (&mTimer, FixedPcdGet32 (PcdTimerPeriod));
    if (!EFI_ERROR (Status)) {
      Handle = NULL;
      Status = gBS->InstallMultipleProtocolInterfaces (&Handle, &gEfiTimerArchProtocolGuid, &mTimer, NULL);
    }

    if (EFI_ERROR (Status)) {
      StopAtExit (NULL, NULL);
      gBS->CloseEvent (ExitEvent);
    }
  }

  if (EFI_ERROR (Status)) {
    mInterrupt->RegisterInterruptSource (mInterrupt, TIMER_GIC_INTID, NULL);
  }

  return Status;
}
