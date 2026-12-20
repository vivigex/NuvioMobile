// SPDX-License-Identifier: GPL-3.0-only
#import "AccountRequests.inc"

int main(void) {
    @autoreleasepool {
        __block NSDictionary *session = @{@"access_token":@"old", @"refresh_token":@"refresh"};
        __block NSUInteger connection = 1;
        NSMutableArray<AccountHTTPReply> *replies = [NSMutableArray array];
        NSMutableArray *bearers = [NSMutableArray array];
        NSMutableArray *results = [NSMutableArray array];
        AccountRequests *requests = [AccountRequests new];
        requests.read = ^{ return session; };
        requests.connection = ^{ return connection; };
        requests.save = ^BOOL(NSDictionary *renewed) { session = renewed; return YES; };
        requests.send = ^(NSString *path, NSDictionary *params, NSString *bearer, AccountHTTPReply reply) {
            [replies addObject:[reply copy]];
            [bearers addObject:bearer ?: path];
        };
        void (^reply)(NSUInteger, NSInteger, id) = ^(NSUInteger index, NSInteger status, id value) {
            AccountHTTPReply complete = replies[index];
            replies[index] = ^(NSInteger ignored, id unused) {};
            complete(status, value);
        };
        void (^done)(id) = ^(id result) { [results addObject:result ?: NSNull.null]; };
        [requests request:@"/first" params:nil done:done];
        [requests request:@"/second" params:nil done:done];
        [requests request:@"/late" params:nil done:done];
        [requests request:@"/success" params:nil done:done];
        reply(0, 401, nil);
        reply(1, 401, nil);
        NSCAssert(replies.count == 5, @"Simultaneous 401s share one refresh");
        reply(4, 200, @{@"access_token":@"new", @"refresh_token":@"renewed"});
        reply(2, 401, nil);
        reply(3, 200, @"success during refresh");
        NSArray *expectedBearers = @[@"new", @"new", @"new"];
        NSCAssert(replies.count == 8 && [[bearers subarrayWithRange:NSMakeRange(5, 3)] isEqual:expectedBearers],
                  @"Queued and late unauthorized responses use the replacement token");
        reply(5, 200, @"first");
        reply(6, 401, nil);
        reply(7, 200, @"late");
        NSCAssert(replies.count == 8, @"A retried request never triggers another refresh");
        NSArray *expectedResults = @[@"success during refresh", @"first", NSNull.null, @"late"];
        NSCAssert([results isEqual:expectedResults], @"Every request completes once");

        [requests request:@"/expired" params:nil done:done];
        reply(8, 401, nil);
        connection++;
        session = @{@"access_token":@"other", @"refresh_token":@"other-refresh"};
        reply(9, 200, @{@"access_token":@"old-account", @"refresh_token":@"old-account-refresh"});
        NSCAssert([session[@"access_token"] isEqual:@"other"] && results.lastObject == NSNull.null && replies.count == 10,
                  @"An old refresh cannot overwrite the session after switching accounts");

        [requests request:@"/retry-before-disconnect" params:nil done:done];
        reply(10, 401, nil);
        reply(11, 200, @{@"access_token":@"other-new", @"refresh_token":@"other-renewed"});
        connection++;
        session = nil;
        reply(12, 200, @"result from disconnected account");
        NSCAssert(results.lastObject == NSNull.null && replies.count == 13,
                  @"A retried request cannot deliver its result after disconnect");
    }
    return 0;
}
