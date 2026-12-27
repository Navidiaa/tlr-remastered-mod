#include "tlr_dig_map_data.h"
#include "tlr_dig_map_core.h"
#include "tlr_rare_minimap_game.h"
static TlrDigMapSwitch tlr_dig_map_state;

static NSDictionary *tlr_dig_map_resources(void) {
    static NSDictionary *resources;static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSData *data=[NSData dataWithBytes:tlr_dig_map_json length:sizeof(tlr_dig_map_json)-1];
        resources=[NSJSONSerialization JSONObjectWithData:data options:0 error:NULL][@"resources"];
    });
    return resources;
}

static NSDictionary *tlr_tracked_gather_names(uintptr_t owner, NSString *scene, NSString *resource);
static BOOL tlr_live_limited_gather_state(uintptr_t owner, int index) {
    if (!owner || index < 0 || index >= 0x926c / 4) return NO;
    uint32_t flags;
    vm_size_t size = 0;
    // A limited point must be enabled and available. Bit 4 marks consumption.
    return vm_read_overwrite(mach_task_self(), owner + 0x5b80 + index * 4,
               sizeof flags, (vm_address_t)&flags, &size) == KERN_SUCCESS &&
           size == sizeof flags && (flags & 0x19) == 0x09;
}
static NSArray *tlr_dig_map_points(NSString *map, uintptr_t states, NSString *scene, BOOL show_all) {
    if (!map.length) return @[];
    NSArray *placements = tlr_dig_map_resources()[map];
    if (!placements.count) return @[];
    NSDictionary *tracked = tlr_tracked_gather_names(states, scene, map);
    NSDictionary *snapshot = tlr_rare_map_snapshot();
    NSDictionary *active = [scene isEqual:snapshot[@"scene"]] &&
        [snapshot[@"gatherOwner"] unsignedLongLongValue] == states &&
        [snapshot[@"hudEpoch"] unsignedLongLongValue] == atomic_load(&tlr_tracking_load_epoch)
        ? snapshot[@"liveLimitedGathering"][map] : nil;
    if (!show_all && !tracked.count && !active.count) return @[];
    NSString *area = [scene componentsSeparatedByString:@"_"].firstObject;
    NSMutableArray *out=[NSMutableArray array];
    for(NSDictionary *p in placements) {
        if(area.length && ![p[@"owner"] isEqual:area])continue;
        NSNumber *index=p[@"state_index"];
        BOOL limited = [p[@"once"] boolValue];
        NSArray *position = limited ? active[@[p[@"id"], index]] : nil;
        NSOrderedSet *items = tracked[p[@"id"]][index];
        if (limited && (!position || !tlr_live_limited_gather_state(states, index.intValue))) continue;
        if (!limited && !show_all && !items.count) continue;
        NSMutableDictionary *point=[p mutableCopy];
        if (position) {
            point[@"liveLimited"] = @YES;
            point[@"x"] = position[0];
            point[@"y"] = position[1];
            point[@"z"] = position[2];
        }
        if (items.count) point[@"trackedItems"] = items.array;
        [out addObject:point];
    }
    return out;
}

static NSArray *tlr_dig_map_lines(NSDictionary *point, NSArray *items) {
    NSString *status = [point[@"once"] boolValue] ? @" !" : @"";
    NSMutableArray *lines=[NSMutableArray arrayWithObject:[NSString stringWithFormat:@"%@%@",point[@"id"],status]];
    for(NSString *item in items) {
        NSMutableString *line=[NSMutableString string];float width=0;
        for (NSUInteger i=0;i<item.length;i++) {
            unichar c=[item characterAtIndex:i];float advance=c<128 ? .55f : 1.f;
            if(width+advance>17 && line.length){[lines addObject:[line copy]];[line setString:@""];width=0;}
            [line appendFormat:@"%C",c];width+=advance;
        }
        if(line.length)[lines addObject:line];
    }
    return lines;
}

static void tlr_dig_map_rect(TlrNativeFrame *f,float x,float y,float w,float h,
                              float r,float g,float b,float a) {
    if(f->rect_count<TLR_NATIVE_RECTS)
        f->rects[f->rect_count++]=(TlrNativeRect){x,y,w,h,{r,g,b,a}};
}

static void tlr_dig_map_draw(TlrNativeFrame *frame,NSString *map,uintptr_t states,NSString *scene,
                            float center_x,float center_y,float unit,float x0,float y0,
                            float left,float top,float right,float bottom,NSArray *other_labels) {
    BOOL show_all = tlr_dig_map_state.enabled;
    NSArray *points=tlr_dig_map_points(map,states,scene,show_all);
    NSMutableArray *visible=[NSMutableArray array];
    TlrDigMapBox occupied[512];unsigned occupied_count=0;
    for(NSValue *v in other_labels) {
        CGRect rect;[v getValue:&rect size:sizeof rect];
        if(occupied_count<512) occupied[occupied_count++]=(TlrDigMapBox){rect.origin.x,rect.origin.y,rect.size.width,rect.size.height};
    }
    for(NSDictionary *point in points) {
        float x=x0+([point[@"y"] floatValue]-center_y)*unit;
        float y=y0+(center_x-[point[@"x"] floatValue])*unit;
        if(!(x>left+4 && x<right-4 && y>top+4 && y<bottom-4)) continue;
        NSArray *tracked = point[@"trackedItems"];
        NSNumber *live = point[@"liveLimited"] ?: @NO;
        NSArray *lines = tlr_dig_map_lines(point, show_all || live.boolValue ? point[@"items"] : tracked);
        [visible addObject:@{@"x":@(x),@"y":@(y),@"lines":lines,@"tracked":@(tracked.count != 0),@"live":live}];
        if(occupied_count<512) occupied[occupied_count++]=(TlrDigMapBox){x-5,y-5,10,10};
    }
    TlrDigMapBox clip={left+7,top+7,right-left-14,bottom-top-34};
    for(NSDictionary *entry in visible) {
        float x=[entry[@"x"] floatValue],y=[entry[@"y"] floatValue];
        NSArray *lines=entry[@"lines"];float width=0;
        for(NSString *line in lines) {
            float units=0;for(NSUInteger i=0;i<line.length;i++)units+=[line characterAtIndex:i]<128 ? .55f:1;
            width=fmaxf(width,units*14.f);
        }
        float height=lines.count*16.f+6;
        TlrDigMapBox box=tlr_dig_map_place(x,y,width+10,height,clip,occupied,occupied_count);
        if(occupied_count<512)occupied[occupied_count++]=box;
        float end_x=fmaxf(box.x,fminf(x,box.x+box.w));
        float end_y=fmaxf(box.y,fminf(y,box.y+box.h));
        BOOL tracked=[entry[@"tracked"] boolValue];
        BOOL live = [entry[@"live"] boolValue];
        float r = live ? TLR_LIVE_LIMITED_GATHER_R : tracked ? TLR_TRACKED_GATHER_R : .95f;
        float g = live ? TLR_LIVE_LIMITED_GATHER_G : tracked ? TLR_TRACKED_GATHER_G : .75f;
        float b = live ? TLR_LIVE_LIMITED_GATHER_B : tracked ? TLR_TRACKED_GATHER_B : .22f;
        tlr_dig_map_rect(frame,fminf(x,end_x),y,fmaxf(1,fabsf(x-end_x)),1,r,g,b,.8f);
        tlr_dig_map_rect(frame,end_x,fminf(y,end_y),1,fmaxf(1,fabsf(y-end_y)),r,g,b,.8f);
        tlr_dig_map_rect(frame,box.x,box.y,box.w,box.h,.02f,.025f,.035f,.82f);
        unsigned row=0;
        TlrInk ink = live ? TLR_RED : tracked ? TLR_PURPLE : TLR_GOLD;
        for(NSString *line in lines)tlr_frame_line(frame,box.x+5,box.y+2+16*row++,.50f,ink,line);
    }
    // Points remain on top of label plates, even on a densely packed map.
    for(NSDictionary *entry in visible) {
        float x=[entry[@"x"] floatValue],y=[entry[@"y"] floatValue];
        tlr_dig_map_rect(frame,x-5,y-5,10,10,.015f,.02f,.025f,1);
        if ([entry[@"live"] boolValue])
            tlr_dig_map_rect(frame,x-4,y-4,8,8,TLR_LIVE_LIMITED_GATHER_R,TLR_LIVE_LIMITED_GATHER_G,TLR_LIVE_LIMITED_GATHER_B,1);
        else if ([entry[@"tracked"] boolValue])
            tlr_dig_map_rect(frame,x-4,y-4,8,8,TLR_TRACKED_GATHER_R,TLR_TRACKED_GATHER_G,TLR_TRACKED_GATHER_B,1);
        else
            tlr_dig_map_rect(frame,x-3,y-3,6,6,1,.78f,.15f,1);
    }
}
