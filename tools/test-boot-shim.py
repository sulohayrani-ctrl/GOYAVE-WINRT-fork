#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Run the packed SC8830 shim up to its handoff to the firmware in Unicorn."""

import argparse
from pathlib import Path

from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM
from unicorn.arm_const import UC_ARM_REG_PC


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("payload", type=Path)
    parser.add_argument("firmware", type=Path)
    args = parser.parse_args()

    payload = args.payload.read_bytes()
    firmware = args.firmware.read_bytes()
    size = 0x00200000
    destination = 0x80200000
    shim_size = len(payload) - size
    if len(firmware) != size or shim_size <= 0 or payload[shim_size:] != firmware:
        raise SystemExit("payload does not contain the input SC8830 firmware")

    # Simulate overlapping, non-overlapping, and already-relocated inputs.
    for entry in (0x80008000, 0x80800000, destination - shim_size):
        emulator = Uc(UC_ARCH_ARM, UC_MODE_ARM)
        emulator.mem_map(0x80000000, 0x01000000)
        emulator.mem_write(entry, payload)
        emulator.emu_start(entry, destination, count=3_000_000)
        if emulator.reg_read(UC_ARM_REG_PC) != destination:
            raise SystemExit(f"shim at {entry:#x} did not reach its UEFI entry point")
        if emulator.mem_read(destination, size) != firmware:
            raise SystemExit(f"shim at {entry:#x} corrupted the relocated firmware")
        print(f"Passed: entry {entry:#010x}, firmware at {destination:#010x}")


if __name__ == "__main__":
    main()
