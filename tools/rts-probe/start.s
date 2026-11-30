/* SPDX-License-Identifier: GPL-3.0-or-later */
.syntax unified
.cpu arm7tdmi
.arm
.section .header,"ax",%progbits
.global _start
_start:
    b boot
    .space 156       @ Logo intentionally empty; OAF forces BIOS direct boot.
    .ascii "OAF RTS TEST" @ 12 bytes
    .ascii "RTS1"   @ Game code
    .ascii "00"     @ Maker
    .byte 0x96, 0, 0
    .space 7
    .byte 0, 0, 0, 0 @ Version, checksum (build script), reserved.
    .ascii "OAFRTS-PROBE-V1!"
    .balign 4
.section .text.boot,"ax",%progbits
boot:
    msr cpsr_c, #0xdf  @ ARM system mode, IRQ/FIQ off
    ldr sp, =0x03007d00
    bl gbaProbeMain
1:  b 1b
