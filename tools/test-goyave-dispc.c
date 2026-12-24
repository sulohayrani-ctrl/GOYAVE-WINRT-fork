/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* Exercise the scanout transition with a simulated MMIO latch and failures. */
#include <assert.h>
#include <Uefi.h>
#include <Library/IoLib.h>
#include <Library/TimerLib.h>
#include "../SC8830Pkg/Drivers/SimpleFbDxe/Dispc.h"

#define STOCK 0x9eef4000U
#define BGRX  0x9f0f4000U
#define BASE  0x20800000U

static UINT32 Registers[64];
static UINTN Writes;
static UINTN Delays;
static BOOLEAN RejectBgrx;
static BOOLEAN NoShadow;
static BOOLEAN UpdateIrq;
static BOOLEAN StaleIrq;

UINT32 EFIAPI MmioRead32 (UINTN Address) {
  assert (Address >= BASE && Address < BASE + sizeof (Registers));
  return Registers[(Address - BASE) / 4];
}

UINT32 EFIAPI MmioWrite32 (UINTN Address, UINT32 Value) {
  assert (Address >= BASE && Address < BASE + sizeof (Registers));
  Writes++;
  if (Address == BASE + 0x74) {
    assert (Value == BIT4);
    if (!StaleIrq) {
      Registers[0x7c / 4] &= ~Value;
    }
  } else {
    Registers[(Address - BASE) / 4] = Value;
  }
  return Value;
}

UINT32 EFIAPI MmioOr32 (UINTN Address, UINT32 Bits) {
  UINT32 Old = MmioRead32 (Address);
  UINT32 Value = MmioWrite32 (Address, Old | Bits);
  assert (Address == BASE + 0x80);
  if ((Old & BIT5) == 0 && (!RejectBgrx || Registers[0x44 / 4] == STOCK)) {
    if (!NoShadow) {
      Registers[0xe4 / 4] = Registers[0x44 / 4];
      Registers[0xe0 / 4] = Registers[0x40 / 4];
    }
    if (UpdateIrq) {
      Registers[0x7c / 4] |= BIT4 | BIT5;
    }
  }
  return Value;
}

UINTN EFIAPI MicroSecondDelay (UINTN Delay) {
  Delays++;
  return Delay;
}

static void StartStock (void) {
  Registers[0] = BIT0 | BIT4 | BIT16;
  Registers[0x40 / 4] = 0x255;
  Registers[0x44 / 4] = STOCK;
  Registers[0x48 / 4] = (600U << 16) | 1024;
  Registers[0x4c / 4] = 1024;
  Registers[0x54 / 4] = 0x77;
  Registers[0x80 / 4] = 0;
  Registers[0x7c / 4] = 0;
  Registers[0xe0 / 4] = 0x255;
  Registers[0xe4 / 4] = STOCK;
  Writes = Delays = 0;
}

int main (void) {
  GOYAVE_DISPC_STATE Previous;
  GOYAVE_FRAMEBUFFER_HANDOFF Display = {0};
  UINT32 StockBase;
  UINT32 BgrxBase;

  StartStock ();
  Registers[0x44 / 4] = BGRX;
  Registers[0xe4 / 4] = BGRX;
  assert (DispcSelectBuffers (STOCK, 1024, 600, &StockBase, &BgrxBase, &Display));
  assert (StockBase == BGRX && BgrxBase >= BGRX + 1024 * 600 * 2);
  assert (BgrxBase + 1024 * 600 * 4 <= STOCK + GOYAVE_DISPLAY_RESERVE_SIZE);
  Registers[0xe4 / 4] = STOCK;
  assert (!DispcSelectBuffers (STOCK, 1024, 600, &StockBase, &BgrxBase, &Display));
  assert (Display.BgrxResult == GoyaveBgrxAddress && Writes == 0);

  StartStock ();
  Registers[0x4c / 4] = 800;
  assert (DispcEnableBgrx (STOCK, BGRX, 1024, 600, &Previous) == EFI_UNSUPPORTED);
  assert (Writes == 0 && Previous.Result == GoyaveBgrxGeometry);

  StartStock ();
  Registers[0x80 / 4] = BIT5; // Stale update request left by the bootloader.
  Registers[0x40 / 4] &= ~BIT2; // Bootloader chose per-pixel alpha.
  assert (DispcEnableBgrx (STOCK, BGRX, 1024, 600, &Previous) == EFI_SUCCESS);
  assert (Previous.Result == GoyaveBgrxActive && Registers[0x54 / 4] == 0xff);
  assert (Registers[0xe4 / 4] == BGRX && Registers[0xe0 / 4] == 0x035);
  assert (Registers[0] == (BIT4 | BIT0));
  assert (DispcRestoreRgb565 (STOCK, &Previous));
  assert (Registers[0xe4 / 4] == STOCK && Registers[0xe0 / 4] == 0x251);
  assert (Registers[0x54 / 4] == 0x77);

  StartStock ();
  RejectBgrx = TRUE;
  assert (DispcEnableBgrx (STOCK, BGRX, 1024, 600, &Previous) == EFI_TIMEOUT);
  assert (Previous.Result == GoyaveBgrxTimeout && Registers[0x54 / 4] == 0x77);
  assert (Delays == 5000 && Registers[0x44 / 4] == STOCK && Registers[0xe4 / 4] == STOCK);
  assert (Registers[0] == (BIT16 | BIT4 | BIT0));
  StartStock ();
  NoShadow = TRUE;
  Registers[0xe4 / 4] = 0;
  Registers[0xe0 / 4] = 0;
  assert (DispcSelectBuffers (STOCK, 1024, 600, &StockBase, &BgrxBase, &Display));
  assert (DispcEnableBgrx (StockBase, BgrxBase, 1024, 600, &Previous) == EFI_TIMEOUT);
  assert (Registers[0x44 / 4] == STOCK && Registers[0xe4 / 4] == 0);

  StartStock ();
  Registers[0xe4 / 4] = Registers[0xe0 / 4] = 0;
  Registers[0x7c / 4] = BIT4 | BIT5; // Had an IRQ, but it won't clear.
  StaleIrq = TRUE;
  assert (DispcEnableBgrx (STOCK, BGRX, 1024, 600, &Previous) == EFI_TIMEOUT);
  assert (!Previous.ConfirmedByIrq && Registers[0x44 / 4] == STOCK);

  StartStock ();
  Registers[0xe4 / 4] = Registers[0xe0 / 4] = 0;
  Registers[0x7c / 4] = BIT4 | BIT5;
  StaleIrq = FALSE;
  RejectBgrx = FALSE;
  UpdateIrq = TRUE;
  assert (DispcEnableBgrx (STOCK, BGRX, 1024, 600, &Previous) == EFI_SUCCESS);
  assert (Previous.ConfirmedByIrq && Previous.AttemptInterrupt == 0x30);
  assert (Registers[0x40 / 4] == 0x035); // Native byte order, no swap, opaque alpha.
  assert (DispcRestoreRgb565 (STOCK, &Previous));
  assert (Registers[0x44 / 4] == STOCK);
  return 0;
}
