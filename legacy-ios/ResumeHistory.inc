// SPDX-License-Identifier: GPL-3.0-only
#import <Foundation/Foundation.h>

static NSString *ProfileStorageScope(NSDictionary *profile, NSString *accountLink) {
    id identifier = profile[@"id"];
    NSUUID *profileID = [identifier isKindOfClass:NSString.class] ? [[NSUUID alloc] initWithUUIDString:identifier] : nil;
    if (profileID) return [@"profile." stringByAppendingString:profileID.UUIDString];
    id index = profile[@"profile_index"];
    if (![index isKindOfClass:NSNumber.class] || !accountLink.length) return nil;
    return [NSString stringWithFormat:@"link.%@.%@", accountLink, index];
}

static NSString *ProfileStorageKey(NSString *key, NSString *scope) {
    return scope.length ? [NSString stringWithFormat:@"%@.%@", key, scope] : key;
}

static NSString *const PendingCloudProgressKey = @"NuvioPendingCloudProgress";

static void StorePendingProgress(NSUserDefaults *defaults, NSString *scope, NSString *identity, NSDictionary *record) {
    NSString *key = ProfileStorageKey(PendingCloudProgressKey, scope);
    NSMutableDictionary *pending = [[defaults dictionaryForKey:key] mutableCopy] ?: [NSMutableDictionary dictionary];
    pending[identity] = record;
    [defaults setObject:pending forKey:key];
}

static void AcknowledgePendingProgress(NSUserDefaults *defaults, NSString *scope, NSString *identity, NSDictionary *sent) {
    NSString *key = ProfileStorageKey(PendingCloudProgressKey, scope);
    NSMutableDictionary *pending = [[defaults dictionaryForKey:key] mutableCopy];
    if (![pending[identity] isEqual:sent]) return;
    [pending removeObjectForKey:identity];
    [defaults setObject:pending forKey:key];
}

static NSDate *ResumeDate(NSDictionary *item) {
    id date = item[@"resumeDate"];
    return [date isKindOfClass:NSDate.class] ? date : NSDate.distantPast;
}

static NSDictionary<NSString *, NSDictionary *> *LatestResumeItems(NSDictionary *local, NSArray *cloud) {
    NSMutableDictionary *latest = [NSMutableDictionary dictionary];
    for (id key in local) {
        id entry = local[key];
        if (![key isKindOfClass:NSString.class] || ![entry isKindOfClass:NSDictionary.class] ||
            ![entry[@"media"] isKindOfClass:NSDictionary.class] || ![entry[@"seconds"] isKindOfClass:NSNumber.class]) continue;
        NSMutableDictionary *item = [entry[@"media"] mutableCopy];
        item[@"resumeID"] = key;
        item[@"resumeDate"] = [entry[@"date"] isKindOfClass:NSDate.class] ? entry[@"date"] : NSDate.distantPast;
        item[@"resumeSeconds"] = entry[@"seconds"];
        item[@"resumeCompleted"] = entry[@"completed"] ?: @([entry[@"seconds"] doubleValue] == 0);
        latest[key] = item;
    }
    for (id item in cloud) {
        if (![item isKindOfClass:NSDictionary.class]) continue;
        id key = item[@"resumeID"];
        if (![key isKindOfClass:NSString.class] || ![key length] || ![item[@"resumeSeconds"] isKindOfClass:NSNumber.class]) continue;
        NSDictionary *previous = latest[key];
        if (!previous || [ResumeDate(item) compare:ResumeDate(previous)] == NSOrderedDescending) latest[key] = item;
    }
    return latest;
}

static NSArray<NSDictionary *> *VisibleResumeItems(NSDictionary<NSString *, NSDictionary *> *latest) {
    NSMutableArray *items = [NSMutableArray array];
    for (NSDictionary *item in latest.allValues) {
        if ([item[@"resumeSeconds"] doubleValue] >= 3 || [item[@"resumePercent"] doubleValue] > 0 ||
            [item[@"resumeNextEpisode"] boolValue]) [items addObject:item];
    }
    [items sortUsingComparator:^NSComparisonResult(NSDictionary *a, NSDictionary *b) {
        NSComparisonResult time = [ResumeDate(b) compare:ResumeDate(a)];
        return time != NSOrderedSame ? time : [a[@"resumeID"] compare:b[@"resumeID"]];
    }];
    return items;
}

static NSArray<NSDictionary *> *LatestSeriesActivity(NSDictionary<NSString *, NSDictionary *> *latest) {
    NSMutableDictionary *series = [NSMutableDictionary dictionary];
    for (NSDictionary *item in latest.allValues) {
        NSString *identifier = item[@"id"];
        if (![item[@"type"] isEqual:@"series"] || ![identifier isKindOfClass:NSString.class] || !identifier.length) continue;
        if (![item[@"resumeCompleted"] boolValue] && [item[@"resumeSeconds"] doubleValue] < 3 &&
            [item[@"resumePercent"] doubleValue] <= 0) continue;
        NSDictionary *previous = series[identifier];
        NSComparisonResult time = [ResumeDate(item) compare:ResumeDate(previous)];
        if (!previous || time == NSOrderedDescending ||
            (time == NSOrderedSame && [item[@"resumeID"] compare:previous[@"resumeID"]] == NSOrderedDescending)) {
            series[identifier] = item;
        }
    }
    return [series.allValues sortedArrayUsingComparator:^NSComparisonResult(NSDictionary *a, NSDictionary *b) {
        NSComparisonResult time = [ResumeDate(b) compare:ResumeDate(a)];
        return time != NSOrderedSame ? time : [a[@"resumeID"] compare:b[@"resumeID"]];
    }];
}

static NSDictionary *NextResumeEpisode(NSDictionary *completed, NSArray<NSDictionary *> *seasons) {
    NSMutableArray *ordered = [NSMutableArray array];
    for (NSDictionary *season in seasons) {
        if ([season[@"season"] integerValue] <= 0) continue;
        for (NSDictionary *episode in season[@"episodes"]) {
            if ([episode[@"episode"] isKindOfClass:NSNumber.class]) [ordered addObject:episode];
        }
    }
    [ordered sortUsingComparator:^NSComparisonResult(NSDictionary *a, NSDictionary *b) {
        NSComparisonResult season = [a[@"season"] compare:b[@"season"]];
        return season != NSOrderedSame ? season : [a[@"episode"] compare:b[@"episode"]];
    }];
    NSUInteger index = [ordered indexOfObjectPassingTest:^BOOL(NSDictionary *episode, NSUInteger idx, BOOL *stop) {
        return [episode[@"id"] isEqual:completed[@"resumeID"]];
    }];
    if (index == NSNotFound || index + 1 == ordered.count) return nil;
    NSDictionary *next = ordered[index + 1];
    return [next[@"unreleased"] boolValue] ? nil : next;
}
