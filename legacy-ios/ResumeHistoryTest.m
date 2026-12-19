// SPDX-License-Identifier: GPL-3.0-only
#import "ResumeHistory.inc"

int main(void) {
    @autoreleasepool {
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
    }
    return 0;
}
