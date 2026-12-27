.text
.p2align 2
.global item_cap_display
item_cap_display:
    stp x8, x9, [sp, #-16]!
    mrs x9, nzcv
    stp x9, x10, [sp, #-16]!
    mov w2, #100
    ldr w8, [x20, #0x228]
    lsr w8, w8, #16
    sub w8, w8, #0x88
    cmp w8, #3
    b.hi 1f
    mov w2, #255
1:
    ldp x9, x10, [sp], #16
    msr nzcv, x9
    ldp x8, x9, [sp], #16
    ret
