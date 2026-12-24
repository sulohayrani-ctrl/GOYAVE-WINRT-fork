/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef GOYAVE_TOUCH_POWER_H
#define GOYAVE_TOUCH_POWER_H
#include <Uefi.h>

typedef struct {
  UINT32 AddressMask;
  UINT32 OldTrim;
  BOOLEAN Changed;
} GOYAVE_TOUCH_POWER;

EFI_STATUS
EnableMms449Rail (OUT GOYAVE_TOUCH_POWER *Power);

BOOLEAN
RestoreMms449Rail (IN OUT GOYAVE_TOUCH_POWER *Power);
#endif
