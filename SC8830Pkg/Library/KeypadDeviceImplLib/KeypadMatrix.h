/** @file
  Decode SC8830 KPD_KEY_STATUS according to Samsung's sc_keypad.c:
  each slot has column in bits 2:0, row in bits 6:4 and down in bit 7.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#ifndef GOYAVE_KEYPAD_MATRIX_H
#define GOYAVE_KEYPAD_MATRIX_H

STATIC inline UINT32
KeypadSlotPosition (
  UINT32 Value
  )
{
  UINT32 Row = (Value >> 4) & 7;
  UINT32 Col = Value & 7;

  return (Row < 2 && Col < 3) ? 1U << (Row * 4 + Col) : 0;
}

STATIC inline UINT32
DecodeKeypadMatrix (
  UINT32 Status
  )
{
  UINT32 Pressed = 0;
  UINTN Slot;

  if (Status == 0xFFFFFFFFU) {
    return 0;
  }

  for (Slot = 0; Slot < 4; ++Slot) {
    UINT32 Value = (Status >> (8 * Slot)) & 0xFF;
    if ((Value & 0x80) != 0) {
      Pressed |= KeypadSlotPosition (Value);
    }
  }

  return Pressed;
}

// The press and release bits occupy separate nibbles, indexed by slot.
STATIC inline UINT32
DecodeKeypadTaps (
  UINT32 Status,
  UINT32 Edges
  )
{
  UINT32 Taps = 0;
  UINT32 Paired = Edges & (Edges >> 4);
  UINTN Slot;

  for (Slot = 0; Slot < 4; ++Slot) {
    if ((Paired & (1U << Slot)) != 0) {
      Taps |= KeypadSlotPosition ((Status >> (8 * Slot)) & 0xFF);
    }
  }

  return Taps;
}
#endif
