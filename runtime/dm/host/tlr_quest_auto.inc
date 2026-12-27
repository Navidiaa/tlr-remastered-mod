// Native quest journal status rules, Switch 1.0.1 only. Read-only: never write
// story flags, persist automatic checks, or promote expired tasks to completed.
#include "tlr_quest_auto_data.h"

static BOOL tlr_quest_auto_value(uintptr_t state, int field, int *value) {
    // The shipped quest-log rows use only Quest Int03 and Quest Bool03.
    // Decode the exact decimal selector used by native main+0x286B2A0.
    BOOL boolean = field >= 100000;
    int selector = boolean ? field - 100000 : field;
    int type = selector / 1000, index = selector % 1000;
    if (!state || type != 3 || index < 0 || index >= 256) return NO;
    uint32_t raw = 0;
    uintptr_t address = boolean ? state + 0x4b80 + 4 * (type * 64 + (index >> 2)) :
                                 state + 0xb80 + 4 * (type * 256 + index);
    if (!tlr_rare_read(address, &raw, sizeof raw)) return NO;
    *value = boolean ? !!(raw & (1u << (index & 3))) : (int32_t)raw;
    return YES;
}

static BOOL tlr_quest_auto_rule_completed(uintptr_t state, const TlrQuestRule *rule) {
    int value, gate;
    if (!tlr_quest_auto_value(state, rule->variable, &value)) return NO;
    if (rule->condition_variable &&
        (!tlr_quest_auto_value(state, rule->condition_variable, &gate) ||
         gate != rule->condition_value)) return NO;
    if (rule->gate_variable &&
        (!tlr_quest_auto_value(state, rule->gate_variable, &gate) ||
         gate != rule->gate_value)) return NO;
    // main+0x2BE4B90 searches journal phases in descending column order.
    // Status 2 is native COMPLETED; status 3 is failed/expired and is excluded.
    for (int i = 9; i >= 0; --i) {
        const TlrQuestStage *stage = &rule->stages[i];
        if (stage->threshold && value >= stage->threshold)
            return stage->status == 2;
    }
    return NO;
}

static BOOL tlr_quest_auto_completed(TlrNativeFrame *frame, unsigned number) {
    if (!frame || !frame->main_base || number < 1 || number > 70 ||
        strcmp(dm_main_build(), "3a8d0f8ee79cf08a48e975dbcb8de5ff")) return NO;
    uintptr_t slot = tlr_rare_ptr(frame->main_base + 0x6b69100);
    uintptr_t state = slot ? tlr_rare_ptr(slot) : 0;
    if (!state) return NO;
    // Source 52/53/54 are phases of one native journal task. Its verified
    // COMPLETED state proves all three phases complete; earlier individual
    // milestones remain manual until their event writes are independently read.
    for (unsigned i = 0; i < sizeof(tlr_quest_rules) / sizeof(*tlr_quest_rules); ++i)
        if (tlr_quest_rules[i].number == number &&
            tlr_quest_auto_rule_completed(state, &tlr_quest_rules[i])) return YES;
    return NO;
}
