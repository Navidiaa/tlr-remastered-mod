// Called after the game builds the command and enabled-flag arrays.
.text
.p2align 2
append_test:
    ldrsw x24, [x19, #0x2b8]
    cmp w24, #5             // native panel creates five command text handles
    b.ge append_done
    cbz w24, append_done
    ldr w8, [x19, #0x2e8]
    cmp w24, w8
    b.ne append_done
    stp x24, x30, [sp, #-16]!

    // Preserve every original command's order, including a trailing trade.
    // Command IDs and row indices are distinct: custom command 4 is appended
    // at row 3 or 4 depending on the selected unit's original command count.
    mov x23, x24

    ldr w8, [x19, #0x2bc]
    add w9, w24, #1
    str w9, [x19, #0x2b8]
    cmp w24, w8
    b.lt command_allocated
    mov x0, x22
    mov w1, w24
    .word 0xdead0001        // bl command array growth
command_allocated:
    ldr x8, [x22]
    cmp x23, x24
    b.eq store_command
    ldrb w9, [x8, x23]
    strb w9, [x8, x24]
store_command:
    mov w9, #4
    strb w9, [x8, x23]

    ldr w8, [x19, #0x2ec]
    add w9, w24, #1
    str w9, [x19, #0x2e8]
    cmp w24, w8
    b.lt flag_allocated
    mov x0, x20
    mov w1, w24
    .word 0xdead0002        // bl enabled flag array growth
flag_allocated:
    ldr x8, [x20]
    cmp x23, x24
    b.eq store_flag
    ldrb w9, [x8, x23]
    strb w9, [x8, x24]
store_flag:
    mov w9, #1
    strb w9, [x8, x23]
    ldp x24, x30, [sp], #16
append_done:
    ldr w8, [x19, #0x2f0]  // original revision load
    .word 0xdead0003        // b continuation

// Render command 4 through the existing text widget and text-copy routine.
draw_test:
    cmp w8, #4
    b.eq 3f
    cmp w8, #3             // original dispatch check
    .word 0xdead0004        // b original bounds branch
3:  ldrsw x8, [x19, #0xc8]
    cmp x25, x8
    b.ge 4f
    ldr x8, [x27]
    ldr w1, [x8, x24]
    cmp w1, #1
    b.lt 4f
    sub sp, sp, #16
    adr x8, test_text
    str x8, [sp]
    mov w8, #24            // complete native text record, in bytes
    stp w8, w8, [sp, #8]
    mov x2, sp
    mov x0, x23
    .word 0xdead0005        // bl existing text setter
    add sp, sp, #16
4:  .word 0xdead0006        // b finish this row
test_text:
    .hword 0x67e5, 0x770b, 0x8f6c, 0x804c
    .zero 12
    .hword 0xe001, 0xe00b  // native text terminator

.p2align 2
class_route_panel:
    cbz x14, class_route_continue
    stp x8, x15, [sp, #-32]!
    str x0, [sp, #16]
    mov x0, x14
    mov x1, x20
    .word 0xdead0009       // retire the inline skill text handles
    ldr x0, [sp, #16]
    ldp x8, x15, [sp], #32
class_route_continue:
    cbz x15, class_route_original
    str x8, [sp, #-16]!
    mov x0, x15
    mov x1, x20
    .word 0xdead0009       // bl freestanding route painter
    mov w9, w0
    ldr x8, [sp], #16
    cbnz w9, class_route_done
class_route_original:
    cbz w8, class_route_done
    .word 0xdead0007       // b original menu draw continuation
class_route_done:
    .word 0xdead0008       // b original menu draw epilogue

.p2align 2
class_route_after_menu:
    cbnz x13, host_game_action
class_route_draw_overlays:
    cbnz x15, class_route_right_panel
    cbnz x10, class_route_right_panel
    cbnz x11, class_route_right_panel
    cbnz x12, class_route_right_panel
    .word 0xdead000a       // tail-call the original menu overlay renderer
class_route_right_panel:
    stp x19, x30, [sp, #-64]!
    stp x20, x21, [sp, #16]
    str x22, [sp, #32]
    str x23, [sp, #40]
    mov x19, x15
    mov x20, x1
    mov x21, x10
    mov x22, x12
    mov x23, x11
    .word 0xdead000d       // keep the original cursor/menu overlay
    cbz x19, rare_notice_panel
    mov x0, x19
    mov x1, x20
    .word 0xdead0009       // the right-side Class Route panel
rare_notice_panel:
    cbz x21, equip_xp_panel
    mov x0, x21
    mov x1, x20
    .word 0xdead0009       // timed field-entry notice on the same game canvas
equip_xp_panel:
    cbz x22, trade_points_panel
    mov x0, x22
    mov x1, x20
    .word 0xdead0009       // equipment's remaining XP on the native Unit Info page
trade_points_panel:
    cbz x23, native_panels_done
    mov x0, x23
    mov x1, x20
    .word 0xdead0009       // transaction totals on the game's native shop menu
native_panels_done:
    ldr x23, [sp, #40]
    ldr x22, [sp, #32]
    ldp x20, x21, [sp, #16]
    ldp x19, x30, [sp], #64
    ret

host_game_action:
    cmp x13, #4
    b.eq open_field_load
    tbnz x13, #2, travel_field_load
    tbnz x13, #0, return_to_title
    tbnz x13, #1, return_to_world
    // Host-supplied pawn and destination, validated in the same game frame.
    // Quat::Rotator preserves the current world orientation for TeleportTo.
    stp x19, x30, [sp, #-80]!
    stp x0, x1, [sp, #16]
    stp x10, x11, [sp, #32]
    stp x12, x15, [sp, #48]
    mov x19, x13
    ldr x0, [x19]
    .word 0xdead001a       // bl UGameplayStatics::IsGamePaused
    tbnz w0, #0, position_paused
    ldr w8, [x19, #24]
    cmp w8, #1
    b.eq position_saved
    ldr x8, [x19]
    ldr x8, [x8, #0x158]
    ldr q0, [x8, #0x180]
    str q0, [sp, #64]
    add x0, sp, #64
    .word 0xdead0018       // bl FQuat::Rotator
    fmov s3, s0
    fmov s4, s1
    fmov s5, s2
    ldr x0, [x19]
    ldp s0, s1, [x19, #8]
    ldr s2, [x19, #16]
    .word 0xdead0019       // bl AActor::K2_TeleportTo
    and w0, w0, #1
    add w0, w0, #1
    b position_report
position_paused:
    mov w0, #3
    b position_report
position_saved:
    mov w0, #4
position_report:
    str w0, [x19, #20]
    b host_game_action_done

return_to_world:
    stp x19, x30, [sp, #-80]!
    stp x0, x1, [sp, #16]
    stp x10, x11, [sp, #32]
    stp x12, x15, [sp, #48]
    and x19, x13, #0xfffffffffffffffc
    ldr x0, [x19, #8]
    .word 0xdead001a       // native IsGamePaused
    tbnz w0, #0, host_game_action_done
    ldr x0, [x19]
    add x1, x19, #16       // native FString for the target map or marker
    ldr w2, [x19, #32]     // native entrance ID (-1 for world-map markers)
    mov w3, #1
    mov w4, #1
    mov w5, #2
    mov w6, wzr
    mov w7, wzr
    sub sp, sp, #16       // outgoing stack arguments
    stp xzr, xzr, [sp]
    fmov s0, wzr
    mov v1.16b, v0.16b
    mov v2.16b, v0.16b
    .word 0xdead001b       // native map jump, matching the field exit action
    add sp, sp, #16
    b host_game_action_done

open_field_load:
    stp x19, x30, [sp, #-80]!
    stp x0, x1, [sp, #16]
    stp x10, x11, [sp, #32]
    stp x12, x15, [sp, #48]
    .word 0xdead001c       // adrp x19, main+0x6b69000
    ldr x19, [x19, #0x780]
    ldr x0, [x19]
    cbz x0, host_game_action_done
    .word 0xdead001d       // native menu coordinator
    cbz x0, host_game_action_done
    mov w1, #1
    .word 0xdead001e       // open the original load window
    ldr x0, [x19]
    .word 0xdead001d
    cbz x0, host_game_action_done
    mov w1, wzr
    .word 0xdead001f       // select native load-and-exit mode
    b host_game_action_done

travel_field_load:
    stp x19, x30, [sp, #-80]!
    stp x0, x1, [sp, #16]
    stp x10, x11, [sp, #32]
    stp x12, x15, [sp, #48]
    and x19, x13, #0xfffffffffffffff8
    str x19, [sp, #64]
    .word 0xdead001c       // native menu owner
    ldr x19, [x19, #0x780]
    ldr x0, [x19]
    cbz x0, host_game_action_done
    .word 0xdead001d       // native menu coordinator
    cbz x0, host_game_action_done
    mov w1, wzr
    .word 0xdead001e       // close the load window before traveling
    ldr x19, [sp, #64]
    ldrb w8, [x19, #34]
    cbnz w8, unload_current_field
    ldr x8, [x19, #8]
    mov w9, #1
    strb w9, [x8, #0xa0]
    ldrb w9, [x19, #32]
    strb w9, [x8, #0xa2]
    mov w4, wzr
    mov w5, #3            // restore the save's map and player position
    b call_field_travel
unload_current_field:
    mov w4, #1            // native field exit fade
    mov w5, #2            // normal exit, before reloading the saved state
call_field_travel:
    ldr x0, [x19]
    add x1, x19, #16       // saved map or native exit label
    mov w2, #-1
    mov w3, #1
    mov w6, wzr
    mov w7, wzr
    sub sp, sp, #16
    stp xzr, xzr, [sp]
    fmov s0, wzr
    mov v1.16b, v0.16b
    mov v2.16b, v0.16b
    .word 0xdead001b       // native map jump
    add sp, sp, #16
    str w0, [x19, #36]    // native map jump accepted
    cbz w0, host_game_action_done
    ldrb w8, [x19, #33]
    cbz w8, host_game_action_done
    // The load-mode jump bypasses the navigation BGM fade. Let the native
    // audio component finish the navigation cue before the field takes over.
    ldr x0, [x19]
    fmov s0, #0.25
    .word 0xdead0023       // fade out current map BGM
    ldr x8, [x19]
    str wzr, [x8, #0x288] // retire the city selection before destroying its view
    .word 0xdead001c
    ldr x19, [x19, #0x678]
    ldr x0, [x19]
    cbz x0, host_game_action_done
    .word 0xdead0022       // native close for city/world navigation windows
    b host_game_action_done

// Main-menu command 9 raises these flags on the current local controller
// after its confirmation and fade. Resolve the controller on the game thread.
return_to_title:
    stp x19, x30, [sp, #-80]!
    stp x0, x1, [sp, #16]
    stp x10, x11, [sp, #32]
    stp x12, x15, [sp, #48]
    .word 0xdead0015       // adrp x8, main+0x6b66000
    ldr x8, [x8, #0x3b8]
    ldr x0, [x8]
    cbz x0, host_game_action_done
    .word 0xdead0016       // bl first live local controller
    cbz x0, host_game_action_done
    mov x19, x0
    .word 0xdead0017       // bl controller class used by the native title code
    ldr x8, [x19, #0x10]
    ldrsw x9, [x0, #0x90]
    ldr w10, [x8, #0x90]
    cmp w9, w10
    b.gt host_game_action_done
    ldr x8, [x8, #0x88]
    ldr x8, [x8, x9, lsl #3]
    add x9, x0, #0x88
    cmp x8, x9
    b.ne host_game_action_done
    add x8, x19, #0x9a4
    ldr x9, [x8]
    orr x9, x9, #0xc0000000000
    str x9, [x8]
host_game_action_done:
    ldp x12, x15, [sp, #48]
    ldp x10, x11, [sp, #32]
    ldp x0, x1, [sp, #16]
    ldp x19, x30, [sp], #80
    b class_route_draw_overlays

// The native text animator can retain a record with zero keyframes after a
// menu transition. Its original tail reads keyframes[-1] while the save UI
// is being drawn. Skip that final-keyframe copy when the count is zero.
.p2align 2
text_keyframe_guard:
    tbnz w14, #31, text_keyframe_done
    add x14, x15, w14, sxtw #4
    ldr w14, [x14, #0xc]
    str w14, [x13, x8]
text_keyframe_done:
    .word 0xdead0013       // continue the native animator at main+0x26634a4

// A second native animation helper can begin with count=-1. Clamp the
// insertion index before it increments the count, so its later destructor
// does not try to remove an element from an empty vector.
.p2align 2
text_float_keyframe_clamp:
    cmp w19, #0
    csel w19, w19, wzr, ge
    .word 0xdead0014       // continue at main+0x2657ecc

.p2align 2
skill_xp_draw:
    cbz x13, skill_xp_done
    stp x0, x1, [sp, #-48]!
    stp x2, x3, [sp, #16]
    stp x8, x30, [sp, #32]
    mov x0, x13
    mov x1, x20
    .word 0xdead0009       // append the XP columns to the current skill canvas
    ldp x8, x30, [sp, #32]
    ldp x2, x3, [sp, #16]
    ldp x0, x1, [sp], #48
skill_xp_done:
    ldr x25, [x25, #0x780] // relocated original instruction
    .word 0xdead000b       // continue the skill panel

.p2align 2
chest_map_draw:
    ldr x1, [sp, #0x58]    // native map canvas
    cbz x12, 5f
    // The original epilogue already restored d8/d9.
    stp d8, d9, [sp, #-16]!
    mov x0, x12
    .word 0xdead0009
    ldp d8, d9, [sp], #16
5:  ldp d11, d10, [sp, #0x140]
    .word 0xdead000c

// Mid-function hooks preserve the complete live register set, including NZCV.
.macro hp_save
    sub sp, sp, #0x2b0
    stp x0, x1, [sp, #0]
    stp x2, x3, [sp, #16]
    stp x4, x5, [sp, #32]
    stp x6, x7, [sp, #48]
    stp x8, x9, [sp, #64]
    stp x10, x11, [sp, #80]
    stp x12, x13, [sp, #96]
    stp x14, x15, [sp, #112]
    stp x16, x17, [sp, #128]
    stp x18, x30, [sp, #144]
    stp q0, q1, [sp, #160]
    stp q2, q3, [sp, #192]
    stp q4, q5, [sp, #224]
    stp q6, q7, [sp, #256]
    stp q8, q9, [sp, #288]
    stp q10, q11, [sp, #320]
    stp q12, q13, [sp, #352]
    stp q14, q15, [sp, #384]
    stp q16, q17, [sp, #416]
    stp q18, q19, [sp, #448]
    stp q20, q21, [sp, #480]
    stp q22, q23, [sp, #512]
    stp q24, q25, [sp, #544]
    stp q26, q27, [sp, #576]
    stp q28, q29, [sp, #608]
    stp q30, q31, [sp, #640]
    mrs x9, nzcv
    str x9, [sp, #672]
.endm
.macro hp_restore
    ldr x9, [sp, #672]
    msr nzcv, x9
    ldp q0, q1, [sp, #160]
    ldp q2, q3, [sp, #192]
    ldp q4, q5, [sp, #224]
    ldp q6, q7, [sp, #256]
    ldp q8, q9, [sp, #288]
    ldp q10, q11, [sp, #320]
    ldp q12, q13, [sp, #352]
    ldp q14, q15, [sp, #384]
    ldp q16, q17, [sp, #416]
    ldp q18, q19, [sp, #448]
    ldp q20, q21, [sp, #480]
    ldp q22, q23, [sp, #512]
    ldp q24, q25, [sp, #544]
    ldp q26, q27, [sp, #576]
    ldp q28, q29, [sp, #608]
    ldp q30, q31, [sp, #640]
    ldp x0, x1, [sp, #0]
    ldp x2, x3, [sp, #16]
    ldp x4, x5, [sp, #32]
    ldp x6, x7, [sp, #48]
    ldp x8, x9, [sp, #64]
    ldp x10, x11, [sp, #80]
    ldp x12, x13, [sp, #96]
    ldp x14, x15, [sp, #112]
    ldp x16, x17, [sp, #128]
    ldp x18, x30, [sp, #144]
    add sp, sp, #0x2b0
.endm
.p2align 2
enemy_hp_card:
    cbz x11, enemy_hp_card_done
    hp_save
    mov x0, x11
    mov x1, x26
    ldr x2, [x19, #0x2a8]
    madd x2, x20, x28, x2
    mov x3, x20
    fmov s0, s8
    fmov s1, s9
    fmov s2, s10
    fmov s3, s11
    .word 0xdead000e
    hp_restore
enemy_hp_card_done:
    madd x8, x20, x28, x8
    .word 0xdead000f
.p2align 2
enemy_hp_detail:
    cbz x11, enemy_hp_detail_done
    hp_save
    mov x0, x11
    mov x1, x28
    ldr x2, [x20, #0x240]
    mov x3, #16         // Distinguish target details from all card indices.
    fmov s0, s8
    fmov s1, s9
    fmov s2, s10
    fmov s3, s11
    .word 0xdead000e
    hp_restore
enemy_hp_detail_done:
    stur x8, [x29, #-0xa0]
    .word 0xdead0010

.p2align 2
enemy_ap_detail:
    cbz x11, enemy_ap_detail_done
    hp_save
    mov x0, x11
    mov x1, x28
    ldr x2, [x20, #0x240]
    mov x3, #17
    ldp s0, s1, [x29, #-0xa0]  // Native target name origin.
    ldr s2, [x20, #0x40]
    mov w8, #0x44100000       // 576.0 layout units to the right inset.
    fmov s3, w8
    fmul s2, s2, s3
    fmov s3, wzr
    .word 0xdead000e
    hp_restore
enemy_ap_detail_done:
    ldr w8, [x8, #0xe0]
    .word 0xdead002d

// OBS 32 at 2a6cea0 supplies x9; this stub replaces the following CMP.
.p2align 2
rare_minimap_draw_hook:
    cbz x9, rare_minimap_draw_done
    hp_save
    ldr x0, [sp, #72]     // incoming x9, saved before hp_save uses it for NZCV
    mov x1, x20          // original AJyoLocationNaviMap FCanvas
    mov x2, x19          // original map actor with pan/zoom/rotation state
    .word 0xdead0011      // freestanding native minimap painter
    hp_restore
rare_minimap_draw_done:
    cmp w8, #1           // relocated original 0x7100051f
    .word 0xdead0012      // original b.lt and following icon renderer

// The rank digits have just been submitted. s8/s9 still hold their origin.
.p2align 2
battle_br_xp_draw_hook:
    .word 0xdead0024      // adrp x0, main base
    str x30, [sp, #-16]!
    mov x1, x19          // native result FCanvas
    fmov s0, s8
    fmov s1, s9
    ldr s2, [x20, #0x4c] // widget alpha
    ldr s3, [x21, #0x1ec] // rank digits' sprite alpha
    fmul s2, s2, s3
    .word 0xdead0025      // draw the BR experience on the same canvas
    ldr x30, [sp], #16
    ldr x8, [x20]        // displaced original instruction
    .word 0xdead0026

// x19 owns the localized name array. OBS 54 supplies x1, w2 and the cookie.
.p2align 2
weapon_name_copy:
    movz w9, #0x414d
    movk w9, #0x574e, lsl #16 // TLR_WEAPON_NAME_READY
    cmp x11, x9
    b.ne weapon_name_resume
    stp x0, x30, [sp, #-16]!
    mov x0, x19
    ldr w3, [x19, #0xc]
    mov w4, wzr
    .word 0xdead0028      // assign bytes to the game's TArray
    ldp x0, x30, [sp], #16
weapon_name_resume:
    ldp x20, x19, [sp, #0x30]
    .word 0xdead0029

// Draw the initialized Ancient Ruins minimap without changing its visibility byte.
.p2align 2
ancient_minimap_visibility:
    movz w9, #0x444d
    cbnz w8, ancient_minimap_visible
    movk w9, #0x434b, lsl #16
    cmp x10, x9           // OBS 55 cookie
    b.ne ancient_minimap_hidden
    hp_save
    mov x0, x11           // native field player pawn
    .word 0xdead002a      // native IsGamePaused
    and w0, w0, #1
    str x0, [sp, #64]     // restore the pause result in scratch x8
    hp_restore
    cbnz w8, ancient_minimap_hidden
ancient_minimap_visible:
    .word 0xdead002b
ancient_minimap_hidden:
    .word 0xdead002c
