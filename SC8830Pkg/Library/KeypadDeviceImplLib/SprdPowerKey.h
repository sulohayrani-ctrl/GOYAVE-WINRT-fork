/** @file
  SC8830 analog power button input.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#ifndef SPRD_POWER_KEY_H
#define SPRD_POWER_KEY_H

VOID
SprdPowerKeyInitialize (
  VOID
  );

BOOLEAN
SprdPowerKeyReleased (
  IN UINT64  Delta  // Nanoseconds since the last sample.
  );

#endif
