// SPDX-License-Identifier: GPL-3.0-only
#import <Foundation/Foundation.h>

static NSDictionary *WatchedEntry(NSString *identifier, NSString *type, NSString *title, id season, id episode) {
    if (!identifier.length) return nil;
    BOOL series = [type isEqual:@"series"];
    if (!series && ![type isEqual:@"movie"]) return nil;
    if (series && (![season isKindOfClass:NSNumber.class] || ![episode isKindOfClass:NSNumber.class])) return nil;
    if (series && ([season integerValue] < 0 || [episode integerValue] < 1)) return nil;
    return @{@"content_id":identifier, @"content_type":type, @"title":title ?: @"",
        @"season":series ? season : NSNull.null, @"episode":series ? episode : NSNull.null};
}

static NSString *WatchedEntryKey(NSDictionary *entry) {
    return [NSString stringWithFormat:@"%@:%@:%@:%@", entry[@"content_type"], entry[@"content_id"], entry[@"season"], entry[@"episode"]];
}

static NSDictionary *WatchedDeletionKey(NSDictionary *entry) {
    return @{@"content_id":entry[@"content_id"], @"season":entry[@"season"], @"episode":entry[@"episode"]};
}

static NSArray *MissingWatchedEntries(NSArray *targets, NSDictionary *known) {
    NSMutableArray *missing = [NSMutableArray array];
    NSMutableSet *seen = [NSMutableSet set];
    for (NSDictionary *entry in targets) {
        NSString *key = WatchedEntryKey(entry);
        if (known[key] || [seen containsObject:key]) continue;
        [seen addObject:key];
        [missing addObject:entry];
    }
    return missing;
}
