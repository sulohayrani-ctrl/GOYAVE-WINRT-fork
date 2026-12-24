/** @file
  Poll analog EIC line 2 (active high), as described by the Goyave device tree.
  The SC8830 Linux adi.c and gpio-eic.c describe the ADI bus and EIC registers.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Base.h>
#include <Library/IoLib.h>

#include "SprdPowerKey.h"

#define AON_APB_ENABLE     0x402E0000U
#define AON_RTC_ENABLE     0x402E0010U
#define ADI_CLOCK          BIT16
#define EIC_CLOCK          BIT14
#define EIC_RTC_CLOCK      BIT6
#define ADI_CONFIG         0x4003001CU
#define ADI_READ_COMMAND   0x40030024U
#define ADI_READ_DATA      0x40030028U
#define ADI_FIFO_STATUS    0x4003002CU
#define ADI_READ_BUSY      BIT31
#define ADI_FIFO_EMPTY     BIT10
#define ADI_POLL_LIMIT     2000U
#define INIT_RETRY_NS      250000000ULL
#define ANA_EIC_DATA       0x40038100U
#define ANA_EIC_DATA_MASK  0x40038104U
#define ANA_MODULE_ENABLE  0x40038800U
#define ANA_RTC_ENABLE     0x40038808U
#define ANA_EIC_CLOCK      BIT3
#define POWER_KEY_BIT      BIT2

STATIC UINT32   mReadAddressMask;
STATIC UINT64   mInitRetry;
STATIC BOOLEAN  mReadPending;
STATIC BOOLEAN  mReady;
STATIC BOOLEAN  mArmed;
STATIC BOOLEAN  mPressed;

STATIC
BOOLEAN
WaitForBits (
  IN  UINTN   Address,
  IN  UINT32  Mask,
  IN  UINT32  Expected,
  OUT UINT32  *Value
  )
{
  UINTN  Attempt;

  for (Attempt = 0; Attempt < ADI_POLL_LIMIT; ++Attempt) {
    *Value = MmioRead32 (Address);
    if ((*Value != MAX_UINT32) && ((*Value & Mask) == Expected)) {
      return TRUE;
    }
  }

  return FALSE;
}

STATIC
BOOLEAN
ReadAnalog (
  IN  UINT32  Address,
  OUT UINT32  *Value
  )
{
  UINT32  Data;

  // The reply register describes the previous command, if any. Only wait
  // before issuing a command when one of our earlier reads timed out.
  if (mReadPending && !WaitForBits (ADI_READ_DATA, ADI_READ_BUSY, 0, &Data)) {
    return FALSE;
  }

  MmioWrite32 (ADI_READ_COMMAND, Address);
  mReadPending = !WaitForBits (ADI_READ_DATA, ADI_READ_BUSY, 0, &Data);
  if (mReadPending || (((Data >> 16) & mReadAddressMask) != (Address & mReadAddressMask))) {
    return FALSE;
  }

  *Value = Data & MAX_UINT16;
  return TRUE;
}

STATIC
BOOLEAN
EnableAnalogBits (
  IN UINT32  Address,
  IN UINT32  Mask
  )
{
  UINT32  Data;
  UINT32  Status;

  if (!ReadAnalog (Address, &Data)) {
    return FALSE;
  }

  if ((Data & Mask) == Mask) {
    return TRUE;
  }

  if (!WaitForBits (ADI_FIFO_STATUS, ADI_FIFO_EMPTY, ADI_FIFO_EMPTY, &Status)) {
    return FALSE;
  }

  MmioWrite32 (Address, Data | Mask);
  return WaitForBits (ADI_FIFO_STATUS, ADI_FIFO_EMPTY, ADI_FIFO_EMPTY, &Status) &&
         ReadAnalog (Address, &Data) && ((Data & Mask) == Mask);
}

VOID
SprdPowerKeyInitialize (
  VOID
  )
{
  MmioOr32 (AON_APB_ENABLE, ADI_CLOCK | EIC_CLOCK);
  MmioOr32 (AON_RTC_ENABLE, EIC_RTC_CLOCK);
}

STATIC
BOOLEAN
ConfigurePowerKey (
  VOID
  )
{
  UINT32  Config;
  INT32   AddressBits;

  // SC8830 embeds the low address bits in the read response. Derive their
  // width from the bootloader's ADI bus configuration, leaving it intact.
  Config = MmioRead32 (ADI_CONFIG);
  AddressBits = (INT32)(Config & 0x3F) - (INT32)((Config >> 11) & 0x1F) + 1;
  if ((AddressBits < 9) || (AddressBits > 15)) {
    return FALSE;
  }

  mReadAddressMask = (1U << AddressBits) - 1U;
  return EnableAnalogBits (ANA_MODULE_ENABLE, ANA_EIC_CLOCK) &&
         EnableAnalogBits (ANA_RTC_ENABLE, ANA_EIC_CLOCK) &&
         EnableAnalogBits (ANA_EIC_DATA_MASK, POWER_KEY_BIT);
}

BOOLEAN
SprdPowerKeyReleased (
  IN UINT64  Delta
  )
{
  UINT32   Data;
  BOOLEAN  Released;

  if (!mReady) {
    if (Delta < mInitRetry) {
      mInitRetry -= Delta;
      return FALSE;
    }

    mReady = ConfigurePowerKey ();
    if (!mReady) {
      mInitRetry = INIT_RETRY_NS;
      return FALSE;
    }
  }

  if (!ReadAnalog (ANA_EIC_DATA, &Data)) {
    // An invalid ADI transaction must not masquerade as a release.
    return FALSE;
  }

  if ((Data & POWER_KEY_BIT) != 0) {
    mPressed = mArmed;
    return FALSE;
  }

  // Require an idle sample before accepting a new press, and deliver one
  // selection on release even if the key was held across several polls.
  Released = mPressed;
  mArmed = TRUE;
  mPressed = FALSE;
  return Released;
}
