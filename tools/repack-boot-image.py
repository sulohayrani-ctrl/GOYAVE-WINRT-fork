#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Replace the ARM kernel in a legacy Goyave Android boot image."""

import argparse
import hashlib
from pathlib import Path
import struct
import tempfile


BOOT_MAGIC = b"ANDROID!"
SAMSUNG_FOOTER = b"SEANDROIDENFORCE"
ZIMAGE_MAGIC = 0x016F2818
HEADER_ID_OFFSET = 576


def boot_id(components):
    """AOSP legacy boot image ID: SHA-1 over each section and its LE length."""
    digest = hashlib.sha1(usedforsecurity=False)
    for component in components:
        digest.update(component)
        digest.update(struct.pack("<I", len(component)))
    return digest.digest().ljust(32, b"\0")


def repack(stock, payload):
    if len(stock) < 2048 or not stock.startswith(BOOT_MAGIC):
        raise ValueError("expected a raw legacy Android boot.img (ANDROID!)")

    (kernel_size, kernel_addr, ramdisk_size, ramdisk_addr, second_size,
     _, _, page_size, version_or_dt_size, _) = struct.unpack_from("<10I", stock, 8)
    if page_size not in (2048, 4096, 8192, 16384):
        raise ValueError("unsupported legacy page size")
    if 0 < version_or_dt_size < 40:
        raise ValueError("only v0 and legacy images with a separate DT section are supported")
    if not kernel_size or not ramdisk_size or second_size:
        raise ValueError("expected a kernel and ramdisk without a second-stage loader")

    dt_size = version_or_dt_size
    sizes = (kernel_size, ramdisk_size, second_size) + ((dt_size,) if dt_size else ())
    header = bytearray(stock[:page_size])
    offset = page_size
    sections = []
    for size in sizes:
        next_offset = offset + (size + page_size - 1) // page_size * page_size
        if next_offset > len(stock):
            raise ValueError("boot image is truncated")
        sections.append(stock[offset:offset + size])
        offset = next_offset

    footer = stock[offset:]
    if footer not in (b"", SAMSUNG_FOOTER):
        raise ValueError("unknown boot image trailer; refusing to modify it")

    # Some legacy images append a DTB to the ARM zImage rather than using dt_size.
    kernel = sections[0]
    if len(kernel) >= 48:
        magic, start, end = struct.unpack_from("<III", kernel, 36)
        if magic == ZIMAGE_MAGIC:
            zimage_size = end - start
            if not 48 <= zimage_size <= len(kernel):
                raise ValueError("invalid ARM zImage extent; cannot preserve appended data")
            payload += kernel[zimage_size:]

    if (kernel_addr < ramdisk_addr + ramdisk_size and
            ramdisk_addr < kernel_addr + len(payload)):
        raise ValueError("replacement kernel overlaps the ramdisk load address")

    sections[0] = payload
    struct.pack_into("<I", header, 8, len(payload))
    header[HEADER_ID_OFFSET:HEADER_ID_OFFSET + 32] = boot_id(sections)
    return bytes(header) + b"".join(
        section.ljust((len(section) + page_size - 1) // page_size * page_size, b"\0")
        for section in sections
    ) + footer


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stock_image", type=Path)
    parser.add_argument("kernel_payload", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    if args.output.resolve() in (args.stock_image.resolve(), args.kernel_payload.resolve()):
        parser.error("output must differ from the two inputs")

    try:
        payload = args.kernel_payload.read_bytes()
        if not payload:
            raise ValueError("kernel payload is empty")
        image = repack(args.stock_image.read_bytes(), payload)
        args.output.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.NamedTemporaryFile(dir=args.output.parent, delete=False) as tmp:
            temp_path = Path(tmp.name)
            try:
                tmp.write(image)
                tmp.close()
                temp_path.replace(args.output)
            finally:
                temp_path.unlink(missing_ok=True)
    except (OSError, ValueError, struct.error) as error:
        parser.error(str(error))

    print(f"Wrote {args.output} ({len(image)} bytes; hardware boot unverified)")


if __name__ == "__main__":
    main()
