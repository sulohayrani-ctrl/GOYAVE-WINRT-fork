#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Emulate the Goyave PrePi handoff, without modeling hardware after DXE entry."""

import argparse
from pathlib import Path
from struct import unpack_from
from uuid import UUID

from unicorn import UC_ARCH_ARM, UC_HOOK_BLOCK, UC_MODE_ARM, Uc
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_SP, UC_CPU_ARM_CORTEX_A15


FW_BASE = 0x80200000
POOL = 0x80D00000
POOL_END = 0x87800000
STACK_BASE = 0x80C00000
STACK_SIZE = 0x40000
STACK_HOB = UUID("4ed4bf27-4092-42e9-807d-527b1d00c9bd").bytes_le
MODULE_HOB = UUID("f8e21975-0899-4f58-a4be-5525a9c6d77a").bytes_le


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("firmware", type=Path)
    parser.add_argument("--sm-t116", action="store_true", help="check common 512 MiB board memory map")
    parser.add_argument("--melfas-dtb", type=Path, help="validate the 1 GiB profile against its MELFAS DTB")
    args = parser.parse_args()
    if args.melfas_dtb and args.sm_t116:
        parser.error("choose either the common map or the MELFAS map")

    emu = Uc(UC_ARCH_ARM, UC_MODE_ARM)
    emu.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_A15)
    emu.mem_map(0x80000000, POOL_END - 0x80000000)
    emu.mem_map(0x9EE00000, 0x00800000)  # Framebuffer
    emu.mem_map(0x40230000, 0x1000)      # SYSCNT reads return zero
    emu.mem_map(0x12000000, 0x100000)    # GIC
    emu.mem_write(FW_BASE, args.firmware.read_bytes())

    reached = []

    def stop_at_dxe(uc, address, _size, _data):
        reached.append(address)
        uc.emu_stop()

    emu.hook_add(UC_HOOK_BLOCK, stop_at_dxe, begin=POOL, end=POOL_END - 1)
    emu.emu_start(FW_BASE, 0, count=700_000_000)
    if len(reached) != 1 or emu.reg_read(UC_ARM_REG_R0) != POOL:
        raise SystemExit("PrePi did not pass the HOB list to DXE")

    # PI HOB list: the first HOB is the handoff info table. The stack and
    # module allocation HOBs identify the live stack and DXE entry point.
    hobs = emu.mem_read(POOL, 4096)
    if unpack_from("<H", hobs)[0] != 1 or unpack_from("<2Q", hobs, 16) != (POOL_END, POOL):
        raise SystemExit("Unexpected PrePi allocation pool")
    stacks, entries, ram = [], [], []
    offset = 0
    while offset + 8 <= len(hobs):
        kind, length = unpack_from("<HH", hobs, offset)
        if kind == 0xFFFF:
            break
        if length < 8 or offset + length > len(hobs):
            raise SystemExit("Invalid PrePi HOB length")
        if kind == 3 and length >= 48 and unpack_from("<I", hobs, offset + 24)[0] == 0:
            ram.append(unpack_from("<QQ", hobs, offset + 32))
        if kind == 2 and length >= 48:
            guid, base, size, memory_type = unpack_from("<16sQQI", hobs, offset + 8)
            if guid == STACK_HOB:
                stacks.append((base, size, memory_type))
            elif guid == MODULE_HOB and length >= 72:
                entries.append(unpack_from("<Q", hobs, offset + 64)[0] & ~1)
        offset += length

    if args.sm_t116:
        if (0x89C00000, 0x15200000) not in ram:
            raise SystemExit("SM-T116 common high RAM missing from DXE handoff")
        for base, size in ram:
            end = base + size
            if not (0x80000000 <= base < end <= 0xA0000000):
                raise SystemExit(f"RAM exceeds smallest SM-T116 board: {base:#x}..{end:#x}")
            for low, high in ((0x87800000, 0x87A40000), (0x88000000, 0x89C00000), (0x9EEF4000, 0x9FB00000)):
                if base < high and end > low:
                    raise SystemExit(f"RAM overlaps reserved region at {low:#x}")
    if args.melfas_dtb:
        from subprocess import check_output

        fdt = args.melfas_dtb
        def prop(node, name):
            return check_output(["fdtget", "-tx", str(fdt), node, name], text=True).split()

        dram_base, dram_size = (int(value, 16) for value in prop("/memory", "reg"))
        assert (dram_base, dram_size) == (0x80000000, 0x40000000)
        touch = "/i2c@f536c000/mms_ts@48"
        assert prop(touch, "reg") == ["48"]
        regulator = "/regulators/vddsim2"
        assert [int(n, 16) for n in prop(regulator, "reg")] == [0x40038814, 8, 0x4003882C, 0xff00, 0, 0]
        assert int(prop(regulator, "regulator-min-microvolt")[0], 16) == 1200000
        assert int(prop(regulator, "regulator-step-microvolt")[0], 16) == 10000
        panel = "/panel/gen-panel/gen-panel-vx5b3d-WSVGA-video"
        assert [int(prop(panel, name)[0], 16) for name in (
            "gen-panel-xres", "gen-panel-yres", "gen-panel-bus-width",
        )] == [1024, 600, 24]
        assert [int(n, 16) for n in prop(touch, "gpios")[1:]] == [82, 0]
        assert [int(n, 16) for n in prop("/interrupt-controller@12001000", "reg")] == [
            0x12001000, 0x1000, 0x12002000, 0x1000,
        ]
        timer = [int(n, 16) for n in prop("/timer", "interrupts")]
        assert timer[:3] == [0, 118, 0], "SPRD AP event timer interrupt changed"
        assert (0x9FB00000, 0x20500000) in ram, "high RAM absent"
        dtb = fdt.read_bytes()
        cursor = unpack_from(">I", dtb, 16)[0]
        reserves = []
        while True:
            base, size = unpack_from(">QQ", dtb, cursor)
            if base == size == 0:
                break
            reserves.append((base, base + size))
            cursor += 16
        assert len(reserves) == 4
        assert any(a <= 0x9EEF4000 + 0x200000 and 0x9EEF4000 + 0x200000 + 1024 * 600 * 4 <= b
                   for a, b in reserves), "BGRX plane outside the display reservation"
        for base, size in ram:
            end = base + size
            assert dram_base <= base < end <= dram_base + dram_size
            assert all(end <= low or high <= base for low, high in reserves), "RAM covers a DT reservation"
        print("MELFAS device tree: RAM and BGRX plane respect all four reservations.")

    if stacks != [(STACK_BASE, STACK_SIZE, 4)]:
        raise SystemExit(f"Unexpected stack allocation HOB: {stacks}")
    if not STACK_BASE <= emu.reg_read(UC_ARM_REG_SP) <= STACK_BASE + STACK_SIZE:
        raise SystemExit("DXE entry is not using the announced stack")
    if reached[0] not in entries:
        raise SystemExit("Execution did not reach the entry point from the DXE module HOB")
    print(f"PrePi handed off to DXE at {reached[0]:#x} with the correct stack and HOB list.")


if __name__ == "__main__":
    main()
