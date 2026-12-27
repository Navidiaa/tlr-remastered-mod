.text
.p2align 2
scale_menu_append:
    stp x22, x23, [sp, #-48]!
    stp x24, x25, [sp, #16]
    str x30, [sp, #32]
    ldrsw x23, [x19, #0x2b8]
    cmp w23, #2
    b.lt 9f
    cmp w23, #12
    b.gt 9f
    ldr w8, [x19, #0x2e0]
    cmp w8, w23
    b.ne 9f
    ldr x8, [x19, #0x2b0]
    sub x24, x23, #1
    ldrb w9, [x8, x24]
    cmp w9, #9
    b.ne 9f
    sub x10, x24, #1
    ldrb w9, [x8, x10]
    cmp w9, #14
    b.eq 9f
    cmp w9, #8
    csel x24, x10, x24, eq
    cbz x24, 0f
    sub x10, x24, #1
    ldrb w9, [x8, x10]
    cmp w9, #14
    b.eq 9f
0:  // Preserve the native Save and Return to Title flags, including disabled Save.
    ldr x8, [x19, #0x2d8]
    sub x10, x23, #1
    ldrb w25, [x8, x24]
    ldrb w9, [x8, x10]
    orr w25, w25, w9, lsl #8
    ldr w8, [x19, #0x2bc]
    add w9, w23, #5
    str w9, [x19, #0x2b8]
    add w1, w23, #4
    cmp w1, w8
    b.lt 1f
    add x0, x19, #0x2b0
    .word 0xdead0101
1:  ldr x8, [x19, #0x2b0]
    add x8, x8, x24
    mov w9, #10
    strb w9, [x8]
    mov w9, #12
    strb w9, [x8, #1]
    mov w9, #13
    strb w9, [x8, #2]
    mov w9, #11
    strb w9, [x8, #3]
    mov w9, #14
    strb w9, [x8, #4]
    sub x10, x23, #1
    cmp x24, x10
    b.eq 3f
    mov w9, #8
    strb w9, [x8, #5]
3:  ldr x8, [x19, #0x2b0]
    add x10, x23, #4
    mov w9, #9
    strb w9, [x8, x10]
    ldr w8, [x19, #0x2e4]
    add w9, w23, #5
    str w9, [x19, #0x2e0]
    add w1, w23, #4
    cmp w1, w8
    b.lt 2f
    add x0, x19, #0x2d8
    .word 0xdead0102
2:  ldr x8, [x19, #0x2d8]
    add x9, x8, x24
    mov w10, #1
    strb w10, [x9]
    strb w10, [x9, #1]
    strb w10, [x9, #2]
    strb w10, [x9, #3]
    strb w10, [x9, #4]
    strb w25, [x9, #5]
    add x10, x23, #4
    lsr w25, w25, #8
    strb w25, [x8, x10]
9:  ldr x30, [sp, #32]
    ldp x24, x25, [sp, #16]
    ldp x22, x23, [sp], #48
    str wzr, [x19, #0x2e8]
    .word 0xdead0103

// The original loop stores each Y before advancing the shared row position.
// Add four native units after each of the first four custom commands.
scale_menu_row_gap:
    fadd s15, s10, s15
    ldr x8, [x19, #0x228]
    ldr w8, [x8, x23, lsl #2]
    sub w8, w8, #10
    cmp w8, #4
    b.hi 4f
    cmp w8, #4      // command 14 is the last custom row
    b.eq 4f
    fmov s0, #4.0
    fadd s15, s15, s0
4:  .word 0xdead0104
