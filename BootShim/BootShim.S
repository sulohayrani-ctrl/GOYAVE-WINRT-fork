/*
 * SC8830 firmware relocation shim, adapted from vizPilot/edk2-goyavewifi.
 * See Source.txt for the original references.
 */
.syntax unified
.arm
.text
.global _start
_start:
    adr     r0, _Payload
    ldr     r1, UefiBase
    cmp     r0, r1
    beq     _Entry
    ldr     r2, UefiSize

    /* If the destination overlaps the source from above, copy backwards. */
    blo     _CheckOverlap
_CopyForward:
    ldr     r3, [r0], #4
    str     r3, [r1], #4
    subs    r2, r2, #4
    bne     _CopyForward
    b       _Entry

_CheckOverlap:
    add     r3, r0, r2
    cmp     r1, r3
    bhs     _CopyForward
    add     r0, r0, r2
    add     r1, r1, r2
_CopyBackward:
    ldr     r3, [r0, #-4]!
    str     r3, [r1, #-4]!
    subs    r2, r2, #4
    bne     _CopyBackward

_Entry:
    ldr     r5, UefiBase
    bx      r5

UefiBase:
    .word UEFI_BASE
UefiSize:
    .word UEFI_SIZE

    .balign 16
_Payload:
