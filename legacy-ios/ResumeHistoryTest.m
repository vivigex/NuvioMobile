// SPDX-License-Identifier: GPL-3.0-only
#import "ResumeHistory.inc"

int main(void) {
    @autoreleasepool {
        NSString *firstProfile = @"92a6bd6a-1248-43b0-bde2-203294fdf001";
        NSString *secondProfile = @"92a6bd6a-1248-43b0-bde2-203294fdf002";
        NSString *firstScope = ProfileStorageScope(@{@"id":firstProfile, @"profile_index":@1}, @"link-one");
        NSCAssert([firstScope isEqual:ProfileStorageScope(@{@"id":firstProfile, @"profile_index":@2}, @"link-two")],
                  @"A stable cloud profile keeps its local data when the link or index changes");
        NSCAssert(![ProfileStorageKey(@"progress", firstScope) isEqual:
            ProfileStorageKey(@"progress", ProfileStorageScope(@{@"id":secondProfile, @"profile_index":@1}, @"link-one"))],
            @"Different profiles never read each other's local progress");
        NSCAssert(![ProfileStorageScope(@{@"profile_index":@1}, @"link-one") isEqual:
            ProfileStorageScope(@{@"profile_index":@1}, @"link-two")], @"An index alone is scoped to the current account link");
        NSCAssert([ProfileStorageKey(@"progress", nil) isEqual:@"progress"], @"Keep legacy local data available to the guest");
        NSString *suite = [@"org.nuviolegacy.progress-test." stringByAppendingString:NSUUID.UUID.UUIDString];
        NSUserDefaults *defaults = [[NSUserDefaults alloc] initWithSuiteName:suite];
        NSString *pendingKey = ProfileStorageKey(PendingCloudProgressKey, firstScope);
        NSString *otherKey = ProfileStorageKey(PendingCloudProgressKey,
            ProfileStorageScope(@{@"id":secondProfile}, @"link-one"));
        NSDictionary *firstWrite = @{@"progress":@{@"position":@10000, @"last_watched":@100}, @"completed":@NO};
        NSDictionary *newerWrite = @{@"progress":@{@"position":@21000, @"last_watched":@200}, @"completed":@NO};
        StorePendingProgress(defaults, firstScope, @"episode", firstWrite);
        NSUserDefaults *reopened = [[NSUserDefaults alloc] initWithSuiteName:suite];
        NSCAssert([[reopened dictionaryForKey:pendingKey][@"episode"] isEqual:firstWrite],
                  @"A pending position retains its original timestamp when read back");
        NSCAssert(![reopened dictionaryForKey:otherKey], @"Only the matching profile can read a pending position");
        StorePendingProgress(reopened, firstScope, @"episode", newerWrite);
        AcknowledgePendingProgress(reopened, firstScope, @"episode", firstWrite);
        NSCAssert([[reopened dictionaryForKey:pendingKey][@"episode"] isEqual:newerWrite],
                  @"An older acknowledgement cannot clear a newer position");
        AcknowledgePendingProgress(reopened, firstScope, @"episode", newerWrite);
        NSCAssert([reopened dictionaryForKey:pendingKey].count == 0, @"Clear only the acknowledged position");
        [defaults removePersistentDomainForName:suite];
        NSDate *early = [NSDate dateWithTimeIntervalSince1970:100];
        NSDate *late = [NSDate dateWithTimeIntervalSince1970:200];
        NSDictionary *local = @{
            @"same":@{@"media":@{@"name":@"Local"}, @"seconds":@12, @"date":early},
            @"finished":@{@"media":@{@"name":@"Terminé ici"}, @"seconds":@0, @"date":late},
            @"remoteFinished":@{@"media":@{@"name":@"Terminé ailleurs"}, @"seconds":@35, @"date":early},
            @"old":@{@"media":@{@"name":@"Ancienne version"}, @"seconds":@25},
            @"invalid":NSNull.null
        };
        NSArray *cloud = @[
            @{@"resumeID":@"same", @"resumeSeconds":@80, @"resumeDate":late, @"name":@"Cloud"},
            @{@"resumeID":@"finished", @"resumeSeconds":@65, @"resumeDate":early},
            @{@"resumeID":@"remoteFinished", @"resumeSeconds":@0, @"resumeDate":late},
            @{@"resumeID":@"recent", @"resumeSeconds":@15, @"resumeDate":[late dateByAddingTimeInterval:10]}
        ];
        NSDictionary *latest = LatestResumeItems(local, cloud);
        NSArray *visible = VisibleResumeItems(latest);
        NSCAssert([latest[@"same"][@"resumeSeconds"] isEqual:@80], @"Prefer the newer remote position");
        NSCAssert([latest[@"finished"][@"resumeSeconds"] isEqual:@0], @"A local finish beats an older remote entry");
        NSCAssert([latest[@"remoteFinished"][@"resumeSeconds"] isEqual:@0], @"A remote finish beats an older local entry");
        NSArray *expected = @[@"recent", @"same", @"old"];
        NSCAssert([[visible valueForKey:@"resumeID"] isEqual:expected], @"Only active items newest first, including existing records");

        NSDictionary *completed = @{@"type":@"series", @"id":@"tt1", @"resumeID":@"first",
            @"resumeSeconds":@0, @"resumeCompleted":@YES, @"resumeDate":late};
        NSDictionary *playing = @{@"type":@"series", @"id":@"tt1", @"resumeID":@"second",
            @"resumeSeconds":@20, @"resumeDate":early};
        NSArray *seasons = @[
            @{@"season":@0, @"episodes":@[@{@"id":@"special", @"season":@0, @"episode":@1}]},
            @{@"season":@1, @"episodes":@[@{@"id":@"first", @"season":@1, @"episode":@1}]},
            @{@"season":@2, @"episodes":@[
                @{@"id":@"third", @"season":@2, @"episode":@2},
                @{@"id":@"second", @"season":@2, @"episode":@1, @"unreleased":@YES},
            ]},
        ];
        NSArray *activity = LatestSeriesActivity(@{@"first":completed, @"second":playing});
        NSCAssert(activity.count == 1 && [activity.firstObject isEqual:completed], @"Use the most recent episode activity");
        NSCAssert(NextResumeEpisode(completed, seasons) == nil, @"Wait for the next episode's release");
        NSDictionary *released = @{@"id":@"second", @"season":@2, @"episode":@1};
        NSArray *releasedSeasons = @[seasons[0], seasons[1], @{@"season":@2, @"episodes":@[seasons[2][@"episodes"][0], released]}];
        NSCAssert([NextResumeEpisode(completed, releasedSeasons) isEqual:released], @"Find the next numbered episode across seasons");
        NSCAssert(NextResumeEpisode(@{@"resumeID":@"missing"}, releasedSeasons) == nil, @"Require a matching episode");
        NSCAssert(NextResumeEpisode(@{@"resumeID":@"third"}, releasedSeasons) == nil, @"Hide completed series with no next episode");
        NSMutableDictionary *restarted = [playing mutableCopy];
        restarted[@"resumeDate"] = [late dateByAddingTimeInterval:5];
        NSCAssert([LatestSeriesActivity(@{@"first":completed, @"second":restarted}).firstObject isEqual:restarted],
                  @"A newer in-progress episode takes priority");
    }
    return 0;
}
