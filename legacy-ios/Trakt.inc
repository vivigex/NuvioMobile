// SPDX-License-Identifier: GPL-3.0-only
#import <AuthenticationServices/AuthenticationServices.h>
#import <CommonCrypto/CommonDigest.h>

static NSString *const TraktClientStorageKey = @"NuvioTraktClientID";
static NSString *const TraktRedirectURI = @"org.nuviolegacy.player://trakt/callback";

static NSMutableDictionary *TraktQuery(void) {
    NSMutableDictionary *query = AccountQuery();
    query[(__bridge id)kSecAttrAccount] = @"trakt";
    return query;
}

static NSDictionary *ReadTraktSession(void) {
    NSMutableDictionary *query = TraktQuery();
    query[(__bridge id)kSecReturnData] = @YES;
    CFTypeRef value = NULL;
    if (SecItemCopyMatching((__bridge CFDictionaryRef)query, &value) != errSecSuccess) return nil;
    id json = [NSJSONSerialization JSONObjectWithData:CFBridgingRelease(value) options:0 error:NULL];
    return [json isKindOfClass:NSDictionary.class] ? json : nil;
}

static BOOL StoreTraktSession(id response, NSString *client, BOOL replace) {
    if (![response isKindOfClass:NSDictionary.class] || !Text(response[@"access_token"]).length ||
        !Text(response[@"refresh_token"]).length) return NO;
    NSData *data = [NSJSONSerialization dataWithJSONObject:@{
        @"access_token":response[@"access_token"], @"refresh_token":response[@"refresh_token"], @"client_id":client
    } options:0 error:NULL];
    if (!data) return NO;
    NSMutableDictionary *query = TraktQuery();
    if (replace) {
        return SecItemUpdate((__bridge CFDictionaryRef)query,
            (__bridge CFDictionaryRef)@{(__bridge id)kSecValueData:data}) == errSecSuccess;
    }
    query[(__bridge id)kSecValueData] = data;
    query[(__bridge id)kSecAttrAccessible] = (__bridge id)kSecAttrAccessibleWhenUnlockedThisDeviceOnly;
    return SecItemAdd((__bridge CFDictionaryRef)query, NULL) == errSecSuccess;
}

static NSString *TraktBase64URL(NSData *data) {
    NSString *base64 = [data base64EncodedStringWithOptions:0];
    base64 = [base64 stringByReplacingOccurrencesOfString:@"+" withString:@"-"];
    base64 = [base64 stringByReplacingOccurrencesOfString:@"/" withString:@"_"];
    return [base64 stringByReplacingOccurrencesOfString:@"=" withString:@""];
}

static NSString *TraktRandomString(void) {
    unsigned char bytes[32];
    if (SecRandomCopyBytes(kSecRandomDefault, sizeof(bytes), bytes) != errSecSuccess) return nil;
    return TraktBase64URL([NSData dataWithBytes:bytes length:sizeof(bytes)]);
}

typedef void (^TraktResponse)(NSInteger status, id value, NSHTTPURLResponse *http);

static void TraktRequest(NSString *host, NSString *path, NSString *client, NSString *bearer,
                         NSDictionary *params, TraktResponse done) {
    NSURL *url = [NSURL URLWithString:[host stringByAppendingString:path]];
    NSMutableURLRequest *request = [NSMutableURLRequest requestWithURL:url];
    request.timeoutInterval = 15;
    request.HTTPMethod = params ? @"POST" : @"GET";
    [request setValue:client forHTTPHeaderField:@"trakt-api-key"];
    [request setValue:@"2" forHTTPHeaderField:@"trakt-api-version"];
    [request setValue:@"NuvioLegacy-iPad" forHTTPHeaderField:@"User-Agent"];
    [request setValue:@"application/json" forHTTPHeaderField:@"Accept"];
    if (bearer.length) [request setValue:[@"Bearer " stringByAppendingString:bearer] forHTTPHeaderField:@"Authorization"];
    if (params) {
        [request setValue:@"application/json" forHTTPHeaderField:@"Content-Type"];
        request.HTTPBody = [NSJSONSerialization dataWithJSONObject:params options:0 error:NULL];
    }
    NSURLSession *session = [NSURLSession sessionWithConfiguration:NSURLSessionConfiguration.ephemeralSessionConfiguration
        delegate:[NuvioAccountSessionDelegate new] delegateQueue:nil];
    [[session dataTaskWithRequest:request completionHandler:^(NSData *data, NSURLResponse *response, NSError *error) {
        NSHTTPURLResponse *http = (NSHTTPURLResponse *)response;
        id value = !error && data.length ? [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL] : nil;
        dispatch_async(dispatch_get_main_queue(), ^{ done(error ? 0 : http.statusCode, value, http); });
    }] resume];
    [session finishTasksAndInvalidate];
}

static void TraktAuthorizedRequest(NSString *path, NSDictionary *params, TraktResponse done) {
    NSDictionary *session = ReadTraktSession();
    NSString *client = Text(session[@"client_id"]);
    NSString *access = Text(session[@"access_token"]);
    NSString *refresh = Text(session[@"refresh_token"]);
    if (!client.length || !access.length || !refresh.length) { done(401, nil, nil); return; }
    TraktRequest(@"https://api.trakt.tv", path, client, access, params, ^(NSInteger status, id value, NSHTTPURLResponse *http) {
        if (![ReadTraktSession() isEqual:session]) { done(401, nil, nil); return; }
        if (status != 401) { done(status, value, http); return; }
        TraktRequest(@"https://auth.trakt.tv", @"/oauth/token", client, nil,
            @{@"grant_type":@"refresh_token", @"refresh_token":refresh, @"client_id":client},
            ^(NSInteger code, id renewed, NSHTTPURLResponse *tokenResponse) {
                if (code != 200 || ![ReadTraktSession() isEqual:session] || !StoreTraktSession(renewed, client, YES)) {
                    done(401, nil, nil);
                    return;
                }
                NSDictionary *updated = ReadTraktSession();
                TraktRequest(@"https://api.trakt.tv", path, client, renewed[@"access_token"], params,
                    ^(NSInteger retried, id result, NSHTTPURLResponse *newResponse) {
                        if (![ReadTraktSession() isEqual:updated]) { done(401, nil, nil); return; }
                        done(retried, result, newResponse);
                    });
            });
    });
}
static void TraktFetch(NSString *path, TraktResponse done) {
    TraktAuthorizedRequest(path, nil, done);
}

@interface TraktLogin : NSObject
@property (strong) ASWebAuthenticationSession *session;
@property (weak) UIWindow *window;
@property (copy) BOOL (^browserCallback)(NSURL *);
- (void)start:(NSString *)client completion:(void (^)(NSString *))done;
@end

@interface TraktDeviceLink : NSObject
@property (copy) NSString *client;
@property (copy) NSString *deviceCode;
@property (strong) NSDate *deadline;
@property (strong) UIAlertController *prompt;
@property (weak) UIViewController *screen;
@property (copy) void (^finished)(NSString *);
@property NSInteger interval;
@property BOOL stopped;
- (void)start;
@end

@implementation TraktDeviceLink
- (void)finish:(NSString *)message {
    if (self.stopped) return;
    self.stopped = YES;
    void (^done)(NSString *) = self.finished;
    if (self.prompt.presentingViewController && !self.prompt.isBeingDismissed) {
        [self.prompt dismissViewControllerAnimated:YES completion:^{ done(message); }];
    } else done(message);
}
- (void)poll {
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, self.interval * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        if (self.stopped) return;
        if (self.deadline.timeIntervalSinceNow <= 0) { [self finish:@"Le code Trakt a expiré."]; return; }
        TraktRequest(@"https://auth.trakt.tv", @"/oauth/device/token", self.client, nil,
            @{@"client_id":self.client, @"code":self.deviceCode}, ^(NSInteger status, id value, NSHTTPURLResponse *http) {
                if (self.stopped) return;
                if (status == 200) {
                    BOOL saved = StoreTraktSession(value, self.client, NO);
                    [self finish:saved ? @"Compte Trakt connecté." : @"Impossible d’enregistrer la connexion Trakt."];
                } else if (status == 400 || status == 429 || status == 0 || (status >= 500 && status < 600)) {
                    if (status != 400) self.interval = MIN(self.interval + 5, 60);
                    [self poll];
                } else {
                    [self finish:status == 410 ? @"Le code Trakt a expiré." : @"L’autorisation Trakt a été refusée ou interrompue."];
                }
            });
    });
}
- (void)start {
    TraktRequest(@"https://auth.trakt.tv", @"/oauth/device/code", self.client, nil, @{@"client_id":self.client},
        ^(NSInteger status, id value, NSHTTPURLResponse *http) {
            if (self.stopped) return;
            NSDictionary *code = [value isKindOfClass:NSDictionary.class] ? value : @{};
            NSString *userCode = Text(code[@"user_code"]);
            self.deviceCode = Text(code[@"device_code"]);
            NSURL *verification = HTTPS(Text(code[@"verification_url"]));
            NSArray *hosts = @[@"auth.trakt.tv", @"trakt.tv", @"app.trakt.tv"];
            NSNumber *expires = [code[@"expires_in"] isKindOfClass:NSNumber.class] ? code[@"expires_in"] : nil;
            NSNumber *interval = [code[@"interval"] isKindOfClass:NSNumber.class] ? code[@"interval"] : nil;
            if (status != 200 || !userCode.length || !self.deviceCode.length ||
                !verification || ![hosts containsObject:verification.host.lowercaseString] ||
                expires.integerValue <= 0 || interval.integerValue <= 0 || !self.screen.view.window) {
                [self finish:@"Trakt n’a pas pu créer de code pour cet iPad."];
                return;
            }
            self.interval = MIN(interval.integerValue, 120);
            self.deadline = [NSDate dateWithTimeIntervalSinceNow:MIN(expires.integerValue, 3600)];
            NSString *message = [NSString stringWithFormat:@"Sur ton téléphone ou ton ordinateur, ouvre %@, connecte-toi puis entre ce code :\n\n%@",
                verification.absoluteString, userCode];
            self.prompt = [UIAlertController alertControllerWithTitle:@"Associer Trakt sur un autre appareil"
                message:message preferredStyle:UIAlertControllerStyleAlert];
            __weak TraktDeviceLink *weakSelf = self;
            [self.prompt addAction:[UIAlertAction actionWithTitle:@"Annuler" style:UIAlertActionStyleCancel handler:^(UIAlertAction *action) {
                [weakSelf finish:nil];
            }]];
            [self.screen presentViewController:self.prompt animated:YES completion:^{ [self poll]; }];
        });
}
@end

static __weak TraktLogin *PendingTraktBrowserLogin;

static BOOL HandleTraktBrowserURL(NSURL *url) {
    TraktLogin *login = PendingTraktBrowserLogin;
    return login.browserCallback ? login.browserCallback(url) : NO;
}

@interface TraktLogin () <ASWebAuthenticationPresentationContextProviding>
@end

@implementation TraktLogin
- (UIWindow *)presentationAnchorForWebAuthenticationSession:(ASWebAuthenticationSession *)session {
    return self.window;
}
- (void)start:(NSString *)client completion:(void (^)(NSString *))done {
    NSString *verifier = TraktRandomString();
    NSString *state = TraktRandomString();
    if (!verifier || !state) { done(@"Impossible de préparer la connexion Trakt."); return; }
    NSData *plain = [verifier dataUsingEncoding:NSASCIIStringEncoding];
    unsigned char digest[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(plain.bytes, (CC_LONG)plain.length, digest);
    NSString *challenge = TraktBase64URL([NSData dataWithBytes:digest length:sizeof(digest)]);
    NSURLComponents *url = [NSURLComponents componentsWithString:@"https://auth.trakt.tv/oauth/authorize"];
    url.queryItems = @[[NSURLQueryItem queryItemWithName:@"client_id" value:client],
        [NSURLQueryItem queryItemWithName:@"redirect_uri" value:TraktRedirectURI],
        [NSURLQueryItem queryItemWithName:@"response_type" value:@"code"],
        [NSURLQueryItem queryItemWithName:@"state" value:state],
        [NSURLQueryItem queryItemWithName:@"code_challenge" value:challenge],
        [NSURLQueryItem queryItemWithName:@"code_challenge_method" value:@"S256"]];
    __weak TraktLogin *weakSelf = self;
    NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:600];
    BOOL (^finish)(NSURL *, BOOL) = ^BOOL(NSURL *callback, BOOL external) {
        TraktLogin *login = weakSelf;
        if (!login) return NO;
        if (!callback) return NO;
        NSURLComponents *result = [NSURLComponents componentsWithURL:callback resolvingAgainstBaseURL:NO];
        if (![result.scheme isEqual:@"org.nuviolegacy.player"] || ![result.host isEqual:@"trakt"] ||
            ![result.path isEqual:@"/callback"] || result.user || result.password || result.port) return NO;
        NSMutableDictionary *parameters = [NSMutableDictionary dictionary];
        for (NSURLQueryItem *item in result.queryItems) {
            if (![@[@"code", @"state", @"error"] containsObject:item.name]) continue;
            if (parameters[item.name]) return NO;
            parameters[item.name] = item.value ?: @"";
        }
        if (![parameters[@"state"] isEqual:state]) return NO;
        if (external && PendingTraktBrowserLogin != login) return NO;
        login.browserCallback = nil;
        if (external) PendingTraktBrowserLogin = nil;
        if (deadline.timeIntervalSinceNow <= 0) { done(@"La connexion Trakt a expiré."); return YES; }
        NSString *code = Text(parameters[@"code"]);
        if (!code.length || parameters[@"error"]) { done(@"Autorisation Trakt annulée ou refusée."); return YES; }
        TraktRequest(@"https://auth.trakt.tv", @"/oauth/token", client, nil,
            @{@"grant_type":@"authorization_code", @"client_id":client, @"redirect_uri":TraktRedirectURI,
              @"code":code, @"code_verifier":verifier},
            ^(NSInteger status, id value, NSHTTPURLResponse *http) {
                BOOL ok = status == 200 && StoreTraktSession(value, client, NO);
                done(ok ? @"Compte Trakt connecté." : @"Trakt a refusé la connexion.");
            });
        return YES;
    };
    if (@available(iOS 13.0, *)) {
        // The system authentication sheet is available on recent iPadOS versions.
    } else {
        PendingTraktBrowserLogin = self;
        self.browserCallback = ^BOOL(NSURL *callback) { return finish(callback, YES); };
        [UIApplication.sharedApplication openURL:url.URL options:@{} completionHandler:^(BOOL opened) {
            if (!opened && PendingTraktBrowserLogin == weakSelf) {
                weakSelf.browserCallback = nil;
                PendingTraktBrowserLogin = nil;
                done(@"Impossible d’ouvrir Safari pour Trakt.");
            }
        }];
        return;
    }
    self.session = [[ASWebAuthenticationSession alloc] initWithURL:url.URL callbackURLScheme:@"org.nuviolegacy.player"
        completionHandler:^(NSURL *callback, NSError *error) {
            dispatch_async(dispatch_get_main_queue(), ^{
                weakSelf.session = nil;
                if (!finish(callback, NO)) done(callback ? @"Réponse de connexion Trakt invalide." : @"Connexion Trakt interrompue.");
            });
        }];
    if (@available(iOS 13.0, *)) self.session.presentationContextProvider = self;
    if (![self.session start]) {
        self.session = nil;
        done(@"Impossible d’ouvrir la connexion Trakt.");
    }
}
@end
