<!-- coderabbit-ai-generated:v1 -->

# GOYAVE-WINRT: Goyave Wi-Fi UEFI

Experimental 32-bit EDK2 firmware for the **Samsung Galaxy Tab E Lite 7.0 Wi-Fi (SM-T113NU, `goyavewifi`)**. The Spreadtrum SC8830 platform comes from [vizPilot's Goyave Wi-Fi port](https://github.com/vizPilot/edk2-goyavewifi/tree/90488e404dac8dfcc96c6ec4fba8fd79a33d3092). The diagnostics and one-command build follow the [Goya Wi-Fi project](https://github.com/samsung-goya/edk2-goyawifi/tree/707d45df667f05872393698149c297511d775334). Goya's Marvell register map, drivers, device tree, and Windows drivers are specific to SM-T110 and cannot be reused on this tablet.

## Build

Use Linux with Git, Make, native GCC/G++, UUID development headers, Python 3, and the `arm-linux-gnueabi-` cross toolchain. On Ubuntu:

```sh
<!-- coderabbit-ai-generated:v1 -->

<!-- coderabbit-ai-generated-section:v1:159440c49f8521f01d6ec7b63a4682ebd10f5195e2fafb24854fca6a80cb3581 -->

sudo apt install git build-essential uuid-dev python3 gcc-arm-linux-gnueabi binutils-arm-linux-gnueabi acpica-tools nasm

<!-- /coderabbit-ai-generated:v1 -->
./build.sh
```

With GCC 15 or newer as the default host compiler, install `gcc-14` and `g++-14` and run `HOST_CC=gcc-14 HOST_CXX=g++-14 ./build.sh`. The pinned VFR compiler uses pre-C23 C syntax.

The script fetches EDK2 `edk2-stable202408.01` and its pinned submodules, or uses a checkout at the same revision if `EDK2=/path/to/edk2` is set. Set `JOBS` to change the number of build jobs (default: 2). The build target is DEBUG because the Goyave reference reports a data abort with RELEASE.

<!-- coderabbit-ai-generated:v1 -->

<!-- coderabbit-ai-generated-section:v1:607258ac6c03038c8e51dcbd0e8094ff456f835c25c7cbbf9f1c68fc26a39611 -->

## Build an Android boot image

`./build.sh` produces `out/kernel.img-kernel`, a kernel payload containing the ARM relocation shim and the 2 MiB firmware volume. To also produce `out/boot.img`, supply a legacy Android boot image for the **SM-T113NU**:

```sh
STOCK_BOOT_IMG=/path/to/boot.img ./build.sh
```

The [Goyave RC2 release image](https://github.com/vizPilot/edk2-goyavewifi/releases/tag/1.0-rc2) can also serve as a template. Its `boot-goyave.img` SHA-256 is `2f75ade110368d7f5f13d94fa5148857342ba23cd39ff4285441d2aada4d995a`. The repacker preserves the template's load addresses, command line, ramdisk, and Spreadtrum DT section, and replaces the kernel and the boot image ID. Use a matching device backup and keep a working recovery path before testing. The generated file is a raw Android boot image, without an Odin TAR wrapper.

<!-- coderabbit-ai-generated:v1 -->

<!-- coderabbit-ai-generated-section:v1:98cdfeee5748858e411ed9dfd21b8e1ba76cd9c9ca542d1c527f3304f9a6e31c -->

## SM-T116 menu build

<!-- coderabbit-ai-generated:v1 -->

<!-- coderabbit-ai-generated-section:v1:113577a13de7fab817ddf0c682d4fa7f576398fc1ec62e53f3a8ddc72cf6b140 -->

Use the **SM-T116** image from the [WinPE ACPI test release](https://github.com/adamkiblawi82-cpu/GOYAVE-WINRT/releases/tag/sm-t116-winpe-acpi-test) as the template (SHA-256 `d10c38afc66c11d2089817023235df96b6498e4cc1e73ff5e492098ff9c021f1`). Its source archive supplies the keypad and startup menu code, and the common high RAM range. Two of its five device trees describe 512 MiB boards. The SM-T116 build limits allocations to the common range even on 1 GiB models. The build flag selects firmware settings; it does not convert a Wi-Fi template.

For a confirmed **1 GiB SM-T116**, set `SM_T116_1GB=TRUE` alongside `SM_T116=TRUE`. The MELFAS DT from the linked release (`mms_ts@48`) declares RAM from `0x80000000` to `0xc0000000`. The build exposes the RAM above the display carve-outs and retains the SMEM, modem and display reservations. The repacker preserves all five template DTs, so the 1 GiB image should only be used on matching hardware. The SM-T113 Wi-Fi build keeps its existing memory profile.

Optionally set `EXPERIMENTAL_BGRX=TRUE` for the SM-T116 graphics test. This tries a separate 32-bit scanout in the DT display reservation and checks that the controller latched it before reporting 32-bit BGR in GOP. The regular image keeps the bootloader's RGB565 scanout. If the controller rejects the test mode and the stock mode can be restored, the test image uses RGB565. Check **Boot Manager → Goyave Diagnostics** for the actual mode. No panel timings or touch firmware are replaced.

To check the 1 GiB memory map in emulation, use `tools/test-prepi.py --melfas-dtb /path/to/melfas.dtb <firmware.fd>`. The Windows loading bar verifies that an EFI loader started, but Windows PE startup after the loading bar and physical color order still need verification on the tablet.

<!-- /coderabbit-ai-generated:v1 -->

```sh
SM_T116=TRUE EXPERIMENTAL_ACPI=TRUE SPRD_EVENT_TIMER=TRUE GOYAVE_TOUCH=TRUE \
  STOCK_BOOT_IMG=/path/to/sm-t116/boot.img ./build.sh
```

<!-- coderabbit-ai-generated:v1 -->

<!-- coderabbit-ai-generated-section:v1:38e2f14cd26cacb13bbe02f9f775cf9cc6490dba8c128d9608d5f8c8725f73c8 -->

The result is a raw Android `out/boot.img`. Use `tools/test-prepi.py --sm-t116` with the FD below to verify the memory handoff. Physical boot, the UI, and OS handoff are unverified. The experimental firmware drivers do not provide Windows graphics acceleration, touch, audio or storage drivers.

Set `DXE_QUIET=TRUE` to show warnings and errors during early DXE without the per-driver trace. Omit the flag to get the full trace. Both builds retain PrePi logs and hand over the screen to graphics for setup.

<!-- /coderabbit-ai-generated:v1 -->

## Try EFI applications and operating systems

<!-- coderabbit-ai-generated:v1 -->

<!-- coderabbit-ai-generated-section:v1:15c95b58f38dbc9de8a3760e391ef7820fed54ae1d8d94c036030670a8ba6670 -->

Setup now opens first. Choose **Boot Manager**. Move with Volume +/− and select with Home or a short Power press and release. If the touch panel was initialized, swipe up/down to move, tap to select the focused item or swipe left for Esc. Choose **Continue** on the main screen for normal boot.

<!-- coderabbit-ai-generated:v1 -->

<!-- coderabbit-ai-generated-section:v1:7855359bd56fc13eaa34658da059b9ef4e6525e4a1e3ccd270b1f8b2463438d2 -->

**Display and WinPE tests:** Reboot to setup and choose **Boot Manager → Goyave Diagnostics** with Volume Up/Down and Home. In Diagnostics, tap an item or use the same buttons.

<!-- coderabbit-ai-generated:v1 -->

<!-- coderabbit-ai-generated-section:v1:6225d847264a9404c0c473baa21156310cd893fcb83e61d73658409963a5dc6f -->

- **Color bars** shows red, green, blue and white from left to right. Tap or press a key to go back.
<!-- coderabbit-ai-generated:v1 -->

<!-- coderabbit-ai-generated-section:v1:b432938da33e1ac7fe33cc4527ee608199d7fa371d79f97f958172b144d104eb -->

- **Touch tracker** displays coordinates and draws a trail for each contact. Home or Escape exits. The MMS449 reads banked MIP packets, independently of the legacy MELFAS decoder. On the confirmed SM-T116 1 GiB MMS449 variant, `MMS449_POWER=TRUE` enables a test-only power retry. It checks the SC2723 chip ID and powers the DT's vddsim2 rail at the vendor's 3.3 V setting only if it was off. It leaves an already powered rail alone and restores prior settings on failure or at OS handoff. **Display and ACPI** reports the probe, power and driver statuses.

<!-- /coderabbit-ai-generated:v1 -->
<!-- coderabbit-ai-generated:v1 -->

<!-- coderabbit-ai-generated-section:v1:99bd160f9920c04237cd4f73d2e13064bea057c0a0a393c56eab121932919f98 -->

<!-- coderabbit-ai-generated:v1 -->

<!-- coderabbit-ai-generated-section:v1:5d3b70046620b7573df6ad134a2b562e79b6a692d48a981a2b82c46ff7815fbb -->

- **Display and ACPI** shows the current framebuffer, the bootloader's programmed and shadow addresses, the reason for any 32-bit fallback, and the GTDT and ARM counter status. The MELFAS DT's 24-bit panel bus is separate from framebuffer format. A working counter is required before firmware advertises GTDT. On controllers whose shadow registers both read zero, the graphics test requires a fresh display update interrupt and matching programmed address and format. A stale interrupt or a failed update leaves GOP in the real RGB565 mode. The screen also shows the MMS449 raw geometry and probe result. If the CPU reports an ARM generic timer, Diagnostics compares the counter against the 1 kHz Spreadtrum system counter even when the frequency register reads zero. The measurement does not change the ACPI tables.

<!-- /coderabbit-ai-generated:v1 -->

<!-- /coderabbit-ai-generated:v1 -->
- **Timer and storage** shows firmware timer events and disks. The firmware's Spreadtrum timer test does not prove Windows has a usable ARM timer.

<!-- /coderabbit-ai-generated:v1 -->
- **Trace WinPE loader** searches readable firmware filesystems for root, `\Boot` and standard EFI paths for `bootmgr.efi` and `bootarm.efi`, and the standard `bootmgfw.efi` path. Pick your file and volume; no saved boot entry is needed. The test distinguishes an EFI load failure from a return after launch. A green and magenta mark at the lower left confirms the loader reached the successful ExitBootServices notification. Only this explicit trace writes the mark. Windows may clear it or stop scanout, so a missing mark is inconclusive. Firmware cannot print Windows kernel logs after handoff.

<!-- /coderabbit-ai-generated:v1 -->

<!-- /coderabbit-ai-generated:v1 -->

- **UEFI Shell and Goyave Diagnostics:** Diagnostics checks display, timers, disks and keypad input.
- **Linux GRUB:** Boot Manager detects a 32-bit ARM GRUB loader at `\EFI\Linux\grubarm.efi` on a readable FAT filesystem. Supply the corresponding GRUB configuration, kernel, device tree and root filesystem.

<!-- /coderabbit-ai-generated:v1 -->
- **Linux and other ARM EFI programs:** Use a 32-bit ARM EFI loader at `\EFI\BOOT\BOOTARM.EFI` on a FAT volume the firmware can read, or launch the EFI application from the shell. Linux needs a kernel with the ARM EFI stub, a device tree compatible with that kernel and board, and a root filesystem (or initramfs). For a manual shell test, e.g. `fs0:\linux.efi dtb=\goyave.dtb initrd=\initramfs.img`, use the filesystem ID that actually contains your files and supply the kernel's required root arguments. See the [Linux EFI stub documentation](https://docs.kernel.org/admin-guide/efi-stub.html).
<!-- coderabbit-ai-generated:v1 -->

<!-- coderabbit-ai-generated-section:v1:52c745c760d8a4d7fe2b4e66326bda06d62d7faaa1d2f37c64bc44dc05285b4e -->

- **Windows RT:** If a readable FAT filesystem contains `\EFI\Microsoft\Boot\bootmgfw.efi`, Boot Manager lists **Windows Boot Manager (experimental)** for manual launch. This is a loader entry. Windows RT still needs working SC8830 ACPI, a supported framebuffer mode and native Windows drivers for boot storage. The default build leaves the reference ACPI files out; see [the experimental hardware build options](docs/experimental-hardware.md) for the ACPI, timer and touch ports. See [Windows UEFI requirements](https://learn.microsoft.com/en-us/windows-hardware/drivers/bringup/uefi-requirements-that-apply-to-all-windows-platforms).


<!-- /coderabbit-ai-generated:v1 -->

The firmware still needs testing on an SM-T113NU. The boot menu, EFI loaders, eMMC, and operating system handoff have not been verified on hardware. microSD and USB host remain unsupported.

## Verify a build

```sh
python3 tools/test-repack-boot-image.py
# Install Unicorn in a Python environment for this test.
python3 tools/test-boot-shim.py out/kernel.img-kernel \
  workspace/Build/SC8830Pkg/DEBUG_GCC5/FV/SC8830PKG_UEFI.fd
python3 tools/test-prepi.py workspace/Build/SC8830Pkg/DEBUG_GCC5/FV/SC8830PKG_UEFI.fd
```

The first test checks the legacy Android layout and retained sections, including the separate DT section. The second runs the shim at three load addresses and compares the relocated firmware. The third emulates PrePi through DXE entry and checks the real stack HOB. If a device stops at startup, capture the last complete `PrePi:` line and the screen. The log distinguishes MMU setup, library constructors, DXE decompression and loading DXE.

## Credits and licenses

The SC8830 platform, shim, keypad, framebuffer, and SoC bring-up are based on the Goyave reference and retain their source notices and credits. That project credits the Lumia950XL and Lumia930 platforms, edk2-msm8909, edk2-exynos9830, edk2-exynos5410, HtcLeoPkg, U-Boot, Linux, and RadGoodNow. Goyave Diagnostics adapts the UEFI-level features of GoyaWifiDiag, which was inspired by RossaDiag. See each source file and [LICENSES](LICENSES/) for license terms.


<!-- /coderabbit-ai-generated:v1 -->