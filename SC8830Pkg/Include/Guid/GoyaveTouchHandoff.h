/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef GOYAVE_TOUCH_HANDOFF_H
#define GOYAVE_TOUCH_HANDOFF_H
extern EFI_GUID gGoyaveTouchHandoffGuid;
typedef struct {
  EFI_STATUS ProbeStatus;
  EFI_STATUS PowerStatus;
  EFI_STATUS DriverStatus;
  BOOLEAN Mip;
} GOYAVE_TOUCH_HANDOFF;
#endif
