// SPDX-License-Identifier: GPL-3.0-only
#import "WatchedSelection.inc"

int main(void) {
    @autoreleasepool {
        NSDictionary *movie = WatchedEntry(@"tt1234567", @"movie", @"Film", nil, nil);
        NSDictionary *first = WatchedEntry(@"tt2345678", @"series", @"Série", @1, @1);
        NSDictionary *second = WatchedEntry(@"tt2345678", @"series", @"Série", @1, @2);
        NSCAssert(movie && first && second, @"Represent movies and individual episodes");
        NSCAssert(!WatchedEntry(@"tt2345678", @"series", @"Série", @1, nil), @"Avoid series-wide records");
        NSCAssert(!WatchedEntry(@"", @"movie", @"Film", nil, nil), @"Reject missing identifiers");
        NSCAssert([WatchedDeletionKey(movie)[@"season"] isEqual:NSNull.null], @"Encode a movie's absent season as null");
        NSCAssert([WatchedDeletionKey(first)[@"episode"] isEqual:@1], @"Delete only the selected episode");
        NSDictionary *existing = @{WatchedEntryKey(first):first, WatchedEntryKey(movie):movie};
        NSArray *targets = @[first, second];
        NSArray *expected = @[second];
        NSCAssert([MissingWatchedEntries(targets, existing) isEqual:expected], @"Only write missing episodes");
        NSCAssert([MissingWatchedEntries(@[second, second], existing) isEqual:expected], @"Ignore duplicate episodes in metadata");
        NSCAssert(![WatchedEntryKey(movie) isEqual:WatchedEntryKey(first)], @"Distinguish movies and episodes");
    }
    return 0;
}
