/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Library/IoLib.h>
#include "TouchPower.h"

// ADI bus access matches the board's analog keypad driver.
// The MELFAS DT describes these SC2723S vddsim2 fields. Samsung's MMS449
// driver uses 3.3 V (trim 210 at 10 mV steps from 1.2 V).
#define ADI_CLOCK_ENABLE  0x402e0000U
#define ADI_CONFIG        0x4003001cU
#define ADI_READ_COMMAND  0x40030024U
#define ADI_READ_DATA     0x40030028U
#define ADI_FIFO_STATUS   0x4003002cU
#define CHIP_ID_HIGH      0x40038940U
#define SIM2_PD_REG       0x40038814U
#define SIM2_TRIM_REG     0x4003882cU
#define SIM2_PD_MASK      BIT3
#define SIM2_TRIM_MASK    0xff00U
#define SIM2_TRIM_3V3     0xd200U

STATIC BOOLEAN
WaitAdi (IN UINTN Register, IN UINT32 Mask, IN UINT32 Expected, OUT UINT32 *Data)
{
  for (UINTN Attempt = 0; Attempt < 2000; Attempt++) {
    *Data = MmioRead32 (Register);
    if ((*Data != MAX_UINT32) && ((*Data & Mask) == Expected)) {
      return TRUE;
    }
  }
  return FALSE;
}

STATIC BOOLEAN
ReadAdi (IN UINT32 Address, IN UINT32 AddressMask, OUT UINT32 *Value)
{
  UINT32 Reply;
  if (!WaitAdi (ADI_READ_DATA, BIT31, 0, &Reply)) {
    return FALSE;
  }
  MmioWrite32 (ADI_READ_COMMAND, Address);
  if (!WaitAdi (ADI_READ_DATA, BIT31, 0, &Reply) ||
      ((Reply >> 16) & AddressMask) != (Address & AddressMask)) {
    return FALSE;
  }
  *Value = Reply & MAX_UINT16;
  return TRUE;
}

STATIC BOOLEAN
SetAdiBits (IN UINT32 Address, IN UINT32 AddressMask, IN UINT32 Mask, IN UINT32 Bits)
{
  UINT32 Old;
  UINT32 Reply;
  if (!ReadAdi (Address, AddressMask, &Old)) {
    return FALSE;
  }
  if ((Old & Mask) == Bits) {
    return TRUE;
  }
  if (!WaitAdi (ADI_FIFO_STATUS, BIT10, BIT10, &Reply)) {
    return FALSE;
  }
  MmioWrite32 (Address, (Old & ~Mask) | Bits);
  return WaitAdi (ADI_FIFO_STATUS, BIT10, BIT10, &Reply) &&
         ReadAdi (Address, AddressMask, &Reply) && ((Reply & Mask) == Bits);
}

EFI_STATUS
EnableMms449Rail (OUT GOYAVE_TOUCH_POWER *Power)
{
  UINT32 Config;
  UINT32 Data;
  INT32 Bits;

  Power->Changed = FALSE;
  MmioOr32 (ADI_CLOCK_ENABLE, BIT16);
  Config = MmioRead32 (ADI_CONFIG);
  Bits = (INT32)(Config & 0x3f) - (INT32)((Config >> 11) & 0x1f) + 1;
  if (Config == MAX_UINT32 || Bits < 9 || Bits > 15) {
    return EFI_UNSUPPORTED;
  }
  Power->AddressMask = (1U << Bits) - 1;
  if (!ReadAdi (CHIP_ID_HIGH, Power->AddressMask, &Data) || Data != 0x2723) {
    return EFI_UNSUPPORTED;
  }
  if (!ReadAdi (SIM2_PD_REG, Power->AddressMask, &Data)) {
    return EFI_DEVICE_ERROR;
  }
  if ((Data & SIM2_PD_MASK) == 0) {
    // Never change the voltage of an already powered rail.
    return EFI_ALREADY_STARTED;
  }
  if (!ReadAdi (SIM2_TRIM_REG, Power->AddressMask, &Data)) {
    return EFI_DEVICE_ERROR;
  }
  Power->OldTrim = Data & SIM2_TRIM_MASK;
  Power->Changed = TRUE;
  if (!SetAdiBits (SIM2_TRIM_REG, Power->AddressMask, SIM2_TRIM_MASK, SIM2_TRIM_3V3) ||
      !SetAdiBits (SIM2_PD_REG, Power->AddressMask, SIM2_PD_MASK, 0)) {
    RestoreMms449Rail (Power);
    return EFI_DEVICE_ERROR;
  }
  return EFI_SUCCESS;
}

BOOLEAN
RestoreMms449Rail (IN OUT GOYAVE_TOUCH_POWER *Power)
{
  if (!Power->Changed) {
    return TRUE;
  }
  // Keep the trim unchanged unless power-down succeeded.
  if (!SetAdiBits (SIM2_PD_REG, Power->AddressMask, SIM2_PD_MASK, SIM2_PD_MASK) ||
      !SetAdiBits (SIM2_TRIM_REG, Power->AddressMask, SIM2_TRIM_MASK, Power->OldTrim)) {
    return FALSE;
  }
  Power->Changed = FALSE;
  return TRUE;
}
