// Exact rare configurations defeated after this feature was installed. Native
// death callbacks stage candidates; only a successful victory settles them.
#include <pthread.h>
static NSArray *tlr_bestiary_catalog(void);
static pthread_mutex_t tlr_bestiary_kills_lock=PTHREAD_MUTEX_INITIALIZER;
static NSSet *tlr_bestiary_kills_confirmed;
static NSMutableSet *tlr_bestiary_kills_pending;
static BOOL tlr_bestiary_kills_active;

static NSSet *tlr_bestiary_kills_valid_configs(void) {
    static NSSet *ids;static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSMutableSet *valid=[NSMutableSet set];
        for (NSDictionary *entry in tlr_bestiary_catalog())
            for (NSDictionary *config in entry[@"configs"]) [valid addObject:config[@"id"]];
        ids=[valid copy];
    });
    return ids;
}
static BOOL tlr_bestiary_kills_contains(NSDictionary *entry) {
    BOOL found=NO;pthread_mutex_lock(&tlr_bestiary_kills_lock);
    for (NSDictionary *config in entry[@"configs"])
        if ([tlr_bestiary_kills_confirmed containsObject:config[@"id"]]) {found=YES;break;}
    pthread_mutex_unlock(&tlr_bestiary_kills_lock);return found;
}
static void tlr_bestiary_kills_begin(void) {
    pthread_mutex_lock(&tlr_bestiary_kills_lock);
    tlr_bestiary_kills_pending=[NSMutableSet set];tlr_bestiary_kills_active=YES;
    pthread_mutex_unlock(&tlr_bestiary_kills_lock);
    LOG("TLR BestiaryKills: battle began");
}
static void tlr_bestiary_kills_defeat(int config, BOOL enemy) {
    if (!enemy || ![tlr_bestiary_kills_valid_configs() containsObject:@(config)]) return;
    BOOL added=NO;pthread_mutex_lock(&tlr_bestiary_kills_lock);
    if (tlr_bestiary_kills_active && ![tlr_bestiary_kills_pending containsObject:@(config)]) {
        [tlr_bestiary_kills_pending addObject:@(config)];added=YES;
    }
    pthread_mutex_unlock(&tlr_bestiary_kills_lock);
    if (added) LOG("TLR BestiaryKills: staged rare config=%d",config);
}
static void tlr_bestiary_kills_finish(BOOL victory) {
    NSUInteger gained=0;pthread_mutex_lock(&tlr_bestiary_kills_lock);
    if (tlr_bestiary_kills_active && victory) {
        NSMutableSet *next=[tlr_bestiary_kills_confirmed mutableCopy] ?: [NSMutableSet set];
        NSUInteger before=next.count;[next unionSet:tlr_bestiary_kills_pending];
        gained=next.count-before;tlr_bestiary_kills_confirmed=[next copy];
    }
    tlr_bestiary_kills_pending=nil;tlr_bestiary_kills_active=NO;
    pthread_mutex_unlock(&tlr_bestiary_kills_lock);
    LOG("TLR BestiaryKills: settled victory=%d added=%lu",victory,(unsigned long)gained);
}
static void tlr_bestiary_kills_cancel(void) {
    pthread_mutex_lock(&tlr_bestiary_kills_lock);
    tlr_bestiary_kills_pending=nil;tlr_bestiary_kills_active=NO;
    pthread_mutex_unlock(&tlr_bestiary_kills_lock);
}
static NSData *tlr_bestiary_kills_export(void) {
    pthread_mutex_lock(&tlr_bestiary_kills_lock);
    NSArray *configs=[[tlr_bestiary_kills_confirmed allObjects] sortedArrayUsingSelector:@selector(compare:)] ?: @[];
    NSData *data=[NSJSONSerialization dataWithJSONObject:@{@"schema":@1,@"build":@"3a8d0f8ee79cf08a48e975dbcb8de5ff",@"configs":configs}
        options:0 error:NULL];
    pthread_mutex_unlock(&tlr_bestiary_kills_lock);return data;
}
static void tlr_bestiary_kills_import(NSData *data) {
    id record=data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL] : nil;
    NSArray *incoming=[record isKindOfClass:NSDictionary.class] && [record[@"schema"] isEqual:@1] &&
        [record[@"build"] isEqual:@"3a8d0f8ee79cf08a48e975dbcb8de5ff"] && [record[@"configs"] isKindOfClass:NSArray.class]
        ? record[@"configs"] : @[];
    NSMutableSet *valid=[NSMutableSet set];
    if (incoming.count<=4096) for (id candidate in incoming) {
        // JSON booleans and non-integral numbers cannot identify configurations.
        if (![candidate isKindOfClass:NSNumber.class] || CFGetTypeID((__bridge CFTypeRef)candidate)==CFBooleanGetTypeID()) continue;
        int number=[candidate intValue];
        if ([candidate doubleValue]!=(double)number) continue;
        if ([tlr_bestiary_kills_valid_configs() containsObject:@(number)]) [valid addObject:@(number)];
    }
    pthread_mutex_lock(&tlr_bestiary_kills_lock);
    tlr_bestiary_kills_confirmed=[valid copy];tlr_bestiary_kills_pending=nil;tlr_bestiary_kills_active=NO;
    pthread_mutex_unlock(&tlr_bestiary_kills_lock);
    LOG("TLR BestiaryKills: restored configs=%lu",(unsigned long)valid.count);
}
static void tlr_bestiary_kills_new_game(void) {
    tlr_bestiary_kills_import(nil);
    LOG("TLR BestiaryKills: new game cleared records");
}
