#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Prepend the SC8830 relocation shim to a Goyave firmware device image."""

import argparse
from pathlib import Path
import re
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parent.parent


def layout():
    """Use the same load address and size as the firmware build."""
    fdf = (ROOT / "SC8830Pkg/SC8830Pkg.fdf").read_text()
    fd = fdf.split("[FD.SC8830PKG_UEFI]", 1)[1].split("[FV.", 1)[0]
    return tuple(
        int(re.search(rf"^{field}\s*=\s*(0x[\da-fA-F]+)", fd, re.M)[1], 16)
        for field in ("BaseAddress", "Size")
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("firmware", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("cross_prefix", nargs="?", default="arm-linux-gnueabi-")
    args = parser.parse_args()

    if args.firmware.resolve() == args.output.resolve():
        parser.error("output must differ from the firmware input")
    base, size = layout()
    firmware = args.firmware.read_bytes()
    if len(firmware) != size or firmware[0x28:0x2C] != b"_FVH":
        parser.error(f"expected a {size:#x}-byte SC8830 firmware volume")

    with tempfile.TemporaryDirectory() as directory:
        obj = Path(directory) / "BootShim.o"
        binary = Path(directory) / "BootShim.bin"
        subprocess.run(
            [
                f"{args.cross_prefix}gcc", "-c", "-march=armv7-a",
                f"-DUEFI_BASE={base:#x}", f"-DUEFI_SIZE={size:#x}",
                str(ROOT / "BootShim/BootShim.S"), "-o", str(obj),
            ],
            check=True,
        )
        subprocess.run(
            [f"{args.cross_prefix}objcopy", "-O", "binary", str(obj), str(binary)],
            check=True,
        )
        shim = binary.read_bytes()

    args.output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=args.output.parent, delete=False) as payload:
        try:
            payload.write(shim)
            payload.write(firmware)
            payload.close()
            Path(payload.name).replace(args.output)
        finally:
            Path(payload.name).unlink(missing_ok=True)
    print(f"Wrote {args.output} (Android kernel payload; requires repacking)")


if __name__ == "__main__":
    main()
