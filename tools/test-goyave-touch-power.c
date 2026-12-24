/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <assert.h>
#include "../SC8830Pkg/Drivers/GoyaveTouchDxe/TouchPower.c"

static UINT32 Pending;
static UINT32 Chip = 0x2723;
static UINT32 Pd = SIM2_PD_MASK | BIT7;
static UINT32 Trim = 0x3c55;
static UINTN RailWrites;
static BOOLEAN IgnoreEnable;

UINT32 EFIAPI MmioRead32 (UINTN Address) {
  switch (Address) {
    case ADI_CONFIG:
      return 11; // 12-bit ADI reply address.
    case ADI_FIFO_STATUS:
      return BIT10;
    case ADI_READ_DATA:
      switch (Pending) {
        case 0:
          return 0;
        case CHIP_ID_HIGH:
          return ((Pending & 0xfff) << 16) | Chip;
        case SIM2_PD_REG:
          return ((Pending & 0xfff) << 16) | Pd;
        case SIM2_TRIM_REG:
          return ((Pending & 0xfff) << 16) | Trim;
        default:
          assert (0);
      }
    default:
      assert (0);
  }
  return MAX_UINT32;
}

UINT32 EFIAPI MmioWrite32 (UINTN Address, UINT32 Value) {
  if (Address == ADI_READ_COMMAND) {
    Pending = Value;
  } else if (Address == SIM2_PD_REG) {
    if (!IgnoreEnable || (Value & SIM2_PD_MASK)) {
      Pd = Value;
    }
    RailWrites++;
  } else {
    assert (Address == SIM2_TRIM_REG);
    Trim = Value;
    RailWrites++;
  }
  return Value;
}

UINT32 EFIAPI MmioOr32 (UINTN Address, UINT32 Value) {
  assert (Address == ADI_CLOCK_ENABLE && Value == BIT16);
  return Value;
}

int main (void) {
  GOYAVE_TOUCH_POWER Power;
  Chip = 0x2713;
  assert (EnableMms449Rail (&Power) == EFI_UNSUPPORTED && RailWrites == 0);
  Chip = 0x2723;
  Pd = BIT7;
  assert (EnableMms449Rail (&Power) == EFI_ALREADY_STARTED && RailWrites == 0);

  Pd = SIM2_PD_MASK | BIT7;
  assert (EnableMms449Rail (&Power) == EFI_SUCCESS && Power.Changed);
  assert (Trim == 0xd255 && Pd == BIT7);
  assert (RestoreMms449Rail (&Power) && !Power.Changed);
  assert (Trim == 0x3c55 && Pd == (SIM2_PD_MASK | BIT7));

  IgnoreEnable = TRUE;
  assert (EnableMms449Rail (&Power) == EFI_DEVICE_ERROR);
  assert (!Power.Changed && Trim == 0x3c55 && Pd == (SIM2_PD_MASK | BIT7));
  return 0;
}
