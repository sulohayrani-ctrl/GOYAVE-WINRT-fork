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

STATIC FRAME_BUFFER_CONFIGURE        *mFrameBufferBltLibConfigure;
STATIC UINTN                         mFrameBufferBltLibConfigureSize;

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
  NULL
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
    UINT16 *Row = (UINT16 *)(UINTN)This->Mode->FrameBufferBase + DestinationY * Stride + DestinationX;
    if (Width == Stride) {
      WriteBackDataCacheRange (Row, Width * Height * sizeof (*Row));
    } else {
      for (UINTN Y = 0; Y < Height; Y++) {
        WriteBackDataCacheRange (Row + Y * Stride, Width * sizeof (*Row));
      }
    }
  }
  gBS->RestoreTPL (Tpl);

  return RETURN_ERROR (Status) ? EFI_INVALID_PARAMETER : EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
SimpleFbDxeInitialize
(
    IN EFI_HANDLE         ImageHandle,
    IN EFI_SYSTEM_TABLE   *SystemTable
)
{

    EFI_STATUS          Status                  = EFI_SUCCESS;
    EFI_HANDLE          hUEFIDisplayHandle      = NULL;

    /* Retrieve simple frame buffer from pre-SEC bootloader */
    DEBUG((EFI_D_ERROR, "SimpleFbDxe: Retrieve MIPI FrameBuffer parameters from PCD\n"));
    UINT32              MipiFrameBufferAddr     = FixedPcdGet32(PcdMipiFrameBufferAddress);
    UINT32              MipiFrameBufferWidth    = FixedPcdGet32(PcdMipiFrameBufferWidth);
    UINT32              MipiFrameBufferHeight   = FixedPcdGet32(PcdMipiFrameBufferHeight);

    /* Sanity check */
    if (MipiFrameBufferAddr == 0 || MipiFrameBufferWidth == 0 || MipiFrameBufferHeight == 0 ||
        FixedPcdGet32 (PcdMipiFrameBufferPixelBpp) != FB_BITS_PER_PIXEL)
    {
        DEBUG((EFI_D_ERROR, "SimpleFbDxe: Invalid FrameBuffer parameters\n"));
        return EFI_DEVICE_ERROR;
    }

    /* Prepare struct */
    if (mDisplay.Mode == NULL)
    {
        Status = gBS->AllocatePool(
            EfiBootServicesData,
            sizeof(EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE),
            (VOID **) &mDisplay.Mode
        );

        ASSERT_EFI_ERROR(Status);
        if (EFI_ERROR(Status)) return Status;

        ZeroMem(mDisplay.Mode, sizeof(EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE));
    }
    
    if (mDisplay.Mode->Info == NULL)
    {
        Status = gBS->AllocatePool(
            EfiBootServicesData,
            sizeof(EFI_GRAPHICS_OUTPUT_MODE_INFORMATION),
            (VOID **) &mDisplay.Mode->Info
        );

        ASSERT_EFI_ERROR(Status);
        if (EFI_ERROR(Status)) return Status;

        ZeroMem(mDisplay.Mode->Info, sizeof(EFI_GRAPHICS_OUTPUT_MODE_INFORMATION));
    }

    /* Set information */
    mDisplay.Mode->MaxMode = 1;
    mDisplay.Mode->Mode = 0;
    mDisplay.Mode->Info->Version = 0;

    mDisplay.Mode->Info->HorizontalResolution = MipiFrameBufferWidth;
    mDisplay.Mode->Info->VerticalResolution = MipiFrameBufferHeight;

    /* Goyave scans out a 16-bit RGB565 framebuffer. */
    UINT32 LineLength = MipiFrameBufferWidth * FB_BYTES_PER_PIXEL;
    UINT32 FrameBufferSize = LineLength * MipiFrameBufferHeight;
    EFI_PHYSICAL_ADDRESS FrameBufferAddress = MipiFrameBufferAddr;

    mDisplay.Mode->Info->PixelsPerScanLine = MipiFrameBufferWidth;
    mDisplay.Mode->Info->PixelFormat = PixelBitMask;
    mDisplay.Mode->Info->PixelInformation.RedMask = 0xf800;
    mDisplay.Mode->Info->PixelInformation.GreenMask = 0x07e0;
    mDisplay.Mode->Info->PixelInformation.BlueMask = 0x001f;
    mDisplay.Mode->SizeOfInfo = sizeof(EFI_GRAPHICS_OUTPUT_MODE_INFORMATION);
    mDisplay.Mode->FrameBufferBase = FrameBufferAddress;
    mDisplay.Mode->FrameBufferSize = FrameBufferSize;

    //
    // Create the FrameBufferBltLib configuration.
    //
    Status = FrameBufferBltConfigure (
                     (VOID *) (UINTN) mDisplay.Mode->FrameBufferBase,
                     mDisplay.Mode->Info,
                     mFrameBufferBltLibConfigure,
                     &mFrameBufferBltLibConfigureSize
                     );
    if (Status == RETURN_BUFFER_TOO_SMALL) {
      mFrameBufferBltLibConfigure = AllocatePool (mFrameBufferBltLibConfigureSize);
      if (mFrameBufferBltLibConfigure != NULL) {
        Status = FrameBufferBltConfigure (
                         (VOID *) (UINTN) mDisplay.Mode->FrameBufferBase,
                         mDisplay.Mode->Info,
                         mFrameBufferBltLibConfigure,
                         &mFrameBufferBltLibConfigureSize
                         );
      }
    }
    if (RETURN_ERROR (Status)) {
        return (mFrameBufferBltLibConfigure == NULL) ? EFI_OUT_OF_RESOURCES : Status;
    }
    // Leave the boot trace visible until the graphics console sets its mode.
 
    /* Register handle */
    Status = gBS->InstallMultipleProtocolInterfaces(
        &hUEFIDisplayHandle,
        &gEfiDevicePathProtocolGuid,
        &mDisplayDevicePath,
        &gEfiGraphicsOutputProtocolGuid,
        &mDisplay,
        NULL);

    if (!EFI_ERROR (Status)) {
        EFI_HOB_GUID_TYPE *Hob = GetFirstGuidHob (&gGoyaveFramebufferHandoffGuid);
        if (Hob != NULL && GET_GUID_HOB_DATA_SIZE (Hob) >= sizeof (BOOLEAN)) {
            *(BOOLEAN *)GET_GUID_HOB_DATA (Hob) = TRUE;
        }
    }
    return Status;

}