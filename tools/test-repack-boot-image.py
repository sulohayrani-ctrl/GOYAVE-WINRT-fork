#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Check the legacy Android image layout without relying on the repacker to read it."""

import hashlib
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest


PAGE = 2048
SEANDROID = b"SEANDROIDENFORCE"
REPACK = Path(__file__).with_name("repack-boot-image.py")


def aligned(length):
    return (length + PAGE - 1) & ~(PAGE - 1)


def template(kernel=b"K" * 100, ramdisk=b"R" * 2100, dt=b"", footer=b"", version=None):
    header = bytearray(PAGE)
    struct.pack_into(
        "<8s10I", header, 0, b"ANDROID!", len(kernel), 0x8000, len(ramdisk),
        0x1000000, 0, 0xF00000, 0x100, PAGE, len(dt) if version is None else version, 0,
    )
    header[48:56] = b"goyave\0\0"
    header[64:72] = b"console="
    return bytes(header) + b"".join(x.ljust(aligned(len(x)), b"\0")
                                   for x in (kernel, ramdisk, dt)) + footer


class RepackTest(unittest.TestCase):
    def run_case(self, stock, payload=b"EFI" * 1000, success=True):
        with tempfile.TemporaryDirectory() as directory:
            stock_path = Path(directory, "stock.img")
            stock_path.write_bytes(stock)
            payload_path = Path(directory, "payload")
            payload_path.write_bytes(payload)
            output_path = Path(directory, "boot.img")
            result = subprocess.run(
                [sys.executable, str(REPACK), str(stock_path), str(payload_path),
                 str(output_path)], capture_output=True, text=True, check=False,
            )
            self.assertEqual(stock_path.read_bytes(), stock)
            if success:
                self.assertEqual(result.returncode, 0, result.stderr)
                return output_path.read_bytes()
            self.assertNotEqual(result.returncode, 0)
            self.assertFalse(os.path.exists(output_path))
            return result.stderr

    def check_image(self, stock, image, kernel, ramdisk, dt=b"", footer=b""):
        self.assertEqual(struct.unpack_from("<I", image, 8)[0], len(kernel))
        self.assertEqual(image[:8], stock[:8])
        self.assertEqual(image[12:576], stock[12:576])
        self.assertEqual(image[608:PAGE], stock[608:PAGE])
        kernel_offset = PAGE
        ramdisk_offset = kernel_offset + aligned(len(kernel))
        dt_offset = ramdisk_offset + aligned(len(ramdisk))
        self.assertEqual(image[kernel_offset:kernel_offset + len(kernel)], kernel)
        self.assertEqual(image[ramdisk_offset:ramdisk_offset + len(ramdisk)], ramdisk)
        self.assertEqual(image[dt_offset:dt_offset + len(dt)], dt)
        self.assertEqual(image[dt_offset + aligned(len(dt)):], footer)
        digest_input = (kernel + len(kernel).to_bytes(4, "little") +
                        ramdisk + len(ramdisk).to_bytes(4, "little") + bytes(4))
        if dt:
            digest_input += dt + len(dt).to_bytes(4, "little")
        self.assertEqual(image[576:608],
                         hashlib.sha1(digest_input, usedforsecurity=False).digest() + bytes(12))

    def test_aosp_legacy(self):
        stock = template()
        self.check_image(stock, self.run_case(stock), b"EFI" * 1000, b"R" * 2100)

    def test_separate_vendor_device_tree_and_footer(self):
        dt = b"SPRD" + b"D" * 3000
        stock = template(dt=dt, footer=SEANDROID)
        self.check_image(stock, self.run_case(stock), b"EFI" * 1000, b"R" * 2100, dt, SEANDROID)

    def test_zimage_appended_data(self):
        zimage = bytearray(100)
        struct.pack_into("<III", zimage, 36, 0x016F2818, 0x8000, 0x8000 + len(zimage))
        appendix = b"\xd0\x0d\xfe\xed" + bytes(512)
        stock = template(kernel=zimage + appendix)
        self.check_image(stock, self.run_case(stock), b"EFI" * 1000 + appendix, b"R" * 2100)

    def test_rejects_unsupported_or_truncated_image(self):
        for stock, message in (
            (template(version=2), "only v0"),
            (template()[:-1], "truncated"),
            (template(footer=b"unknown tail"), "unknown boot image trailer"),
        ):
            with self.subTest(message=message):
                self.assertIn(message, self.run_case(stock, success=False))

    def test_rejects_ramdisk_overlap(self):
        stock = bytearray(template())
        struct.pack_into("<I", stock, 20, 0x8000 + 2000)
        self.assertIn("overlaps the ramdisk", self.run_case(stock, success=False))


if __name__ == "__main__":
    unittest.main()
