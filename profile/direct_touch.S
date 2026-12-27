.text
.p2align 2
// The previous original instruction constructed the key ID in w9.
// Only the active controller's touch observer sets the high bits.
    tbz w9, #8, original
    tbnz w9, #9, move
    .word 0xdead0401  // native action, including its availability checks
move:
    mov x0, x19
    ldr x8, [x19]
    cmp w10, #0
    cneg w1, w10, mi
    b.mi move_up
    ldr x8, [x8, #0x420]
    b apply_move
move_up:
    ldr x8, [x8, #0x428]
apply_move:
    blr x8
    .word 0xdead0402  // finish this update without activating a row
original:
    .word 0xdead0400  // original stack store for the gamepad query
    .word 0xdead0403
