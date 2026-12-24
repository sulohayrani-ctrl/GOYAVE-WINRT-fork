/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef GOYAVE_DIAG_MENU_H
#define GOYAVE_DIAG_MENU_H
#include <Protocol/GraphicsOutput.h>

UINTN
ChooseDiagnostic (
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop OPTIONAL,
  IN CONST CHAR16 *Title,
  IN CONST CHAR16 *Hint,
  IN CONST CHAR16 *CONST *Items,
  IN UINTN Count,
  IN BOOLEAN Grid
  );

VOID
WaitDiagnosticInput (VOID);

VOID
TestTouchTracking (IN EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop OPTIONAL);

VOID
TraceWindows (IN EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop OPTIONAL);

#endif
