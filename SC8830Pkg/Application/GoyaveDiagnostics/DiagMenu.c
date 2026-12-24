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
#define GRID_ROW     106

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

typedef struct {
  UINTN Left;
  UINTN Top;
  UINTN Right;
  UINTN Bottom;
} CARD;

STATIC CARD
CardBounds (IN UINTN Width, IN UINTN Item, IN BOOLEAN Grid)
{
  CARD Box = { MENU_X, MENU_TOP + Item * MENU_ROW, Width - MENU_X, 0 };
  if (Grid) {
    Box.Top = MENU_TOP + (Item / 2) * GRID_ROW;
    if ((Item & 1) == 0) {
      Box.Right = Width / 2 - MENU_GAP;
    } else {
      Box.Left = Width / 2 + MENU_GAP;
    }
  }
  Box.Bottom = Box.Top + (Grid ? GRID_ROW : MENU_ROW) - MENU_GAP;
  return Box;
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
  IN UINTN Selected,
  IN BOOLEAN Grid
  )
{
  UINTN Width = Gop->Mode->Info->HorizontalResolution;
  UINTN Height = Gop->Mode->Info->VerticalResolution;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Background = { .Red = 19, .Green = 19, .Blue = 19 };
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Header = { .Red = 18, .Green = 44, .Blue = 64 };
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Tile = { .Red = 54, .Green = 54, .Blue = 54 };
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Active = { .Red = 1, .Green = 109, .Blue = 159 };

  for (UINTN Index = 0; Index < Width * Height; Index++) {
    Canvas[Index] = Index < Width * 88 ? Header : Background;
  }
  Text (Canvas, Width, Height, MENU_X, 18, Title, 3);
  Text (Canvas, Width, Height, MENU_X, 64, Hint, 1);
  for (UINTN Row = 0; (Row < MENU_ROWS) && (First + Row < Count); Row++) {
    CARD Box = CardBounds (Width, Row, Grid);
    for (UINTN Y = Box.Top; Y < Box.Bottom; Y++) {
      for (UINTN X = Box.Left; X < Box.Right; X++) {
        Canvas[Y * Width + X] = (First + Row == Selected || Y < Box.Top + 3) ? Active : Tile;
      }
    }
    Text (Canvas, Width, Height, Box.Left + 14, Box.Top + (Grid ? 34 : 12), Items[First + Row],
          Grid && Width < 800 ? 1 : 2);
  }
  Text (Canvas, Width, Height, MENU_X, MENU_TOP + (Grid ? 3 * GRID_ROW : MENU_ROWS * MENU_ROW) + 12,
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
  IN UINTN Count,
  IN BOOLEAN Grid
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
  for (UINTN Row = 0; Row < MENU_ROWS && First + Row < Count; Row++) {
    CARD Box = CardBounds (Width, Row, Grid);
    if (X >= Box.Left && X < Box.Right && Y >= Box.Top && Y < Box.Bottom) {
      return First + Row;
    }
  }
  return MAX_UINTN;
}

UINTN
ChooseDiagnostic (
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop OPTIONAL,
  IN CONST CHAR16 *Title,
  IN CONST CHAR16 *Hint,
  IN CONST CHAR16 *CONST *Items,
  IN UINTN Count,
  IN BOOLEAN Grid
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
      if (Canvas != NULL && EFI_ERROR (DrawMenu (Gop, Canvas, Title, Hint, Items, Count, First, Selected, Grid))) {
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
      UINTN Item = TouchRow (Input.Touch->Mode, &State, Width, Height, First, Count, Grid);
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


VOID
TestTouchTracking (IN EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop OPTIONAL)
{
  MENU_INPUT Input = FindInput ();
  EFI_ABSOLUTE_POINTER_STATE State;
  EFI_EVENT Events[2];
  UINTN Event;
  EFI_INPUT_KEY Key;
  UINTN Count = 0;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Dot = { .Green = 210, .Blue = 245 };

  if ((Input.Touch == NULL) || (Gop == NULL) || (Gop->Mode == NULL) || (Gop->Mode->Info == NULL)) {
    Print (L"No touch input or graphics protocol. Press Home to return.\n");
    WaitDiagnosticInput ();
    return;
  }

  Events[0] = Input.Keys->WaitForKey;
  Events[1] = Input.Touch->WaitForInput;
  Print (L"Touch the screen to draw. Home or Esc returns.\n");
  while (!EFI_ERROR (gBS->WaitForEvent (2, Events, &Event))) {
    if (Event == 0) {
      if (!EFI_ERROR (Input.Keys->ReadKeyStroke (Input.Keys, &Key)) &&
          ((Key.UnicodeChar == CHAR_CARRIAGE_RETURN) || (Key.ScanCode == SCAN_ESC))) {
        return;
      }
      continue;
    }
    if (EFI_ERROR (Input.Touch->GetState (Input.Touch, &State))) {
      continue;
    }
    EFI_ABSOLUTE_POINTER_MODE *Mode = Input.Touch->Mode;
    if ((State.CurrentX < Mode->AbsoluteMinX) || (State.CurrentX > Mode->AbsoluteMaxX) ||
        (State.CurrentY < Mode->AbsoluteMinY) || (State.CurrentY > Mode->AbsoluteMaxY)) {
      continue;
    }
    UINT32 Width = Gop->Mode->Info->HorizontalResolution;
    UINT32 Height = Gop->Mode->Info->VerticalResolution;
    if ((Width >= 8) && (Height >= 8) && (State.ActiveButtons & EFI_ABSP_TouchActive)) {
      UINTN X = (UINTN)DivU64x32 (MultU64x32 (State.CurrentX - Mode->AbsoluteMinX, Width - 8),
                                 (UINT32)(Mode->AbsoluteMaxX - Mode->AbsoluteMinX));
      UINTN Y = (UINTN)DivU64x32 (MultU64x32 (State.CurrentY - Mode->AbsoluteMinY, Height - 8),
                                 (UINT32)(Mode->AbsoluteMaxY - Mode->AbsoluteMinY));
      Gop->Blt (Gop, &Dot, EfiBltVideoFill, 0, 0, X, Y, 8, 8, 0);
    }
    gST->ConOut->SetCursorPosition (gST->ConOut, 0, 1);
    Print (L"Reports %u: X %Lu    Y %Lu    %s     ", ++Count,
           State.CurrentX, State.CurrentY, State.ActiveButtons ? L"press" : L"release");
  }
}
