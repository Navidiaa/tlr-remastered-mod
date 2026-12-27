// Select every encounter member at the live BR, then match exact drop configs.
static NSArray *tlr_tracking_encounter(int encounter_id, int progress, TlrTable encounters,
                                       NSDictionary *by_config, BOOL *valid, int *member_count) {
    if (member_count) *member_count = 0;
    if (!by_config.count) return @[];
    unsigned char root[48];
    if (!tlr_rare_row(encounters,encounter_id,root)) {*valid=NO;return @[];}
    int count=root[2];
    if (count!=5 && count!=10 && count!=15) {*valid=NO;return @[];}
    NSMutableOrderedSet *keys=[NSMutableOrderedSet orderedSet];
    // Each union has five slots. Count occupied slots across all unions,
    // including repeated monsters and members that do not match the tracker.
    int members = 0;
    for (int i=0;i<count;i++) {
        unsigned char row[48];
        if (!tlr_rare_row(encounters,encounter_id+i,row)) {*valid=NO;break;}
        int choice=0;
        if (row[0x25] && progress>=row[0x25] && tlr_s16(row+0x26)!=-1) choice=12;
        else if (row[0x1f] && progress>=row[0x1f] && tlr_s16(row+0x20)!=-1) choice=6;
        int config=tlr_s16(row+0x1a+choice);
        if (config >= 0) {
            ++members;
            [keys addObjectsFromArray:by_config[@(config)] ?: @[]];
        }
    }
    if (member_count && *valid) *member_count = members;
    return keys.array;
}
static void tlr_tracking_found(NSMutableDictionary *found,NSArray *keys,NSString *map,NSArray *one_time_keys) {
    for (NSString *target in keys) {
        NSString *key=[target stringByAppendingFormat:@"/%@",map];
        NSMutableDictionary *item=found[key];
        if (item) item[@"count"]=@([item[@"count"] intValue]+1);
        else found[key]=item=[@{@"target":target,@"map":map,@"count":@1} mutableCopy];
        if ([one_time_keys containsObject:target]) item[@"oneTime"]=@YES;
    }
}
