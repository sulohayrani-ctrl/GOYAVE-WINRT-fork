#include <PiDxe.h>

#include <Library/ArmLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/SerialPortLib.h>

#include <Resources/font5x12.h>
#include <Resources/FbColor.h>

#include "FrameBufferSerialPortLib.h"

#if defined(GOYAVE_DXE_CORE_TRACE) || defined(GOYAVE_CPU_DXE_TRACE)
#include <Library/HobLib.h>
#include <Guid/GoyaveFramebufferHandoff.h>
#endif
#ifdef GOYAVE_DXE_CORE_TRACE
extern VOID *gHobList;
STATIC BOOLEAN mTraceStarted;
STATIC BOOLEAN mGraphicsOwnsDisplay;
#endif

// PrePi and DXE Core share the framebuffer until GOP installs. Reuse one text row at a time,
// avoiding an entire screen copy for every newline after the first page.
#define STRIDE FixedPcdGet32 (PcdMipiFrameBufferWidth)
#define HEIGHT FixedPcdGet32 (PcdMipiFrameBufferHeight)
#define ROW_BYTES (STRIDE * FONT_HEIGHT * sizeof (UINT16))
#define CELL_WIDTH (FONT_WIDTH + 1)
#define TEXT_ROWS (HEIGHT / FONT_HEIGHT)
#define CRASH_ROW ((TEXT_ROWS > 20) ? TEXT_ROWS - 20 : 0)

STATIC UINT16 *CONST mPixels = (UINT16 *)(UINTN)FixedPcdGet32 (PcdMipiFrameBufferAddress);
STATIC UINTN mColumn;
STATIC UINTN mRow;
STATIC BOOLEAN mNewLine = TRUE;
#if defined(GOYAVE_DXE_CORE_TRACE) || defined(GOYAVE_CPU_DXE_TRACE)
STATIC BOOLEAN mCrashArea;
#endif

RETURN_STATUS
EFIAPI
SerialPortInitialize (VOID)
{
  return RETURN_SUCCESS;
}

void ResetFb (void)
{
  ZeroMem (mPixels, STRIDE * HEIGHT * sizeof (UINT16));
  WriteBackDataCacheRange (mPixels, STRIDE * HEIGHT * sizeof (UINT16));
  mColumn = mRow = 0;
  mNewLine = TRUE;
}

STATIC
UINTN
WriteText (IN UINT8 *Buffer, IN UINTN Count, IN UINT16 Color)
{
  BOOLEAN Interrupts = ArmGetInterruptState ();
  UINTN FirstRow = 0;
  UINT8 *Dirty = NULL;
  UINT8 *Base = (UINT8 *)mPixels;
  UINTN PixelBytes = 2;
  UINTN RowBytes = ROW_BYTES;
  UINT32 PixelColor = Color;
#if defined(GOYAVE_DXE_CORE_TRACE) || defined(GOYAVE_CPU_DXE_TRACE)
  EFI_HOB_GUID_TYPE *Hob;
  CONST GOYAVE_FRAMEBUFFER_HANDOFF *Display;
#endif

  ArmDisableInterrupts ();
#ifdef GOYAVE_DXE_CORE_TRACE
  // Read the current HOB list, which DXE can relocate.
  Hob = (gHobList != NULL) ? GetNextGuidHob (&gGoyaveFramebufferHandoffGuid, gHobList) : NULL;
#elif defined(GOYAVE_CPU_DXE_TRACE)
  Hob = GetFirstGuidHob (&gGoyaveFramebufferHandoffGuid);
#endif
#if defined(GOYAVE_DXE_CORE_TRACE) || defined(GOYAVE_CPU_DXE_TRACE)
  Display = ((Hob != NULL) && (GET_GUID_HOB_DATA_SIZE (Hob) >= sizeof (*Display))) ?
            GET_GUID_HOB_DATA (Hob) : NULL;
  if ((Display != NULL) && Display->GraphicsOwnsDisplay && (Display->ActiveBase != 0)) {
    Base = (UINT8 *)(UINTN)Display->ActiveBase;
  }
  if ((Display != NULL) && Display->Bgrx) {
    PixelBytes = 4;
    RowBytes *= 2;
    PixelColor = (Color == FB_RGB565_YELLOW) ? 0x00ffff00 : 0x00ffffff;
  }
#endif
#ifdef GOYAVE_DXE_CORE_TRACE
  mGraphicsOwnsDisplay = (Display != NULL) && Display->GraphicsOwnsDisplay;
  if (mGraphicsOwnsDisplay && (Color != FB_RGB565_YELLOW)) {
    if (Interrupts) {
      ArmEnableInterrupts ();
    }
    return Count;
  }
  if (!mTraceStarted && !mGraphicsOwnsDisplay && (Count != 0)) {
    ResetFb ();
    mTraceStarted = TRUE;
  }
  if (mGraphicsOwnsDisplay) {
    FirstRow = CRASH_ROW;
  }
#elif defined(GOYAVE_CPU_DXE_TRACE)
  FirstRow = CRASH_ROW;
#endif
#if defined(GOYAVE_DXE_CORE_TRACE) || defined(GOYAVE_CPU_DXE_TRACE)
  if ((FirstRow != 0) && !mCrashArea) {
    // Diagnostic output survives a broken ConOut. Leave the top of the UI alone.
    mCrashArea = TRUE;
    mRow = FirstRow;
    mColumn = 0;
    mNewLine = TRUE;
  }
#endif
  for (UINTN Index = 0; Index < Count; Index++) {
    UINT8 Ch = Buffer[Index];
    if (Ch == '\r') {
      mColumn = 0;
      continue;
    }
    if (Ch == '\n') {
      mRow = (mRow + 1 < TEXT_ROWS) ? mRow + 1 : FirstRow;
      mColumn = 0;
      mNewLine = TRUE;
      continue;
    }
    if ((Ch < 32) || (Ch > 126)) {
      continue;
    }
    if (mColumn == STRIDE / CELL_WIDTH) {
      mRow = (mRow + 1 < TEXT_ROWS) ? mRow + 1 : FirstRow;
      mColumn = 0;
      mNewLine = TRUE;
    }

    UINT8 *Line = Base + mRow * RowBytes;
    if ((Dirty != NULL) && (Dirty != Line)) {
      WriteBackDataCacheRange (Dirty, RowBytes);
    }
    Dirty = Line;
    if (mNewLine) {
      ZeroMem (Line, RowBytes);
      mNewLine = FALSE;
    }
    // Each font word contains six rows, five bits per row.
    for (UINTN Y = 0; Y < FONT_HEIGHT; Y++) {
      UINT32 Bits = font5x12[(Ch - 32) * 2 + Y / 6] >> (Y % 6 * FONT_WIDTH);
      UINT8 *Pixel = Line + (Y * STRIDE + mColumn * CELL_WIDTH) * PixelBytes;
      for (UINTN X = 0; X < FONT_WIDTH; X++) {
        UINT32 Value = (Bits & (1U << X)) ? PixelColor : 0;
        if (PixelBytes == 4) {
          ((UINT32 *)Pixel)[X] = Value;
        } else {
          ((UINT16 *)Pixel)[X] = (UINT16)Value;
        }
      }
    }
    mColumn++;
  }
  if (Dirty != NULL) {
    WriteBackDataCacheRange (Dirty, RowBytes);
  }
  if (Interrupts) {
    ArmEnableInterrupts ();
  }
  return Count;
}

UINTN
EFIAPI
SerialPortWrite (IN UINT8 *Buffer, IN UINTN NumberOfBytes)
{
#ifdef GOYAVE_CPU_DXE_TRACE
  return NumberOfBytes;
#else
  return WriteText (Buffer, NumberOfBytes, FB_RGB565_WHITE);
#endif
}

UINTN
EFIAPI
SerialPortWriteCritical (IN UINT8 *Buffer, IN UINTN NumberOfBytes)
{
  return WriteText (Buffer, NumberOfBytes, FB_RGB565_YELLOW);
}

UINTN
EFIAPI
SerialPortRead
(
	OUT UINT8     *Buffer,
	IN  UINTN     NumberOfBytes
)
{
	return 0;
}

BOOLEAN
EFIAPI
SerialPortPoll
(
	VOID
)
{
	return FALSE;
}

RETURN_STATUS
EFIAPI
SerialPortSetControl
(
	IN UINT32 Control
)
{
	return RETURN_UNSUPPORTED;
}

RETURN_STATUS
EFIAPI
SerialPortGetControl
(
	OUT UINT32 *Control
)
{
	return RETURN_UNSUPPORTED;
}

RETURN_STATUS
EFIAPI
SerialPortSetAttributes
(
	IN OUT UINT64             *BaudRate,
	IN OUT UINT32             *ReceiveFifoDepth,
	IN OUT UINT32             *Timeout,
	IN OUT EFI_PARITY_TYPE    *Parity,
	IN OUT UINT8              *DataBits,
	IN OUT EFI_STOP_BITS_TYPE *StopBits
)
{
	return RETURN_UNSUPPORTED;
}

UINTN SerialPortFlush(VOID)
{
	return 0;
}

VOID
EnableSynchronousSerialPortIO(VOID)
{
	// Already synchronous
}