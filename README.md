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

## Prepare a device test

`out/kernel.img-kernel` is a **kernel payload**, not a flashable `boot.img`. It contains an ARM shim followed by the 2 MiB SC8830 firmware volume; the shim relocates the firmware to `0x80200000`.

Start with a stock boot image from the exact target tablet and keep a backup. Unpack it with Android Image Kitchen. Replace the kernel in its `split_img/` directory with `out/kernel.img-kernel`, keeping the stock kernel filename and boot header parameters, ramdisk, and device tree. Repack and inspect the generated boot image before testing. The build has no stock image input and therefore cannot verify or produce a model-specific boot image.

At startup, press **Volume Up** during the five-second wait to open the Boot Manager. Its menu includes **UEFI Shell** and **Goyave Diagnostics**. Diagnostics reports display resolution, timer events and disks via UEFI protocols. Press the volume keys to report input events and Home (Enter) to exit.

## Verification and limits

To test relocation after a build, install Python's `unicorn` package in a virtual environment and run:

```sh
python tools/test-boot-shim.py out/kernel.img-kernel \
  workspace/Build/SC8830Pkg/DEBUG_GCC5/FV/SC8830PKG_UEFI.fd
```

This checks the jump and byte-for-byte copy at overlapping, separate, and already-relocated addresses. It does not emulate the board or verify the display, timers, keys, or storage on hardware.

The Goyave reference reports boot to Shell, and includes a Spreadtrum eMMC driver. This port still needs physical SM-T113NU testing. microSD and USB host are not supported. Windows RT boot is not implemented: it still needs working SC8830 ACPI and Windows boot storage support, then an on-device boot test. The ACPI files under `SC8830Pkg/AcpiTables` are reference material; the build does not inject them.

## Credits and licenses

The SC8830 platform, shim, keypad, framebuffer, and SoC bring-up are based on the Goyave reference and retain their source notices and credits. That project credits the Lumia950XL and Lumia930 platforms, edk2-msm8909, edk2-exynos9830, edk2-exynos5410, HtcLeoPkg, U-Boot, Linux, and RadGoodNow. Goyave Diagnostics adapts the UEFI-level features of GoyaWifiDiag, which was inspired by RossaDiag. See each source file and [LICENSES](LICENSES/) for license terms.
