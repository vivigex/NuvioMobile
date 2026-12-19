// SPDX-License-Identifier: GPL-3.0-only
#import <Foundation/Foundation.h>
#include <math.h>

static NSArray<NSDictionary *> *PlaybackSegments(NSDictionary *response) {
    NSMutableArray *segments = [NSMutableArray array];
    NSDictionary *names = @{@"recap":@"Passer le récap", @"intro":@"Passer l’intro", @"outro":@"Passer le générique"};
    for (NSString *kind in @[@"recap", @"intro", @"outro"]) {
        id value = response[kind];
        if (![value isKindOfClass:NSDictionary.class]) continue;
        id start = value[@"start_sec"];
        id end = value[@"end_sec"];
        if (![start isKindOfClass:NSNumber.class] || ![end isKindOfClass:NSNumber.class]) continue;
        double from = [start doubleValue];
        double to = [end doubleValue];
        if (!isfinite(from) || !isfinite(to) || from < 0 || to <= from) continue;
        [segments addObject:@{@"name":names[kind], @"start":@(from), @"end":@(to)}];
    }
    return segments;
}

static NSDictionary *ActivePlaybackSegment(NSArray<NSDictionary *> *segments, double time, double duration) {
    if (!isfinite(time) || !isfinite(duration) || duration <= 0) return nil;
    for (NSDictionary *segment in segments) {
        double end = [segment[@"end"] doubleValue];
        if (time >= [segment[@"start"] doubleValue] && time < end && end <= duration) return segment;
    }
    return nil;
}
