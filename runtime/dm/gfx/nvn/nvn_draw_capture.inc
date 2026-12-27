// Bounded, opt-in diagnostics for the resources of one actual indexed draw.
// CPU bytes are not a GPU-timeline readback: pending/current/older GPU writes
// are recorded explicitly and must not be treated as the draw's GPU value.
// No shader/library/profile state is modified by this capture.
static void draw_resource_capture(NvProg *pr, const p_draw_idx *di) {
    static int initialized, enabled, wanted, limit, taken;
    static uint64_t first_frame;
    static size_t wanted_bytes;
    static NSString *directory;
    static const char *arm_path;
    static char fs_key[64], vs_key[64];
    if (!initialized) {
        initialized = 1;
        const char *dir = getenv("DM_NVN_DRAWCAPTURE_DIR");
        const char *count = getenv("DM_NVN_DRAWCAPTURE_INDEX_COUNT");
        if (dir && *dir && count && atoi(count) > 0) {
            directory = [NSString stringWithUTF8String:dir]; wanted = atoi(count);
            const char *n = getenv("DM_NVN_DRAWCAPTURE_MAX"); limit = n ? atoi(n) : 1; if (limit < 1) limit = 1; if (limit > 3) limit = 3;
            const char *bytes = getenv("DM_NVN_DRAWCAPTURE_BYTES"); wanted_bytes = bytes ? strtoull(bytes, NULL, 0) : 1536; if (!wanted_bytes || wanted_bytes > (1u << 20)) wanted_bytes = 1536;
            const char *from = getenv("DM_NVN_DRAWCAPTURE_FROM"); first_frame = from ? strtoull(from, NULL, 0) : 0;
            const char *f = getenv("DM_NVN_DRAWCAPTURE_FS"), *v = getenv("DM_NVN_DRAWCAPTURE_VS");
            if (f) snprintf(fs_key, sizeof fs_key, "%s", f); if (v) snprintf(vs_key, sizeof vs_key, "%s", v);
            const char *arm = getenv("DM_NVN_DRAWCAPTURE_ARM"); if (arm && *arm) arm_path = strdup(arm);
            NSError *error = nil; enabled = [[NSFileManager defaultManager] createDirectoryAtPath:directory withIntermediateDirectories:YES attributes:nil error:&error];
            MLOG("[drawcap] %s: indexed count %d, at most %d captures from frame %llu, %zu bytes of vertex texture slot 0, directory %s%s", enabled ? "enabled" : "directory unavailable", wanted, limit, (unsigned long long)first_frame, wanted_bytes, dir, error ? error.localizedDescription.UTF8String : "");
        }
    }
    if (!enabled || taken >= limit || !di || di->count != wanted) return;
    uint64_t frame = atomic_load(&g_cur_frame); if (frame < first_frame) return;
    const char *vs = pr->sh[0] ? pr->sh[0]->key : "", *fs = pr->sh[1] ? pr->sh[1]->key : "";
    if ((fs_key[0] && strncmp(fs, fs_key, strlen(fs_key))) || (vs_key[0] && strncmp(vs, vs_key, strlen(vs_key)))) return;
    if (arm_path && access(arm_path, F_OK) != 0) return; // Startup draws do not consume the bounded capture budget.
    int sequence = ++taken;
    uint64_t handle = S.tex[0][0]; int tid = (int)(handle & 0xfffff);
    NSMutableArray *textures = [NSMutableArray array], *streams = [NSMutableArray array], *attributes = [NSMutableArray array];
    tex_t texture = {0}; int valid = 0, gone = 0;
    os_unfair_lock_lock(&g_rmu);
    if (tid > 0 && tid < g_ntreg && g_treg[tid].ok) { texture = g_treg[tid].t; valid = 1; gone = g_treg[tid].gone; }
    for (int stage = 0; stage < 2; stage++) for (size_t slot = 0; slot < sizeof S.tex[stage] / sizeof S.tex[stage][0]; slot++) {
        uint64_t h = S.tex[stage][slot]; if (!h) continue; int id_ = (int)(h & 0xfffff);
        int ok = id_ > 0 && id_ < g_ntreg && g_treg[id_].ok; tex_t t = ok ? g_treg[id_].t : (tex_t){0};
        [textures addObject:@{@"stage":@(stage), @"slot":@(slot), @"handle":[NSString stringWithFormat:@"0x%llx", (unsigned long long)h], @"tid":@(id_), @"registered":@(ok), @"serial":@(t.serial), @"storage":[NSString stringWithFormat:@"0x%llx", (unsigned long long)(uintptr_t)t.mem], @"storage_size":@(t.L.size), @"width":@(t.d.width), @"height":@(t.d.height), @"format":@(t.d.format), @"target":@(t.d.target)}];
    }
    os_unfair_lock_unlock(&g_rmu);
    uint64_t address = (uint64_t)(uintptr_t)texture.mem;
    int pending = address ? pend_hits(address, wanted_bytes) : 0;
    int storage_write = address ? (g_sbw_over || sbw_hits(address, address + wanted_bytes)) : 0;
    int earlier_write = address ? gw_live(address, address + wanted_bytes) : 0;
    NSData *snapshot = nil; void *buffer = NULL; uint64_t offset = 0;
    if (valid && !gone && address && texture.L.size >= wanted_bytes && mtl_addr(address, wanted_bytes, &buffer, &offset)) {
        id<MTLBuffer> b = (__bridge id<MTLBuffer>)buffer;
        if (b.contents && offset <= b.length && wanted_bytes <= b.length - offset) snapshot = [NSData dataWithBytes:(const uint8_t *)b.contents + offset length:wanted_bytes];
    }
    for (int stream = 0; stream < S.nstream && stream < 16; stream++) {
        uint64_t addr = S.vbuf[stream].address, size = S.vbuf[stream].size;
        [streams addObject:@{@"stream":@(stream), @"stride":@(S.stream[stream].stride), @"divisor":@(S.stream[stream].divisor), @"address":[NSString stringWithFormat:@"0x%llx", (unsigned long long)addr], @"size":@(size), @"pending_writes":@(addr && size && pend_hits(addr, size))}];
    }
    for (int attribute = 0; attribute < S.nattr && attribute < 32; attribute++) [attributes addObject:@{@"attribute":@(attribute), @"format":@(S.attr[attribute].fmt), @"offset":@(S.attr[attribute].offset), @"stream":@(S.attr[attribute].stream)}];
    NSString *stem = [NSString stringWithFormat:@"F%llu_P%llu_N%d", (unsigned long long)frame, (unsigned long long)g_stat_pass, sequence];
    NSString *binary = [stem stringByAppendingString:@"_st0_slot0_cpu.bin"];
    NSError *write_error = nil; BOOL wrote = snapshot && [snapshot writeToFile:[directory stringByAppendingPathComponent:binary] options:NSDataWritingAtomic error:&write_error];
    NSDictionary *record = @{@"frame":@(frame), @"pass":@(g_stat_pass), @"sequence":@(sequence), @"submission_serial":@(g_sub_serial), @"vertex_shader":[NSString stringWithUTF8String:vs], @"fragment_shader":[NSString stringWithUTF8String:fs], @"index_count":@(di->count), @"base_vertex":@(di->base_vertex), @"instances":@(di->instances), @"base_instance":@(di->base_instance),
        @"vertex_texture_slot0":@{@"handle":[NSString stringWithFormat:@"0x%llx", (unsigned long long)handle], @"tid":@(tid), @"serial":@(texture.serial), @"registered":@(valid), @"gone":@(gone), @"storage":[NSString stringWithFormat:@"0x%llx", (unsigned long long)address], @"storage_size":@(texture.L.size), @"width":@(texture.d.width), @"format":@(texture.d.format), @"target":@(texture.d.target), @"requested_bytes":@(wanted_bytes), @"captured_bytes":@(snapshot.length), @"binary_written":@(wrote), @"binary":binary, @"pending_writes_current_submission":@(pending), @"shader_or_other_GPU_writes_current_submission":@(storage_write), @"earlier_GPU_writes_in_flight":@(earlier_write), @"unaligned_texture_buffer_shadow_possible":@((address & 15) != 0), @"CPU_snapshot_only":@YES, @"GPU_timeline_authoritative":@NO, @"warning":@"CPU bytes at encode; pending or later GPU writes may differ from values consumed by the draw"}, @"vertex_streams":streams, @"vertex_attributes":attributes, @"bound_textures":textures};
    NSData *json = [NSJSONSerialization dataWithJSONObject:record options:NSJSONWritingPrettyPrinted error:nil];
    [json writeToFile:[directory stringByAppendingPathComponent:[stem stringByAppendingString:@".json"]] atomically:YES];
    MLOG("[drawcap] F%llu pass %llu count %d vs=%s fs=%s slot0 tid=%d ser=%llu addr=%#llx bytes=%lu pending=%d shaderwrites=%d priorGPU=%d -> %s%s", (unsigned long long)frame, (unsigned long long)g_stat_pass, di->count, vs, fs, tid, (unsigned long long)texture.serial, (unsigned long long)address, (unsigned long)snapshot.length, pending, storage_write, earlier_write, stem.UTF8String, write_error ? write_error.localizedDescription.UTF8String : "");
}
