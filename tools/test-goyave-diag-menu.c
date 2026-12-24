/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <assert.h>
#include "../SC8830Pkg/Application/GoyaveDiagnostics/DiagMenu.c"

UINT64 EFIAPI MultU64x32 (UINT64 A, UINT32 B) { return A * B; }
UINT64 EFIAPI DivU64x32 (UINT64 A, UINT32 B) { return A / B; }

int main (void) {
  EFI_ABSOLUTE_POINTER_MODE Mode = {
    .AbsoluteMinX = 10, .AbsoluteMinY = 20,
    .AbsoluteMaxX = 1033, .AbsoluteMaxY = 619
  };
  EFI_ABSOLUTE_POINTER_STATE Touch = { .CurrentX = 100, .CurrentY = 123 };
  assert (TouchRow (&Mode, &Touch, 1024, 600, 0, 4) == 0);
  assert (TouchRow (&Mode, &Touch, 1024, 600, 3, 5) == 3);
  Touch.CurrentY = 177;
  assert (TouchRow (&Mode, &Touch, 1024, 600, 0, 4) == 1);
  Touch.CurrentY = 175; // Gap after the first card.
  assert (TouchRow (&Mode, &Touch, 1024, 600, 0, 4) == MAX_UINTN);
  Touch.CurrentX = 1034; // Bad controller coordinate.
  assert (TouchRow (&Mode, &Touch, 1024, 600, 0, 4) == MAX_UINTN);
  Touch.CurrentX = 100;
  Touch.CurrentY = 350; // Empty row below the final card.
  assert (TouchRow (&Mode, &Touch, 1024, 600, 0, 4) == MAX_UINTN);
  return 0;
}
