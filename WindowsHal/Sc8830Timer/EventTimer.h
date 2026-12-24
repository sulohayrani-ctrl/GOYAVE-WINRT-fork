/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef SC8830_EVENT_TIMER_H
#define SC8830_EVENT_TIMER_H

#include <stdint.h>

/* The caller maps AP timer bank 0 channel 1 and serializes all operations. */
typedef struct {
  void *context;
  uint32_t (*read32)(void *context, uint32_t offset);
  void (*write32)(void *context, uint32_t offset, uint32_t value);
  int armed;
} SC8830_EVENT_TIMER;

typedef enum {
  Sc8830TimerOk,
  Sc8830TimerInvalid,
  Sc8830TimerBusy
} SC8830_TIMER_RESULT;

typedef enum {
  Sc8830OneShot,
  Sc8830Periodic
} SC8830_TIMER_MODE;

SC8830_TIMER_RESULT Sc8830EventArm(SC8830_EVENT_TIMER *timer,
                                   SC8830_TIMER_MODE mode,
                                   uint64_t ticks);
SC8830_TIMER_RESULT Sc8830EventAcknowledge(SC8830_EVENT_TIMER *timer);
SC8830_TIMER_RESULT Sc8830EventStop(SC8830_EVENT_TIMER *timer);

#endif
