// SPDX-License-Identifier: GPL-3.0-only
#import <Foundation/Foundation.h>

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
        if ([item[@"resumeSeconds"] doubleValue] >= 3 || [item[@"resumePercent"] doubleValue] > 0) [items addObject:item];
    }
    [items sortUsingComparator:^NSComparisonResult(NSDictionary *a, NSDictionary *b) {
        NSComparisonResult time = [ResumeDate(b) compare:ResumeDate(a)];
        return time != NSOrderedSame ? time : [a[@"resumeID"] compare:b[@"resumeID"]];
    }];
    return items;
}
