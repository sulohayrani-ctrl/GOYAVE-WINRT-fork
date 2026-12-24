/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef GOYAVE_DISPC_H
#define GOYAVE_DISPC_H
#include <Guid/GoyaveFramebufferHandoff.h>

typedef struct {
  UINT32 DisplayControl;
  UINT32 LayerControl;
  UINT32 LayerAlpha;
  GOYAVE_BGRX_RESULT Result;
} GOYAVE_DISPC_STATE;

EFI_STATUS
DispcEnableBgrx (
  IN UINT32  StockBase,
  IN UINT32  BgrxBase,
  IN UINT32  Width,
  IN UINT32  Height,
  OUT GOYAVE_DISPC_STATE *Stock
  );

BOOLEAN
DispcRestoreRgb565 (
  IN UINT32  StockBase,
  IN CONST GOYAVE_DISPC_STATE *Stock
  );

#endif
