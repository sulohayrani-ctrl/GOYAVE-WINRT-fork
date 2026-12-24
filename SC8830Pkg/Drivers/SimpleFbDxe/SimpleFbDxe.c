/* SimpleFbDxe: Simple FrameBuffer */
#include <PiDxe.h>
#include <Uefi.h>
#include <Library/UefiLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/DebugLib.h>
#include <Library/PcdLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/DxeServicesTableLib.h>
#include <Protocol/GraphicsOutput.h>
#include <Library/BaseLib.h>
#include "Library/FrameBufferBltLib.h"
#include <Library/CacheMaintenanceLib.h>
#include <Library/HobLib.h>
#include <Guid/GoyaveFramebufferHandoff.h>
#include "Dispc.h"

#define FB_BITS_PER_PIXEL  16
#define FB_BYTES_PER_PIXEL (FB_BITS_PER_PIXEL / 8)

typedef struct {
  VENDOR_DEVICE_PATH DisplayDevicePath;
  EFI_DEVICE_PATH EndDevicePath;
} DISPLAY_DEVICE_PATH;

DISPLAY_DEVICE_PATH mDisplayDevicePath =
{
    {
      {
        HARDWARE_DEVICE_PATH,
        HW_VENDOR_DP,
        {
          (UINT8)(sizeof(VENDOR_DEVICE_PATH)),
          (UINT8)((sizeof(VENDOR_DEVICE_PATH)) >> 8),
        }
      },
      EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID
    },
    {
      END_DEVICE_PATH_TYPE,
      END_ENTIRE_DEVICE_PATH_SUBTYPE,
      {
        sizeof(EFI_DEVICE_PATH_PROTOCOL),
        0
      }
    }
};

/// DeclaresSimpleFbDxe/SimpleFbDxe.c

STATIC FRAME_BUFFER_CONFIGURE                      *mFrameBufferBltLibConfigure;
STATIC EFI_GRAPHICS_OUTPUT_MODE_INFORMATION         mDisplayInfo;
STATIC EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE            mDisplayMode;

STATIC
EFI_STATUS
EFIAPI
DisplayQueryMode
(
    IN  EFI_GRAPHICS_OUTPUT_PROTOCOL          *This,
    IN  UINT32                                ModeNumber,
    OUT UINTN                                 *SizeOfInfo,
    OUT EFI_GRAPHICS_OUTPUT_MODE_INFORMATION  **Info
);

STATIC
EFI_STATUS
EFIAPI
DisplaySetMode
(
    IN  EFI_GRAPHICS_OUTPUT_PROTOCOL *This,
    IN  UINT32                       ModeNumber
);

STATIC
EFI_STATUS
EFIAPI
DisplayBlt
(
    IN  EFI_GRAPHICS_OUTPUT_PROTOCOL            *This,
    IN  EFI_GRAPHICS_OUTPUT_BLT_PIXEL           *BltBuffer,   OPTIONAL
    IN  EFI_GRAPHICS_OUTPUT_BLT_OPERATION       BltOperation,
    IN  UINTN                                   SourceX,
    IN  UINTN                                   SourceY,
    IN  UINTN                                   DestinationX,
    IN  UINTN                                   DestinationY,
    IN  UINTN                                   Width,
    IN  UINTN                                   Height,
    IN  UINTN                                   Delta         OPTIONAL
);

STATIC EFI_GRAPHICS_OUTPUT_PROTOCOL mDisplay = {
  DisplayQueryMode,
  DisplaySetMode,
  DisplayBlt,
  &mDisplayMode
};

STATIC
EFI_STATUS
EFIAPI
DisplayQueryMode
(
    IN  EFI_GRAPHICS_OUTPUT_PROTOCOL          *This,
    IN  UINT32                                ModeNumber,
    OUT UINTN                                 *SizeOfInfo,
    OUT EFI_GRAPHICS_OUTPUT_MODE_INFORMATION  **Info
)
{
    if (SizeOfInfo == NULL || Info == NULL || ModeNumber >= This->Mode->MaxMode) {
        return EFI_INVALID_PARAMETER;
    }
    *Info = AllocateCopyPool (This->Mode->SizeOfInfo, This->Mode->Info);
    if (*Info == NULL) {
        return EFI_OUT_OF_RESOURCES;
    }
    *SizeOfInfo = This->Mode->SizeOfInfo;

    return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
DisplaySetMode
(
    IN  EFI_GRAPHICS_OUTPUT_PROTOCOL *This,
    IN  UINT32                       ModeNumber
)
{
  if (ModeNumber >= This->Mode->MaxMode) {
    return EFI_UNSUPPORTED;
  }

  ZeroMem ((VOID *)(UINTN)This->Mode->FrameBufferBase, This->Mode->FrameBufferSize);
  WriteBackInvalidateDataCacheRange (
    (VOID *)(UINTN)This->Mode->FrameBufferBase, This->Mode->FrameBufferSize
    );
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
DisplayBlt
(
    IN  EFI_GRAPHICS_OUTPUT_PROTOCOL      *This,
    IN  EFI_GRAPHICS_OUTPUT_BLT_PIXEL     *BltBuffer,   OPTIONAL
    IN  EFI_GRAPHICS_OUTPUT_BLT_OPERATION BltOperation,
    IN  UINTN                             SourceX,
    IN  UINTN                             SourceY,
    IN  UINTN                             DestinationX,
    IN  UINTN                             DestinationY,
    IN  UINTN                             Width,
    IN  UINTN                             Height,
    IN  UINTN                             Delta         OPTIONAL
)
{

  RETURN_STATUS                         Status;
  EFI_TPL                               Tpl;
  //
  // We have to raise to TPL_NOTIFY, so we make an atomic write to the frame buffer.
  // We would not want a timer based event (Cursor, ...) to come in while we are
  // doing this operation.
  //
  Tpl = gBS->RaiseTPL (TPL_NOTIFY);
  Status = FrameBufferBlt (
             mFrameBufferBltLibConfigure,
             BltBuffer,
             BltOperation,
             SourceX, SourceY,
             DestinationX, DestinationY, Width, Height,
             Delta
             );
  if (!RETURN_ERROR (Status) && (BltOperation != EfiBltVideoToBltBuffer)) {
    UINTN Stride = This->Mode->Info->PixelsPerScanLine;
    UINTN PixelBytes = (This->Mode->Info->PixelFormat == PixelBitMask) ? 2 : 4;
    UINT8 *Row = (UINT8 *)(UINTN)This->Mode->FrameBufferBase + (DestinationY * Stride + DestinationX) * PixelBytes;
    if (Width == Stride) {
      WriteBackDataCacheRange (Row, Width * Height * PixelBytes);
    } else {
      for (UINTN Y = 0; Y < Height; Y++) {
        WriteBackDataCacheRange (Row + Y * Stride * PixelBytes, Width * PixelBytes);
      }
    }
  }
  gBS->RestoreTPL (Tpl);

  return RETURN_ERROR (Status) ? EFI_INVALID_PARAMETER : EFI_SUCCESS;
}

STATIC
EFI_STATUS
ConfigureDisplay (
  IN UINT32  Base,
  IN UINT32  Width,
  IN UINT32  Height,
  IN BOOLEAN Bgrx
  )
{
  RETURN_STATUS Status;
  UINTN Size = 0;

  mDisplayInfo.HorizontalResolution = Width;
  mDisplayInfo.VerticalResolution = Height;
  mDisplayInfo.PixelsPerScanLine = Width;
  mDisplayInfo.PixelFormat = Bgrx ? PixelBlueGreenRedReserved8BitPerColor : PixelBitMask;
  mDisplayInfo.PixelInformation.RedMask = Bgrx ? 0 : 0xf800;
  mDisplayInfo.PixelInformation.GreenMask = Bgrx ? 0 : 0x07e0;
  mDisplayInfo.PixelInformation.BlueMask = Bgrx ? 0 : 0x001f;

  mDisplayMode.MaxMode = 1;
  mDisplayMode.Info = &mDisplayInfo;
  mDisplayMode.SizeOfInfo = sizeof (mDisplayInfo);
  mDisplayMode.FrameBufferBase = Base;
  mDisplayMode.FrameBufferSize = (UINTN)Width * Height * (Bgrx ? 4 : FB_BYTES_PER_PIXEL);

  Status = FrameBufferBltConfigure ((VOID *)(UINTN)Base, &mDisplayInfo, NULL, &Size);
  if (Status != RETURN_BUFFER_TOO_SMALL) {
    return Status;
  }
  mFrameBufferBltLibConfigure = AllocatePool (Size);
  if (mFrameBufferBltLibConfigure == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }
  Status = FrameBufferBltConfigure ((VOID *)(UINTN)Base, &mDisplayInfo, mFrameBufferBltLibConfigure, &Size);
  if (RETURN_ERROR (Status)) {
    FreePool (mFrameBufferBltLibConfigure);
    mFrameBufferBltLibConfigure = NULL;
  }
  return Status;
}

EFI_STATUS
EFIAPI
SimpleFbDxeInitialize (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS Status;
  EFI_HANDLE Handle = NULL;
  UINT32 Base = FixedPcdGet32 (PcdMipiFrameBufferAddress);
  UINT32 Width = FixedPcdGet32 (PcdMipiFrameBufferWidth);
  UINT32 Height = FixedPcdGet32 (PcdMipiFrameBufferHeight);
  EFI_HOB_GUID_TYPE *Hob;
  GOYAVE_FRAMEBUFFER_HANDOFF *Display = NULL;
  BOOLEAN Bgrx = FALSE;
#ifdef GOYAVE_EXPERIMENTAL_BGRX
  GOYAVE_DISPC_STATE Stock = { 0 };
  UINT32 BgrxBase;
#endif

  if ((Base == 0) || (Width == 0) || (Height == 0) ||
      (FixedPcdGet32 (PcdMipiFrameBufferPixelBpp) != FB_BITS_PER_PIXEL)) {
    return EFI_DEVICE_ERROR;
  }
  Hob = GetFirstGuidHob (&gGoyaveFramebufferHandoffGuid);
  if ((Hob != NULL) && (GET_GUID_HOB_DATA_SIZE (Hob) >= sizeof (*Display))) {
    Display = GET_GUID_HOB_DATA (Hob);
  }

#ifdef GOYAVE_EXPERIMENTAL_BGRX
  if (Display != NULL) {
    Display->BgrxResult = GoyaveBgrxConfigFailed;
  }
  if ((Display != NULL) && (Base == 0x9eef4000U) && (Width == 1024) && (Height == 600) &&
      (Width * Height * 4 <= GOYAVE_DISPLAY_RESERVE_SIZE - GOYAVE_BGRX_OFFSET) &&
      DispcSelectBuffers (Base, Width, Height, &Base, &BgrxBase, Display)) {
    Status = ConfigureDisplay (BgrxBase, Width, Height, TRUE);
    if (!EFI_ERROR (Status)) {
      DisplaySetMode (&mDisplay, 0);
      Status = DispcEnableBgrx (Base, BgrxBase, Width, Height, &Stock);
      Display->BgrxResult = (UINT8)Stock.Result;
      Display->ConfirmedByIrq = Stock.ConfirmedByIrq;
      Display->TrialShadow = Stock.AttemptShadow;
      Display->TrialLayer = Stock.AttemptControl;
      Display->TrialIrq = Stock.AttemptInterrupt;
      if (!EFI_ERROR (Status)) {
        Bgrx = TRUE;
        Display->Bgrx = TRUE;
      } else {
        FreePool (mFrameBufferBltLibConfigure);
        mFrameBufferBltLibConfigure = NULL;
        if (Status == EFI_DEVICE_ERROR) {
          // Neither layout was confirmed by the active registers.
          return Status;
        }
      }
    }
  }
#endif

  if (!Bgrx) {
    Status = ConfigureDisplay (Base, Width, Height, FALSE);
    if (EFI_ERROR (Status)) {
      return Status;
    }
  }
  if (Display != NULL) {
    Display->ActiveBase = (UINT32)mDisplayMode.FrameBufferBase;
    Display->GraphicsOwnsDisplay = TRUE;
  }
  Status = gBS->InstallMultipleProtocolInterfaces (
                  &Handle, &gEfiDevicePathProtocolGuid, &mDisplayDevicePath,
                  &gEfiGraphicsOutputProtocolGuid, &mDisplay, NULL
                  );
  if (EFI_ERROR (Status)) {
#ifdef GOYAVE_EXPERIMENTAL_BGRX
    if (Bgrx && !DispcRestoreRgb565 (Base, &Stock)) {
      Status = EFI_DEVICE_ERROR;
    } else
#endif
    if (Display != NULL) {
      Display->GraphicsOwnsDisplay = FALSE;
      Display->Bgrx = FALSE;
      Display->ActiveBase = 0;
    }
    FreePool (mFrameBufferBltLibConfigure);
    mFrameBufferBltLibConfigure = NULL;
  }
  return Status;
}
