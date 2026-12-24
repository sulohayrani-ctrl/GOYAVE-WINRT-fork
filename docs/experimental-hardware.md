<!-- coderabbit-ai-generated:v1 -->

# Goyave experimental hardware and Windows RT handoff

This build targets the **SM-T113NU**. The [SM-T116 WinPE ACPI release](https://github.com/adamkiblawi82-cpu/GOYAVE-WINRT/releases/tag/sm-t116-winpe-acpi-test) provided the ACPI and event timer implementations. Use its attached source archive: the release tag points at the earlier base commit. The archive SHA-256 is `ce63c46bbce769739dcfccc4e0913eaf54e77a9e432e07207991851b0fdbb0df`. Its prebuilt menu, keyboard, diagnostics and SD modules were left out.

## Build and try one change at a time

From the repo, enable individual options alongside the [normal build options](../README.md). For example:

```sh
GOYAVE_TOUCH=TRUE STOCK_BOOT_IMG=/path/to/sm-t113nu-boot.img ./build.sh
```

| Build flag | Behavior |
| --- | --- |
| `GOYAVE_TOUCH=TRUE` | Probes the two touchscreen addresses found in the reference SM-T113NU DTBs. Reports coordinates as a UEFI absolute pointer. In the existing text menu, swipe up/down to move selection and tap to select the focused entry. A swipe up during the boot countdown can trigger the existing menu shortcut. Volume and Home still work if touch is absent. |
| `EXPERIMENTAL_ACPI=TRUE` | Publishes a minimal hardware reduced ACPI platform with one boot CPU and the SC8830 GIC. Adds GTDT only if the ARM generic counter is running and reports a frequency. |
| `SPRD_EVENT_TIMER=TRUE` | Uses the SC8830 AP event timer instead of the ARM architectural DXE timer. It drives firmware events and keypad/touch polling; it does not provide a Windows HAL timer driver. |

The flags default to FALSE. Any image with the flags enabled should be tested with a recovery path and a matching SM-T113NU boot image. The touch driver assumes the bootloader has already powered the panel and initialized it in a supported mode. It does not turn on unknown panel rails or upload controller firmware. The BT532 rotation is based on its portrait coordinate range and the landscape framebuffer and still needs on-device confirmation.

## Windows RT status

The changes fix framebuffer copies and provide a minimal ACPI handoff for testing. The physical display still scans out RGB565. Windows documents a physical 32-bit BGR framebuffer requirement for its UEFI boot graphics; the firmware does not claim to provide that mode. The [vendor kernel's display setup](https://github.com/TeamWin/android_kernel_samsung_goyave/blob/265eb78a34e6c29e1d6543c4727ab0e1e3c864bd/drivers/video/sprdfb/sprdfb_main.c) uses a different byte layout for its 32-bit mode. See the [Windows UEFI requirements](https://learn.microsoft.com/en-us/windows-hardware/drivers/bringup/uefi-requirements-that-apply-to-all-windows-platforms).

UEFI pointer input works only while firmware owns the device. Windows still needs native ARM32 drivers for the Mali Utgard GPU, Zinitix or Melfas touchscreen, Spreadtrum audio codec/VBC, and eMMC. The firmware does not advertise untested ACPI IDs for those devices. Secondary CPU startup, Windows RT/WinPE boot, and physical ACPI/timer/touch behavior remain unverified.

The touchscreen register and report formats were checked against the [Goyave vendor kernel](https://github.com/TeamWin/android_kernel_samsung_goyave/tree/265eb78a34e6c29e1d6543c4727ab0e1e3c864bd/drivers/input/touchscreen) and the device trees preserved in the [upstream Goyave RC2 image](https://github.com/vizPilot/edk2-goyavewifi/releases/tag/1.0-rc2).
