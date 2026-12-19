// SPDX-License-Identifier: GPL-3.0-only
#import "PlaybackSegments.inc"

int main(void) {
    @autoreleasepool {
        NSArray *segments = PlaybackSegments(@{
            @"recap":@{@"start_sec":@0, @"end_sec":@4},
            @"intro":@{@"start_sec":@4, @"end_sec":@65},
            @"outro":@{@"start_sec":@1320, @"end_sec":@1400},
            @"post_credits":@{@"start_sec":@1400, @"end_sec":@1450}
        });
        NSCAssert(segments.count == 3, @"Expected only the supported segments");
        NSCAssert([ActivePlaybackSegment(segments, 0, 1500)[@"end"] isEqual:@4], @"Recap starts immediately");
        NSCAssert([ActivePlaybackSegment(segments, 4, 1500)[@"end"] isEqual:@65], @"Intro follows the recap");
        NSCAssert(!ActivePlaybackSegment(segments, 65, 1500), @"End is exclusive");
        NSCAssert([ActivePlaybackSegment(segments, 1320, 1500)[@"end"] isEqual:@1400], @"Skip credits without skipping past the marker");
        NSCAssert(!ActivePlaybackSegment(segments, 1322, 1350), @"Ignore segments beyond the actual duration");
        NSCAssert(!ActivePlaybackSegment(segments, 4, NAN), @"Wait for a known duration");
        NSCAssert(!PlaybackSegments(nil).count, @"A failed request has no segments");
        NSCAssert(!PlaybackSegments(@{@"recap":NSNull.null, @"intro":@{@"start_sec":@10, @"end_sec":@5},
            @"outro":@{@"start_sec":@"20", @"end_sec":@30}}).count, @"Reject malformed timestamps");
    }
    return 0;
}
