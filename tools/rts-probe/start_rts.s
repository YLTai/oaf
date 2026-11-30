/* SPDX-License-Identifier: GPL-3.0-or-later */
.syntax unified
.cpu arm7tdmi
.arm
.section .header,"ax",%progbits
.global _start
_start:
    b boot
    .space 156       @ Logo intentionally empty; OAF forces BIOS direct boot.
    .ascii "OAF RTS DEMO" @ 12 bytes
    .ascii "RTS2"   @ Game code
    .ascii "00"     @ Maker
    .byte 0x96, 0, 0
    .space 7
    .byte 0, 0, 0, 0 @ Version, checksum (build script), reserved.
    .ascii "OAFRTS-DEMO-V2!!"
    .balign 4
.section .text.boot,"ax",%progbits
boot:
    msr cpsr_c, #0xdf  @ ARM system mode, IRQ/FIQ off
    ldr sp, =0x03007d00
    bl gbaDemoMain
1:  b 1b
