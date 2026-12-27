#include "tlr_bestiary_data.h"

static NSDictionary *tlr_bestiary_data(void) {
    static NSDictionary *catalog;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSData *data = [NSData dataWithBytesNoCopy:(void *)tlr_bestiary_json
            length:sizeof(tlr_bestiary_json) - 1 freeWhenDone:NO];
        catalog = [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL];
    });
    return catalog;
}
