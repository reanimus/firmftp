/* SPDX-License-Identifier: GPL-3.0-only */
.syntax unified
.cpu arm946e-s
.arm
.section .text.firmftp_capture_boot_path,"ax",%progbits
.global firmftp_capture_boot_path
.type firmftp_capture_boot_path,%function
/* B9S/Luma/fastboot: r0=argc, r1=argv, low 16 bits of r2=0xBEEF.
 * Run before any TCM relocation or C-runtime initialization can destroy argv.
 * No stack, library call, MMIO or retained loader pointer. Missing/unsupported
 * arguments leave an empty path. Only readable RAM windows are accepted. */
firmftp_capture_boot_path:
    ldr r3, =firmftp_loader_path
    mov r4, #0
    strb r4, [r3]
    ldr r4, =0xffff
    and r2, r2, r4
    ldr r4, =0xbeef
    cmp r2, r4
    bxne lr
    cmp r0, #1
    bxlt lr
    cmp r0, #8
    bxgt lr
    tst r1, #3
    bxne lr
    /* Both the argv word and path must fit an accepted RAM window. */
    mov r5, #4
    mov r7, #0
1:
    ldr r4, =0x01ff8000
    cmp r1, r4
    blo 2f
    ldr r6, =0x02000000
    cmp r1, r6
    blo 5f
2:
    ldr r4, =0x08000000
    cmp r1, r4
    blo 3f
    ldr r6, =0x08100000
    cmp r1, r6
    blo 5f
3:
    ldr r4, =0x1ff80000
    cmp r1, r4
    bxlo lr
    ldr r6, =0x28000000
    cmp r1, r6
    bxhs lr
5:
    sub r6, r6, r1
    cmp r6, r5
    bxlo lr
    cmp r7, #0
    bne 6f
    ldr r1, [r1]
    mov r5, #256
    mov r7, #1
    b 1b
6:
    mov r4, #0
7:
    ldrb r2, [r1, r4]
    strb r2, [r3, r4]
    cmp r2, #0
    bxeq lr
    add r4, r4, #1
    cmp r4, #256
    blo 7b
    mov r2, #0
    strb r2, [r3] /* Reject truncation rather than select another file. */
    bx lr
.size firmftp_capture_boot_path, .-firmftp_capture_boot_path
.pool
.section .data.firmftp_loader_path,"aw",%progbits
.balign 4
.global firmftp_loader_path
firmftp_loader_path:
    .space 256, 0
