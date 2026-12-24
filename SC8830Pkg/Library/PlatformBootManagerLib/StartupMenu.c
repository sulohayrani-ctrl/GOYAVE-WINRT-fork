/** @file
  Open the boot menu at startup.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include <Uefi.h>
#include <Library/UefiBootManagerLib.h>
EFI_STATUS EFIAPI PlatformShowStartupMenu (VOID) {
  EFI_STATUS Status;
  EFI_BOOT_MANAGER_LOAD_OPTION Menu;
  Status = EfiBootManagerGetBootManagerMenu (&Menu);
  if (EFI_ERROR (Status)) {
    if (Status != EFI_NOT_FOUND) EfiBootManagerFreeLoadOption (&Menu);
    return Status;
  }
  EfiBootManagerBoot (&Menu);
  Status = Menu.Status;
  EfiBootManagerFreeLoadOption (&Menu);
  return Status;
}
