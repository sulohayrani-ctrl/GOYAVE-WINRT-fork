/** @file Touch reports and navigation for the Goyave panel.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#ifndef GOYAVE_TOUCH_REPORT_H
#define GOYAVE_TOUCH_REPORT_H

#include <Uefi.h>

typedef enum {
  TouchNoReport,
  TouchContact,
  TouchRelease,
  TouchCancel
} TOUCH_REPORT;

typedef struct {
  UINT16 X;
  UINT16 Y;
} TOUCH_POINT;

#define TOUCH_MAX_X  1023
#define TOUCH_MAX_Y  599
#define MMS_REPORT_SIZE  30

TOUCH_REPORT
DecodeBt532 (
  IN CONST UINT8   *Data,
  IN UINTN         Size,
  IN UINTN         Mode,
  OUT TOUCH_POINT  *Point
  );

TOUCH_REPORT
DecodeMelfas (
  IN CONST UINT8   *Data,
  IN UINTN         Size,
  IN OUT UINT8     *ActiveId,
  OUT TOUCH_POINT  *Point
  );

TOUCH_REPORT
DecodeMms449 (
  IN UINT8         Header,
  IN CONST UINT8   *Data,
  IN UINTN         Size,
  IN UINT16        MaxX,
  IN UINT16        MaxY,
  IN OUT UINT8     *ActiveId,
  OUT TOUCH_POINT  *Point
  );

EFI_INPUT_KEY
TouchNavigationKey (
  IN TOUCH_POINT  Start,
  IN TOUCH_POINT  End
  );

#endif
