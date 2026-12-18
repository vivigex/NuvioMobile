// SPDX-License-Identifier: GPL-3.0-only
#import <Security/Security.h>

// The public client key is bundled with the app. Session data stays in Keychain.
@interface NuvioAccountSessionDelegate : NSObject <NSURLSessionTaskDelegate>
@end
@implementation NuvioAccountSessionDelegate
- (void)URLSession:(NSURLSession *)session task:(NSURLSessionTask *)task
    willPerformHTTPRedirection:(NSHTTPURLResponse *)response newRequest:(NSURLRequest *)request
    completionHandler:(void (^)(NSURLRequest *))completionHandler {
    completionHandler(nil);
}
@end

static NSMutableDictionary *AccountQuery(void) {
    return [@{(__bridge id)kSecClass:(__bridge id)kSecClassGenericPassword,
              (__bridge id)kSecAttrService:@"org.nuviolegacy.account",
              (__bridge id)kSecAttrAccount:@"official"} mutableCopy];
}

static BOOL AccountConnected(void) {
    return SecItemCopyMatching((__bridge CFDictionaryRef)AccountQuery(), NULL) == errSecSuccess;
}

static BOOL StoreSession(NSDictionary *session) {
    NSString *access = Text(session[@"access_token"]);
    NSString *refresh = Text(session[@"refresh_token"]);
    if (!access.length || !refresh.length) return NO;
    NSData *data = [NSJSONSerialization dataWithJSONObject:@{@"access_token":access, @"refresh_token":refresh}
                                                     options:0 error:NULL];
    if (!data) return NO;
    NSMutableDictionary *query = AccountQuery();
    query[(__bridge id)kSecValueData] = data;
    query[(__bridge id)kSecAttrAccessible] = (__bridge id)kSecAttrAccessibleWhenUnlockedThisDeviceOnly;
    return SecItemAdd((__bridge CFDictionaryRef)query, NULL) == errSecSuccess;
}

static NSDictionary *ReadSession(void) {
    NSMutableDictionary *query = AccountQuery();
    query[(__bridge id)kSecReturnData] = @YES;
    CFTypeRef value = NULL;
    if (SecItemCopyMatching((__bridge CFDictionaryRef)query, &value) != errSecSuccess) return nil;
    NSData *data = CFBridgingRelease(value);
    return [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL];
}

static void SendAccountRequest(NSString *path, NSDictionary *params, NSString *bearer, void (^done)(NSInteger,id)) {
    NSString *key = Text([NSBundle.mainBundle objectForInfoDictionaryKey:@"NuvioPublishableKey"]);
    NSURL *url = [NSURL URLWithString:[@"https://api.nuvio.tv" stringByAppendingString:path]];
    NSMutableURLRequest *request = [NSMutableURLRequest requestWithURL:url];
    request.timeoutInterval = 15;
    request.HTTPMethod = params ? @"POST" : @"GET";
    [request setValue:key forHTTPHeaderField:@"apikey"];
    if (bearer.length) [request setValue:[@"Bearer " stringByAppendingString:bearer] forHTTPHeaderField:@"Authorization"];
    [request setValue:@"application/json" forHTTPHeaderField:@"Content-Type"];
    if (params) request.HTTPBody = [NSJSONSerialization dataWithJSONObject:params options:0 error:NULL];
    NSURLSession *session = [NSURLSession sessionWithConfiguration:NSURLSessionConfiguration.ephemeralSessionConfiguration
        delegate:[NuvioAccountSessionDelegate new] delegateQueue:nil];
    [[session dataTaskWithRequest:request completionHandler:^(NSData *data, NSURLResponse *response, NSError *error) {
        NSInteger status = [(NSHTTPURLResponse *)response statusCode];
        id value = nil;
        if (!error && status >= 200 && status < 300) {
            value = data.length ? [NSJSONSerialization JSONObjectWithData:data options:NSJSONReadingFragmentsAllowed error:NULL] : NSNull.null;
        }
        dispatch_async(dispatch_get_main_queue(), ^{ done(status, value); });
    }] resume];
    [session finishTasksAndInvalidate];
}
static void AccountRequest(NSString *path, NSDictionary *params, void (^done)(id)) {
    SendAccountRequest(path, params, nil, ^(NSInteger status, id value) { done(value); });
}

static void SignedAccountRequest(NSString *path, NSDictionary *params, void (^done)(id)) {
    NSDictionary *session = ReadSession();
    if (!session) { done(nil); return; }
    SendAccountRequest(path, params, session[@"access_token"], ^(NSInteger status, id value) {
        if (![ReadSession() isEqual:session]) { done(nil); return; }
        if (status != 401) { done(value); return; }
        AccountRequest(@"/auth/v1/token?grant_type=refresh_token", @{@"refresh_token":session[@"refresh_token"]}, ^(id tokens) {
            if (![ReadSession() isEqual:session] || ![tokens isKindOfClass:NSDictionary.class] ||
                !Text(tokens[@"access_token"]).length || !Text(tokens[@"refresh_token"]).length) { done(nil); return; }
            NSDictionary *renewed = @{@"access_token":tokens[@"access_token"], @"refresh_token":tokens[@"refresh_token"]};
            NSData *data = [NSJSONSerialization dataWithJSONObject:renewed options:0 error:NULL];
            NSDictionary *update = @{(__bridge id)kSecValueData:data};
            if (SecItemUpdate((__bridge CFDictionaryRef)AccountQuery(), (__bridge CFDictionaryRef)update) != errSecSuccess) {
                done(nil); return;
            }
            SendAccountRequest(path, params, renewed[@"access_token"], ^(NSInteger code, id retried) {
                done([ReadSession() isEqual:renewed] ? retried : nil);
            });
        });
    });
}
static void ProfileRequest(NSString *rpc, NSDictionary *params, void (^done)(id)) {
    SignedAccountRequest([@"/rest/v1/rpc/" stringByAppendingString:rpc], params, done);
}

@interface DeviceLink : NSObject
@property (copy) NSString *nonce;
@property (copy) NSString *device;
@property NSInteger interval;
@property NSInteger attempts;
@property BOOL cancelled;
@property (weak) UIViewController *screen;
@property (strong) UIAlertController *prompt;
@property (copy) void (^finished)(NSString *);
@end
@implementation DeviceLink
- (void)finish:(NSString *)message {
    if (self.cancelled) return;
    self.cancelled = YES;
    if (self.prompt.presentingViewController) {
        [self.prompt dismissViewControllerAnimated:YES completion:^{ self.finished(message); }];
    } else self.finished(message);
}
- (void)poll {
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, self.interval * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        if (self.cancelled) return;
        if (++self.attempts > 120) { [self finish:@"Le code a expiré."]; return; }
        AccountRequest(@"/rest/v1/rpc/poll_tv_login_session", @{@"p_code":self.device, @"p_device_nonce":self.nonce}, ^(id result) {
            if (self.cancelled) return;
            id row = List(result).firstObject;
            NSString *status = [row isKindOfClass:NSDictionary.class] ? Text(row[@"status"]) : @"";
            if ([status isEqual:@"pending"]) { [self poll]; return; }
            if (![status isEqual:@"approved"]) { [self finish:@"Association interrompue. Réessaie depuis les paramètres."]; return; }
            AccountRequest(@"/functions/v1/tv-logins-exchange", @{@"code":self.device, @"device_nonce":self.nonce}, ^(id tokens) {
                if (self.cancelled) return;
                BOOL ok = [tokens isKindOfClass:NSDictionary.class] && StoreSession(tokens);
                [self finish:ok ? @"Compte Nuvio associé." : @"Impossible de terminer l’association."];
            });
        });
    });
}
- (void)start {
    self.nonce = NSUUID.UUID.UUIDString;
    AccountRequest(@"/rest/v1/rpc/start_device_login_session",
        @{@"p_device_nonce":self.nonce, @"p_redirect_base_url":@"https://nuvio.tv/link",
          @"p_device_name":@"Nuvio pour iPad", @"p_device_type":@"mobile"}, ^(id result) {
        if (self.cancelled) return;
        id row = List(result).firstObject;
        if (![row isKindOfClass:NSDictionary.class] || !Text(row[@"device_code"]).length || !Text(row[@"user_code"]).length) {
            [self finish:@"Le serveur Nuvio n’a pas pu créer de code."]; return;
        }
        self.device = row[@"device_code"];
        self.interval = [row[@"poll_interval_seconds"] respondsToSelector:@selector(integerValue)] ?
            MAX(2, MIN(10, [row[@"poll_interval_seconds"] integerValue])) : 3;
        NSString *message = [NSString stringWithFormat:@"Sur ton téléphone ou ton ordinateur, ouvre nuvio.tv/link et saisis le code %@.", row[@"user_code"]];
        self.prompt = [UIAlertController alertControllerWithTitle:@"Associer cet iPad" message:message preferredStyle:UIAlertControllerStyleAlert];
        __weak DeviceLink *weakSelf = self;
        [self.prompt addAction:[UIAlertAction actionWithTitle:@"Annuler" style:UIAlertActionStyleCancel handler:^(UIAlertAction *action) {
            weakSelf.cancelled = YES;
        }]];
        [self.screen presentViewController:self.prompt animated:YES completion:^{ [self poll]; }];
    });
}
@end
