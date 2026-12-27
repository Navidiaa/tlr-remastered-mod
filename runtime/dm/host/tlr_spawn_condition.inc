// Read-only native spawn condition VM, shared by field aggregation tests.
typedef struct {
    uintptr_t owner, first, end;
    unsigned budget;
    uint8_t stack[256];
    BOOL valid;
} TlrRareVm;

static int32_t tlr_rare_vm(TlrRareVm *vm, unsigned index, unsigned depth) {
    if (!vm->valid || index > 255 || depth > 63 || !vm->budget-- || vm->stack[index] ||
        vm->first + index * 8 + 8 > vm->end) { vm->valid = NO; return 0; }
    unsigned char node[8];
    if (!tlr_rare_read(vm->first + index * 8, node, 8)) { vm->valid = NO; return 0; }
    unsigned op = node[0];
    int32_t value = tlr_i32(node + 4);
    if (op == 10) return value;
    if (op == 9) {
        unsigned group = node[3];
        if (group > 15 || value < 0) { vm->valid = NO; return 0; }
        if (!(value & 0x1000)) {
            if (value > 255 || !tlr_rare_read(vm->owner + 0xb80 + group * 0x400 + value * 4, &value, 4))
                vm->valid = NO;
            return value;
        }
        if (group == 2) { vm->valid = NO; return 0; } // native group 2 invokes special stateful logic
        unsigned variable = (unsigned)value & 255, word = 0;
        if (!tlr_rare_read(vm->owner + 0x4b80 + group * 0x100 + (variable & 0xfc), &word, 4))
            vm->valid = NO;
        return (word >> (variable & 3)) & 1;
    }
    if (op < 1 || op > 8) { vm->valid = NO; return 0; }
    vm->stack[index] = 1;
    int32_t left = tlr_rare_vm(vm, node[1], depth + 1), right = tlr_rare_vm(vm, node[2], depth + 1);
    vm->stack[index] = 0;
    switch (op) {
        case 1: return left == right;
        case 2: return left != right;
        case 3: return left > right;
        case 4: return left >= right;
        case 5: return left < right;
        case 6: return left <= right;
        case 7: return left && right;
        case 8: return left || right;
    }
    vm->valid = NO; return 0;
}
static BOOL tlr_rare_condition(TlrRareRawTable table, uint32_t offset, uintptr_t owner, BOOL *valid) {
    if (offset==UINT32_MAX) return YES; // Native -1 means no condition.
    if ((offset & 0x80000007u) || table.conditions + offset + 8 > table.raw + table.bytes) {
        *valid = NO; return NO;
    }
    TlrRareVm vm = {.owner = owner, .first = table.conditions + offset,
                   .end = table.raw + table.bytes, .budget = 1024, .valid = YES};
    BOOL result = tlr_rare_vm(&vm, 0, 0) != 0;
    *valid = vm.valid;
    return result;
}
