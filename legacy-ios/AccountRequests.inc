// SPDX-License-Identifier: GPL-3.0-only
#import <Foundation/Foundation.h>

typedef void (^AccountHTTPReply)(NSInteger status, id value);
typedef void (^AccountResult)(id value);

// Both request delivery and account-link changes run on the main queue.
@interface AccountRequests : NSObject
@property (copy) NSDictionary *(^read)(void);
@property (copy) NSUInteger (^connection)(void);
@property (copy) BOOL (^save)(NSDictionary *session);
@property (copy) void (^send)(NSString *path, NSDictionary *params, NSString *bearer, AccountHTTPReply reply);
@property (strong) NSMutableArray<AccountResult> *refreshWaiters;
@property NSUInteger refreshConnection;
- (void)request:(NSString *)path params:(NSDictionary *)params done:(AccountResult)done;
@end

@implementation AccountRequests
- (void)renew:(NSDictionary *)session connection:(NSUInteger)connection done:(AccountResult)done {
    if (self.refreshWaiters && self.refreshConnection == connection) {
        [self.refreshWaiters addObject:[done copy]];
        return;
    }
    NSMutableArray<AccountResult> *waiters = [NSMutableArray arrayWithObject:[done copy]];
    self.refreshWaiters = waiters;
    self.refreshConnection = connection;
    self.send(@"/auth/v1/token?grant_type=refresh_token", @{@"refresh_token":session[@"refresh_token"]}, nil,
        ^(NSInteger status, id response) {
            if (self.refreshWaiters == waiters) self.refreshWaiters = nil;
            NSDictionary *renewed = nil;
            if (connection == self.connection() && [self.read() isEqual:session] &&
                status >= 200 && status < 300 && [response isKindOfClass:NSDictionary.class]) {
                id access = response[@"access_token"];
                id refresh = response[@"refresh_token"];
                if ([access isKindOfClass:NSString.class] && [access length] &&
                    [refresh isKindOfClass:NSString.class] && [refresh length]) {
                    NSDictionary *tokens = @{@"access_token":access, @"refresh_token":refresh};
                    if (self.save(tokens)) renewed = tokens;
                }
            }
            for (AccountResult callback in waiters) callback(renewed);
        });
}

- (void)request:(NSString *)path params:(NSDictionary *)params done:(AccountResult)done {
    NSDictionary *session = self.read();
    if (!session) { done(nil); return; }
    NSUInteger connection = self.connection();
    self.send(path, params, session[@"access_token"], ^(NSInteger status, id value) {
        NSDictionary *current = self.read();
        if (connection != self.connection() || !current) { done(nil); return; }
        if (status != 401) { done(value); return; }
        AccountResult retry = ^(NSDictionary *renewed) {
            if (!renewed || connection != self.connection()) { done(nil); return; }
            self.send(path, params, renewed[@"access_token"], ^(NSInteger code, id retried) {
                done(connection == self.connection() && self.read() ? retried : nil);
            });
        };
        if ([current isEqual:session]) [self renew:session connection:connection done:retry];
        else retry(current);
    });
}
@end
