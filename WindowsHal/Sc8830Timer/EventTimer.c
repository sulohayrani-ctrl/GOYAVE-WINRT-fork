/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "EventTimer.h"

/* Offsets from AP timer bank 0 channel 1, as in SprdTimerDxe. */
#define TIMER_LOAD       0x00U
#define TIMER_CONTROL    0x08U
#define TIMER_INTERRUPT  0x0cU
#define IRQ_ENABLE       (1U << 0)
#define IRQ_CLEAR        (1U << 3)
#define LOAD_BUSY        (1U << 4)
#define PERIODIC         (1U << 6)
#define ENABLE           (1U << 7)
#define BUSY_POLL_LIMIT  4096U

static int Valid(const SC8830_EVENT_TIMER *timer)
{
  return timer != 0 && timer->read32 != 0 && timer->write32 != 0;
}

SC8830_TIMER_RESULT Sc8830EventArm(SC8830_EVENT_TIMER *timer,
                                   SC8830_TIMER_MODE mode,
                                   uint64_t ticks)
{
  uint32_t attempt;
  if (!Valid(timer) || (mode != Sc8830OneShot && mode != Sc8830Periodic) ||
      ticks == 0 || ticks > UINT32_MAX) {
    return Sc8830TimerInvalid;
  }

  /* A timed-out rearm leaves the previous timer and state untouched. */
  for (attempt = 0; attempt < BUSY_POLL_LIMIT; ++attempt) {
    if ((timer->read32(timer->context, TIMER_INTERRUPT) & LOAD_BUSY) == 0) {
      break;
    }
  }
  if (attempt == BUSY_POLL_LIMIT) {
    return Sc8830TimerBusy;
  }

  timer->write32(timer->context, TIMER_CONTROL, 0);
  timer->write32(timer->context, TIMER_INTERRUPT, IRQ_CLEAR);
  timer->write32(timer->context, TIMER_LOAD, (uint32_t)ticks);
  timer->write32(timer->context, TIMER_INTERRUPT, IRQ_ENABLE);
  timer->write32(timer->context, TIMER_CONTROL,
                 ENABLE | (mode == Sc8830Periodic ? PERIODIC : 0));
  timer->armed = 1;
  return Sc8830TimerOk;
}

SC8830_TIMER_RESULT Sc8830EventAcknowledge(SC8830_EVENT_TIMER *timer)
{
  if (!Valid(timer)) {
    return Sc8830TimerInvalid;
  }
  timer->write32(timer->context, TIMER_INTERRUPT,
                 IRQ_CLEAR | (timer->armed ? IRQ_ENABLE : 0));
  /* Flush the device write before the caller completes the GIC interrupt. */
  (void)timer->read32(timer->context, TIMER_INTERRUPT);
  return Sc8830TimerOk;
}

SC8830_TIMER_RESULT Sc8830EventStop(SC8830_EVENT_TIMER *timer)
{
  if (!Valid(timer)) {
    return Sc8830TimerInvalid;
  }
  timer->write32(timer->context, TIMER_CONTROL, 0);
  timer->write32(timer->context, TIMER_INTERRUPT, IRQ_CLEAR);
  (void)timer->read32(timer->context, TIMER_INTERRUPT);
  timer->armed = 0;
  return Sc8830TimerOk;
}
