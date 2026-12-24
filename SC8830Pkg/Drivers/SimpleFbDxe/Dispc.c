/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Library/IoLib.h>
#include <Library/TimerLib.h>

#include "Dispc.h"

// SC8830 LCDC physical base from the goyave DT and vendor register map.
// The bootloader has already programmed the panel, DSI bridge and timings.
#define DISPC_BASE          0x20800000U
#define DISPC_CTRL          (DISPC_BASE + 0x00)
#define OSD_CTRL            (DISPC_BASE + 0x40)
#define OSD_BASE_ADDR       (DISPC_BASE + 0x44)
#define OSD_SIZE            (DISPC_BASE + 0x48)
#define OSD_PITCH           (DISPC_BASE + 0x4c)
#define OSD_ALPHA           (DISPC_BASE + 0x54)
#define INT_RAW             (DISPC_BASE + 0x7c)
#define DPI_CTRL            (DISPC_BASE + 0x80)
#define SHADOW_OSD_CTRL     (DISPC_BASE + 0xe0)
#define SHADOW_OSD_BASE     (DISPC_BASE + 0xe4)
#define OSD_ENABLE          BIT0
#define OSD_BLOCK_ALPHA     BIT2
#define OSD_FORMAT_MASK     (BIT4 | BIT5 | BIT6 | BIT7)
#define OSD_ENDIAN_MASK     (BIT8 | BIT9)
#define OSD_RB_SWAP         BIT15
#define OSD_RGB565          (5U << 4)
#define OSD_ABGR8888        (3U << 4)
#define OSD_REVERSE_BYTES   BIT8
#define OSD_MODE_MASK       (OSD_FORMAT_MASK | OSD_ENDIAN_MASK | OSD_RB_SWAP)
#define DISPC_REFRESH       BIT4
#define DISPC_IF_MASK       (BIT1 | BIT2)
#define DPI_UPDATE          BIT5

STATIC
BOOLEAN
ApplyMode (
  IN UINT32  Control,
  IN UINT32  Base
  )
{
  MmioWrite32 (OSD_BASE_ADDR, Base);
  MmioWrite32 (OSD_CTRL, Control);
  // Re-arm the request if the bootloader left the update bit set.
  MmioWrite32 (DPI_CTRL, MmioRead32 (DPI_CTRL) & ~DPI_UPDATE);
  MmioOr32 (DPI_CTRL, DPI_UPDATE);

  // Require the active (shadow) registers to change, not just the
  // programmed values. Leave interrupts and panel timing alone.
  for (UINTN Retry = 0; Retry < 5000; Retry++) {
    if ((MmioRead32 (SHADOW_OSD_BASE) == Base) &&
        ((MmioRead32 (SHADOW_OSD_CTRL) & OSD_MODE_MASK) == (Control & OSD_MODE_MASK))) {
      return TRUE;
    }
    MicroSecondDelay (100);
  }
  return FALSE;
}

BOOLEAN
DispcSelectBuffers (
  IN UINT32 ReservedBase,
  IN UINT32 Width,
  IN UINT32 Height,
  OUT UINT32 *StockBase,
  OUT UINT32 *BgrxBase,
  IN OUT GOYAVE_FRAMEBUFFER_HANDOFF *Display
  )
{
  UINT32 Programmed = MmioRead32 (OSD_BASE_ADDR);
  UINT32 Shadow = MmioRead32 (SHADOW_OSD_BASE);
  UINT32 Ctrl = MmioRead32 (OSD_CTRL);
  UINT32 ReserveEnd = ReservedBase + GOYAVE_DISPLAY_RESERVE_SIZE;
  UINT32 StockBytes = Width * Height * 2;
  UINT32 BgrxBytes = Width * Height * 4;
  UINT32 Candidate = ReservedBase + GOYAVE_BGRX_OFFSET;

  Display->ProgrammedBase = Programmed;
  Display->ShadowBase = Shadow;
  // Some bootloaders leave the shadow address zero until the first DPI
  // update. The mode switch still has to verify the new active address.
  if ((Programmed < ReservedBase) || (Programmed > ReserveEnd - StockBytes) ||
      ((Programmed & 3) != 0) || ((Shadow != 0) && (Shadow != Programmed))) {
    Display->BgrxResult = GoyaveBgrxAddress;
    return FALSE;
  }
  if ((Ctrl & (OSD_FORMAT_MASK | OSD_ENABLE)) != (OSD_RGB565 | OSD_ENABLE)) {
    Display->BgrxResult = GoyaveBgrxLayer;
    return FALSE;
  }
  if ((MmioRead32 (OSD_SIZE) != ((Height << 16) | Width)) ||
      (MmioRead32 (OSD_PITCH) != Width)) {
    Display->BgrxResult = GoyaveBgrxGeometry;
    return FALSE;
  }
  if (Candidate < Programmed + StockBytes && Programmed < Candidate + BgrxBytes) {
    Candidate = (Programmed + StockBytes + 63U) & ~63U;
    if (Candidate > ReserveEnd - BgrxBytes) {
      Candidate = ReservedBase;
      if (Candidate + BgrxBytes > Programmed) {
        Display->BgrxResult = GoyaveBgrxAddress;
        return FALSE;
      }
    }
  }
  *StockBase = Programmed;
  *BgrxBase = Candidate;
  return TRUE;
}

EFI_STATUS
DispcEnableBgrx (
  IN UINT32  StockBase,
  IN UINT32  BgrxBase,
  IN UINT32  Width,
  IN UINT32  Height,
  OUT GOYAVE_DISPC_STATE *Stock
  )
{
  UINT32 Ctrl;
  UINT32 Dpi;
  UINT32 Shadow;

  Ctrl = MmioRead32 (DISPC_CTRL);
  Dpi = MmioRead32 (DPI_CTRL);
  if ((Ctrl == MAX_UINT32) || (Dpi == MAX_UINT32) ||
      ((Ctrl & (DISPC_REFRESH | DISPC_IF_MASK)) != DISPC_REFRESH) ||
      ((Dpi & BIT4) != 0)) { // The running pipeline must latch changes at vsync.
    Stock->Result = GoyaveBgrxPipeline;
    return EFI_UNSUPPORTED;
  }
  Shadow = MmioRead32 (SHADOW_OSD_BASE);
  if ((MmioRead32 (OSD_BASE_ADDR) != StockBase) || ((Shadow != 0) && (Shadow != StockBase))) {
    Stock->Result = GoyaveBgrxAddress;
    return EFI_UNSUPPORTED;
  }
  if ((MmioRead32 (OSD_SIZE) != ((Height << 16) | Width)) || (MmioRead32 (OSD_PITCH) != Width)) {
    Stock->Result = GoyaveBgrxGeometry;
    return EFI_UNSUPPORTED;
  }

  Stock->LayerControl = MmioRead32 (OSD_CTRL);
  if ((Stock->LayerControl & (OSD_FORMAT_MASK | OSD_ENABLE)) != (OSD_RGB565 | OSD_ENABLE)) {
    Stock->Result = GoyaveBgrxLayer;
    return EFI_UNSUPPORTED;
  }
  Stock->DisplayControl = Ctrl;
  Stock->InitialShadow = Shadow;
  Stock->LayerAlpha = MmioRead32 (OSD_ALPHA);
  // Match the vendor 32-bit scanout expansion setting.
  MmioWrite32 (DISPC_CTRL, Ctrl & ~(BIT16 | BIT17));
  // Vendor ABGR scanout uses A,B,G,R byte order with R/B swap set.
  // Reverse the four bytes and cancel that swap for B,G,R,reserved.
  // Windows owns the reserved byte. Set opaque block alpha explicitly
  // instead of interpreting that byte as per-pixel opacity.
  MmioWrite32 (OSD_ALPHA, 0xff);
  BOOLEAN Latched = ApplyMode ((Stock->LayerControl & ~OSD_MODE_MASK) | OSD_ABGR8888 |
                                OSD_REVERSE_BYTES | OSD_BLOCK_ALPHA, BgrxBase);
  Stock->AttemptShadow = MmioRead32 (SHADOW_OSD_BASE);
  Stock->AttemptControl = MmioRead32 (SHADOW_OSD_CTRL);
  Stock->AttemptInterrupt = MmioRead32 (INT_RAW);
  if (Latched) {
    Stock->Result = GoyaveBgrxActive;
    return EFI_SUCCESS;
  }
  if (DispcRestoreRgb565 (StockBase, Stock)) {
    Stock->Result = GoyaveBgrxTimeout;
    return EFI_TIMEOUT;
  }
  Stock->Result = GoyaveBgrxRestoreFailed;
  return EFI_DEVICE_ERROR;
}

BOOLEAN
DispcRestoreRgb565 (
  IN UINT32  StockBase,
  IN CONST GOYAVE_DISPC_STATE *Stock
  )
{
  MmioWrite32 (DISPC_CTRL, Stock->DisplayControl);
  MmioWrite32 (OSD_ALPHA, Stock->LayerAlpha);
  if (ApplyMode (Stock->LayerControl, StockBase)) {
    return TRUE;
  }
  // An unimplemented shadow register must not disable the stock 565 GOP
  // after a failed experiment. Require all programmed values restored.
  return Stock->InitialShadow == 0 && MmioRead32 (SHADOW_OSD_BASE) == 0 &&
         MmioRead32 (OSD_BASE_ADDR) == StockBase && MmioRead32 (OSD_CTRL) == Stock->LayerControl;
}
