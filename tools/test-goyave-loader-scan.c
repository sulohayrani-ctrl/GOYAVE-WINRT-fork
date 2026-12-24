/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <assert.h>
#include "../SC8830Pkg/Application/GoyaveDiagnostics/WindowsTrace.c"

EFI_GUID gEfiSimpleFileSystemProtocolGuid;
STATIC EFI_HANDLE mVolumes[] = {(EFI_HANDLE)1, (EFI_HANDLE)2};
STATIC EFI_FILE_PROTOCOL mRoot;
STATIC EFI_FILE_PROTOCOL mFile;
STATIC UINTN mOpened;
STATIC UINTN mClosed;

STATIC BOOLEAN IsEqual (CONST CHAR16 *A, CONST CHAR16 *B) {
  while (*A != 0 && *A == *B) {
    A++;
    B++;
  }
  return *A == *B;
}

STATIC EFI_STATUS EFIAPI CloseFile (EFI_FILE_PROTOCOL *This) {
  mClosed++;
  return EFI_SUCCESS;
}

STATIC EFI_STATUS EFIAPI OpenFile (EFI_FILE_PROTOCOL *This, EFI_FILE_PROTOCOL **File,
                                   CHAR16 *Path, UINT64 Mode, UINT64 Attributes) {
  assert (Mode == EFI_FILE_MODE_READ && Attributes == 0);
  if (!IsEqual (Path, L"\\bootmgr.efi") && !IsEqual (Path, L"\\EFI\\BOOT\\BOOTARM.EFI")) {
    return EFI_NOT_FOUND;
  }
  mOpened++;
  *File = &mFile;
  return EFI_SUCCESS;
}

STATIC EFI_STATUS EFIAPI OpenVolume (EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *This, EFI_FILE_PROTOCOL **Root) {
  *Root = &mRoot;
  return EFI_SUCCESS;
}

STATIC EFI_SIMPLE_FILE_SYSTEM_PROTOCOL mFat = { .OpenVolume = OpenVolume };
STATIC EFI_STATUS EFIAPI GetFs (EFI_HANDLE Handle, EFI_GUID *Protocol, VOID **Fs) {
  if (Handle != mVolumes[1]) {
    return EFI_UNSUPPORTED;
  }
  *Fs = &mFat;
  return EFI_SUCCESS;
}

STATIC EFI_STATUS EFIAPI GetVolumes (EFI_LOCATE_SEARCH_TYPE Type, EFI_GUID *Protocol,
                                     VOID *Key, UINTN *Count, EFI_HANDLE **Handles) {
  assert (Type == ByProtocol && Protocol == &gEfiSimpleFileSystemProtocolGuid);
  *Count = ARRAY_SIZE (mVolumes);
  *Handles = mVolumes;
  return EFI_SUCCESS;
}

VOID EFIAPI FreePool (VOID *Buffer) { assert (Buffer == mVolumes); }
UINTN EFIAPI UnicodeSPrint (CHAR16 *Dest, UINTN Size, CONST CHAR16 *Format, ...) {
  Dest[0] = 0;
  return 0;
}
STATIC EFI_BOOT_SERVICES Services = { .LocateHandleBuffer = GetVolumes, .HandleProtocol = GetFs };
EFI_BOOT_SERVICES *gBS = &Services;

int main (void) {
  TRACE_FILE Files[MAX_TRACE_FILES];
  mFile.Close = CloseFile;
  mRoot.Open = OpenFile;
  mRoot.Close = CloseFile;
  assert (FindLoaders (Files) == 2);
  assert (Files[0].Volume == mVolumes[1] && IsEqual (Files[0].Path, L"\\bootmgr.efi"));
  assert (Files[1].Volume == mVolumes[1] && IsEqual (Files[1].Path, L"\\EFI\\BOOT\\BOOTARM.EFI"));
  assert (mOpened == 2 && mClosed == 3);
  return 0;
}
