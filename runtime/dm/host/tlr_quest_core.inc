// Manual annotations are stored inside the existing per-save, hash-bound sidecar.
#include <pthread.h>
#include "tlr_quest_data.h"
static pthread_mutex_t tlr_quest_lock=PTHREAD_MUTEX_INITIALIZER;
static NSSet *tlr_quest_manual;
static NSArray *tlr_quest_catalog(void) {
    static NSArray *entries;static dispatch_once_t once;
    dispatch_once(&once, ^{entries=[NSJSONSerialization JSONObjectWithData:
        [NSData dataWithBytes:tlr_quest_json length:sizeof(tlr_quest_json)-1] options:0 error:NULL][@"entries"];});
    return entries;
}
static NSArray *tlr_quest_export(void) {
    pthread_mutex_lock(&tlr_quest_lock);
    NSArray *a=[[tlr_quest_manual allObjects] sortedArrayUsingSelector:@selector(compare:)] ?: @[];
    pthread_mutex_unlock(&tlr_quest_lock);return a;
}
static void tlr_quest_import(id incoming) {
    NSMutableSet *valid=[NSMutableSet set];
    if ([incoming isKindOfClass:NSArray.class] && [incoming count]<=70) for (id n in incoming) {
        if (![n isKindOfClass:NSNumber.class] || CFGetTypeID((__bridge CFTypeRef)n)==CFBooleanGetTypeID()) continue;
        int v=[n intValue];if(v>=1 && v<=70 && [n doubleValue]==v) [valid addObject:@(v)];
    }
    pthread_mutex_lock(&tlr_quest_lock);tlr_quest_manual=[valid copy];pthread_mutex_unlock(&tlr_quest_lock);
}
static BOOL tlr_quest_marked(int number) {
    pthread_mutex_lock(&tlr_quest_lock);BOOL b=[tlr_quest_manual containsObject:@(number)];pthread_mutex_unlock(&tlr_quest_lock);return b;
}
static void tlr_quest_toggle(int number) {
    if(number<1 || number>70)return;
    pthread_mutex_lock(&tlr_quest_lock);
    NSMutableSet *next=[tlr_quest_manual mutableCopy] ?: [NSMutableSet set];
    if([next containsObject:@(number)])[next removeObject:@(number)];else [next addObject:@(number)];
    tlr_quest_manual=[next copy];pthread_mutex_unlock(&tlr_quest_lock);
}
