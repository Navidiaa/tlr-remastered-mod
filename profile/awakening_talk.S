.text
.p2align 2
awakening_compare:
    stp x19, x20, [sp, #-32]!
    stp x29, x30, [sp, #16]
    mov x19, x0
    ldr w20, [x0, #0xe0]
    ldp w8, w9, [x0, #0xdc]
    // Original CMP observation gate, followed by the native comparison body.
    .word 0xdead0201
    str w20, [x19, #0xe0]
    ldp x29, x30, [sp, #16]
    ldp x19, x20, [sp], #32
    ret
