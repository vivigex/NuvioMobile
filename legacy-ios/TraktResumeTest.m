// SPDX-License-Identifier: GPL-3.0-only
#import "TraktResume.inc"

int main(void) {
    @autoreleasepool {
        NSDictionary *entry = @{@"type":@"episode", @"progress":@25, @"paused_at":@"2026-03-01T10:00:00.000Z",
            @"show":@{@"title":@"Série", @"ids":@{@"imdb":@"tt1234567"}},
            @"episode":@{@"season":@2, @"number":@5, @"runtime":@40}};
        NSDictionary *item = TraktResumeItem(entry);
        NSCAssert([item[@"resumeID"] isEqual:@"tt1234567:2:5"], @"Resume the same episode");
        NSCAssert([item[@"resumeSeconds"] isEqual:@600], @"Convert percent into seconds");
        NSCAssert([item[@"resumeDate"] isKindOfClass:NSDate.class], @"Preserve paused time");
        NSCAssert(!TraktResumeItem(@{@"type":@"episode", @"progress":@25, @"show":entry[@"show"]}), @"No guessed episode");
        NSDictionary *history = @{@"type":@"episode", @"watched_at":@"2026-03-01T10:00:00Z",
            @"show":entry[@"show"], @"episode":entry[@"episode"]};
        NSDictionary *watched = TraktWatchedEpisode(history);
        NSCAssert([watched[@"resumeID"] isEqual:item[@"resumeID"]] && [watched[@"resumeCompleted"] boolValue] &&
            [watched[@"resumeDate"] isEqual:item[@"resumeDate"]] && [watched[@"resumeSeconds"] isEqual:@0],
            @"Trakt history records completion for the same episode without a resume offset");
        NSCAssert(!TraktWatchedEpisode(@{@"type":@"episode", @"show":entry[@"show"], @"episode":entry[@"episode"]}),
            @"Require a valid completion date");
        NSDictionary *payload = TraktStopPayload(@"tt1234567", @"series", @2, @5, 600, 2400);
        NSCAssert([payload[@"progress"] isEqual:@25] && [payload[@"episode"][@"number"] isEqual:@5], @"Write the same episode and percent");
        NSCAssert(!TraktStopPayload(@"tt1234567", @"series", nil, nil, 600, 2400), @"Do not send incomplete episode identity");
    }
    return 0;
}
