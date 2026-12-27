.text
.p2align 2
weapon_or_shield_effect:
    mov w1, w21
    ldrsh w2, [x22]
    b append_effect

.p2align 2
accessory_effect:
    ldr w1, [sp, #0x18]
    ldrsh w2, [x20]
    b append_effect

.p2align 2
remember_accessory:
    and w0, w1, #0xffff
    str w0, [sp, #0x18]       // Free word in this detail builder's stack frame.
    ret

append_effect:
    stp x8, x30, [sp, #-32]!
    stp w1, w2, [sp, #16]
    .word 0xdead5101         // Load the original localized effect into the game's array.
    ldr x0, [sp]
    ldp w1, w2, [sp, #16]
    adr x3, equipment_effect_index
    adr x4, assign_native_text
    .word 0xdead5102
    ldp x8, x30, [sp], #32
    ret

assign_native_text:
    .word 0xdead5103

.p2align 2
equipment_effect_index:
