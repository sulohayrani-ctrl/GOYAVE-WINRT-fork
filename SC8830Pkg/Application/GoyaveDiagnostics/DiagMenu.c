/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/AbsolutePointer.h>
#include <Protocol/DevicePath.h>
#include <Protocol/KeypadDevice.h>
#include <Resources/font5x12.h>
#include "DiagMenu.h"

#define MENU_X       24
#define MENU_TOP     100
#define MENU_GAP     8
#define MENU_ROW     57
#define MENU_ROWS    6

typedef struct {
  EFI_SIMPLE_TEXT_INPUT_PROTOCOL *Keys;
  EFI_ABSOLUTE_POINTER_PROTOCOL *Touch;
} MENU_INPUT;

STATIC MENU_INPUT
FindInput (VOID)
{
  MENU_INPUT Input = { gST->ConIn, NULL };
  EFI_HANDLE *Handles;
  UINTN Count;
  VOID *Interface;

  // Read the keypad directly when using touch, so a tap doesn't also
  // arrive through the touchscreen driver's synthetic Enter key.
  if (!EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gSc8830KeypadDeviceProtocolGuid,
                                           NULL, &Count, &Handles))) {
    for (UINTN Index = 0; Index < Count; Index++) {
      if (!EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiSimpleTextInProtocolGuid, &Interface))) {
        Input.Keys = Interface;
        break;
      }
    }
    FreePool (Handles);
  }

  if (!EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiAbsolutePointerProtocolGuid,
                                           NULL, &Count, &Handles))) {
    for (UINTN Index = 0; Index < Count; Index++) {
      if (EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiDevicePathProtocolGuid, &Interface)) ||
          EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiAbsolutePointerProtocolGuid, &Interface))) {
        continue;
      }
      EFI_ABSOLUTE_POINTER_PROTOCOL *Touch = Interface;
      if ((Touch->WaitForInput != NULL) && (Touch->Mode != NULL) &&
          (Touch->Mode->AbsoluteMaxX > Touch->Mode->AbsoluteMinX) &&
          (Touch->Mode->AbsoluteMaxY > Touch->Mode->AbsoluteMinY) &&
          (Touch->Mode->AbsoluteMaxX - Touch->Mode->AbsoluteMinX <= MAX_UINT32) &&
          (Touch->Mode->AbsoluteMaxY - Touch->Mode->AbsoluteMinY <= MAX_UINT32)) {
        Input.Touch = Touch;
        break;
      }
    }
    FreePool (Handles);
  }
  return Input;
}

STATIC VOID
Text (
  IN OUT EFI_GRAPHICS_OUTPUT_BLT_PIXEL *Canvas,
  IN UINTN Width,
  IN UINTN Height,
  IN UINTN X,
  IN UINTN Y,
  IN CONST CHAR16 *Label,
  IN UINTN Scale
  )
{
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Ink = { .Red = 235, .Green = 244, .Blue = 255 };
  for (; (*Label != 0) && (X + (FONT_WIDTH + 1) * Scale <= Width); Label++, X += (FONT_WIDTH + 1) * Scale) {
    UINTN Glyph = ((*Label >= 32) && (*Label <= 126)) ? *Label - 32 : '?' - 32;
    for (UINTN Row = 0; (Row < FONT_HEIGHT * Scale) && (Y + Row < Height); Row++) {
      UINTN FontRow = Row / Scale;
      UINT32 Bits = font5x12[Glyph * 2 + FontRow / 6] >> (FontRow % 6 * FONT_WIDTH);
      for (UINTN Col = 0; Col < FONT_WIDTH * Scale; Col++) {
        if ((Bits & (1U << (Col / Scale))) != 0) {
          Canvas[(Y + Row) * Width + X + Col] = Ink;
        }
      }
    }
  }
}

STATIC EFI_STATUS
DrawMenu (
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop,
  IN OUT EFI_GRAPHICS_OUTPUT_BLT_PIXEL *Canvas,
  IN CONST CHAR16 *Title,
  IN CONST CHAR16 *Hint,
  IN CONST CHAR16 *CONST *Items,
  IN UINTN Count,
  IN UINTN First,
  IN UINTN Selected
  )
{
  UINTN Width = Gop->Mode->Info->HorizontalResolution;
  UINTN Height = Gop->Mode->Info->VerticalResolution;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Background = { .Red = 14, .Green = 24, .Blue = 39 };
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Card = { .Red = 32, .Green = 52, .Blue = 80 };
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Active = { .Red = 28, .Green = 101, .Blue = 155 };

  for (UINTN Index = 0; Index < Width * Height; Index++) {
    Canvas[Index] = Background;
  }
  Text (Canvas, Width, Height, MENU_X, 18, Title, 3);
  Text (Canvas, Width, Height, MENU_X, 64, Hint, 1);
  for (UINTN Row = 0; (Row < MENU_ROWS) && (First + Row < Count); Row++) {
    UINTN Top = MENU_TOP + Row * MENU_ROW;
    for (UINTN Y = Top; Y < Top + MENU_ROW - MENU_GAP; Y++) {
      for (UINTN X = MENU_X; X < Width - MENU_X; X++) {
        Canvas[Y * Width + X] = First + Row == Selected ? Active : Card;
      }
    }
    Text (Canvas, Width, Height, MENU_X + 12, Top + 12, Items[First + Row], 2);
  }
  Text (Canvas, Width, Height, MENU_X, MENU_TOP + MENU_ROWS * MENU_ROW + 12,
        L"Tap an item  |  Volume moves  |  Home selects  |  Esc goes back", 1);
  return Gop->Blt (Gop, Canvas, EfiBltBufferToVideo, 0, 0, 0, 0, Width, Height, 0);
}

STATIC UINTN
TouchRow (
  IN EFI_ABSOLUTE_POINTER_MODE *Mode,
  IN EFI_ABSOLUTE_POINTER_STATE *State,
  IN UINTN Width,
  IN UINTN Height,
  IN UINTN First,
  IN UINTN Count
  )
{
  UINT64 X;
  UINT64 Y;
  if ((State->CurrentX < Mode->AbsoluteMinX) || (State->CurrentX > Mode->AbsoluteMaxX) ||
      (State->CurrentY < Mode->AbsoluteMinY) || (State->CurrentY > Mode->AbsoluteMaxY)) {
    return MAX_UINTN;
  }
  X = DivU64x32 (MultU64x32 (State->CurrentX - Mode->AbsoluteMinX, (UINT32)(Width - 1)),
                 (UINT32)(Mode->AbsoluteMaxX - Mode->AbsoluteMinX));
  Y = DivU64x32 (MultU64x32 (State->CurrentY - Mode->AbsoluteMinY, (UINT32)(Height - 1)),
                 (UINT32)(Mode->AbsoluteMaxY - Mode->AbsoluteMinY));
  if ((X < MENU_X) || (X >= Width - MENU_X) || (Y < MENU_TOP) ||
      (Y >= MENU_TOP + MENU_ROW * MENU_ROWS) || ((Y - MENU_TOP) % MENU_ROW >= MENU_ROW - MENU_GAP)) {
    return MAX_UINTN;
  }
  UINTN Item = First + (UINTN)(Y - MENU_TOP) / MENU_ROW;
  return Item < Count ? Item : MAX_UINTN;
}

UINTN
ChooseDiagnostic (
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop OPTIONAL,
  IN CONST CHAR16 *Title,
  IN CONST CHAR16 *Hint,
  IN CONST CHAR16 *CONST *Items,
  IN UINTN Count
  )
{
  MENU_INPUT Input = FindInput ();
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL *Canvas = NULL;
  UINTN Width = 0;
  UINTN Height = 0;
  UINTN Selected = 0;
  UINTN First = 0;
  UINTN Touched = MAX_UINTN;
  UINTN Result = MAX_UINTN;
  EFI_EVENT Events[2] = { Input.Keys->WaitForKey, NULL };
  BOOLEAN TouchDown = FALSE;
  BOOLEAN UsedTouch = FALSE;
  BOOLEAN Changed = TRUE;
  if ((Gop != NULL) && (Gop->Mode != NULL) && (Gop->Mode->Info != NULL)) {
    Width = Gop->Mode->Info->HorizontalResolution;
    Height = Gop->Mode->Info->VerticalResolution;
    if ((Width >= 480) && (Width <= 2048) && (Height >= 480) && (Height <= 2048)) {
      Canvas = AllocatePool (Width * Height * sizeof (*Canvas));
    }
  }
  if (Input.Touch != NULL && Canvas != NULL) {
    Events[1] = Input.Touch->WaitForInput;
  }
  while (Count != 0) {
    UINTN Event;
    if (Changed) {
      if (Canvas != NULL && EFI_ERROR (DrawMenu (Gop, Canvas, Title, Hint, Items, Count, First, Selected))) {
        FreePool (Canvas);
        Canvas = NULL;
        Events[1] = NULL;
      }
      if (Canvas == NULL) {
        gST->ConOut->ClearScreen (gST->ConOut);
        Print (L"%s\n%s\n", Title, Hint);
        for (UINTN Index = First; Index < Count && Index < First + MENU_ROWS; Index++) {
          Print (L"%s %s\n", Index == Selected ? L">" : L" ", Items[Index]);
        }
      }
      Changed = FALSE;
    }
    if (EFI_ERROR (gBS->WaitForEvent (Events[1] != NULL ? 2 : 1, Events, &Event))) {
      break;
    }
    if (Event == 1) {
      EFI_ABSOLUTE_POINTER_STATE State;
      if (EFI_ERROR (Input.Touch->GetState (Input.Touch, &State))) {
        continue;
      }
      UINTN Item = TouchRow (Input.Touch->Mode, &State, Width, Height, First, Count);
      if (State.ActiveButtons & EFI_ABSP_TouchActive) {
        if (!TouchDown) {
          Touched = Item;
        }
        TouchDown = TRUE;
      } else if (TouchDown) {
        TouchDown = FALSE;
        if (Item != MAX_UINTN && Item == Touched) {
          UsedTouch = TRUE;
          Result = Item;
          break;
        }
      }
    } else {
      EFI_INPUT_KEY Key;
      if (EFI_ERROR (Input.Keys->ReadKeyStroke (Input.Keys, &Key))) {
        continue;
      }
      if (Key.UnicodeChar == CHAR_CARRIAGE_RETURN) {
        Result = Selected;
        break;
      }
      if (Key.ScanCode == SCAN_ESC) {
        break;
      }
      if ((Key.ScanCode == SCAN_UP) || (Key.ScanCode == SCAN_DOWN)) {
        Selected = Key.ScanCode == SCAN_DOWN ? (Selected + 1) % Count : (Selected + Count - 1) % Count;
        if (Selected < First) {
          First = Selected;
        } else if (Selected - First >= MENU_ROWS) {
          First = Selected - MENU_ROWS + 1;
        }
        Changed = TRUE;
      }
    }
  }

  if (Canvas != NULL) {
    FreePool (Canvas);
  }
  // Discard a synthetic key from the tap before entering another screen.
  if (UsedTouch) {
    EFI_INPUT_KEY Key;
    for (UINTN Index = 0; Index < 16 && !EFI_ERROR (gST->ConIn->ReadKeyStroke (gST->ConIn, &Key)); Index++) {
    }
  }
  return Result;
}

VOID
WaitDiagnosticInput (VOID)
{
  EFI_INPUT_KEY Key;
  UINTN Index;
  while (!EFI_ERROR (gBS->WaitForEvent (1, &gST->ConIn->WaitForKey, &Index))) {
    if (!EFI_ERROR (gST->ConIn->ReadKeyStroke (gST->ConIn, &Key))) {
      return;
    }
  }
}
