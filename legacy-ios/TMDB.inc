// SPDX-License-Identifier: GPL-3.0-only

static NSMutableDictionary *TMDBTokenQuery(void) {
    return [@{(__bridge id)kSecClass:(__bridge id)kSecClassGenericPassword,
        (__bridge id)kSecAttrService:@"org.nuviolegacy.tmdb",
        (__bridge id)kSecAttrAccount:@"read-access-token"} mutableCopy];
}

static NSString *TMDBToken(void) {
    NSMutableDictionary *query = TMDBTokenQuery();
    query[(__bridge id)kSecReturnData] = @YES;
    CFTypeRef value = NULL;
    if (SecItemCopyMatching((__bridge CFDictionaryRef)query, &value) != errSecSuccess) return nil;
    return [[NSString alloc] initWithData:CFBridgingRelease(value) encoding:NSUTF8StringEncoding];
}

static BOOL StoreTMDBToken(NSString *token) {
    NSData *data = [token dataUsingEncoding:NSUTF8StringEncoding];
    if (!data.length) return NO;
    NSMutableDictionary *query = TMDBTokenQuery();
    NSDictionary *updated = @{(__bridge id)kSecValueData:data};
    OSStatus status = SecItemUpdate((__bridge CFDictionaryRef)query, (__bridge CFDictionaryRef)updated);
    if (status == errSecItemNotFound) {
        [query addEntriesFromDictionary:updated];
        query[(__bridge id)kSecAttrAccessible] = (__bridge id)kSecAttrAccessibleWhenUnlockedThisDeviceOnly;
        status = SecItemAdd((__bridge CFDictionaryRef)query, NULL);
    }
    return status == errSecSuccess;
}

static void ReadTMDB(NSURL *url, NSString *token, void (^done)(NSDictionary *, NSInteger)) {
    NSMutableURLRequest *request = [NSMutableURLRequest requestWithURL:url];
    request.timeoutInterval = 10;
    [request setValue:[@"Bearer " stringByAppendingString:token] forHTTPHeaderField:@"Authorization"];
    [request setValue:@"application/json" forHTTPHeaderField:@"Accept"];
    NSURLSessionConfiguration *configuration = NSURLSessionConfiguration.ephemeralSessionConfiguration;
    configuration.URLCache = nil;
    configuration.HTTPShouldSetCookies = NO;
    NSURLSession *session = [NSURLSession sessionWithConfiguration:configuration
        delegate:[NuvioAccountSessionDelegate new] delegateQueue:nil];
    [[session dataTaskWithRequest:request completionHandler:^(NSData *data, NSURLResponse *response, NSError *error) {
        NSInteger status = [(NSHTTPURLResponse *)response statusCode];
        id json = !error && status == 200 && data.length ? [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL] : nil;
        dispatch_async(dispatch_get_main_queue(), ^{ done([json isKindOfClass:NSDictionary.class] ? json : nil, status); });
    }] resume];
    [session finishTasksAndInvalidate];
}

static void FindTMDBID(NSString *imdb, NSString *type, NSString *token, void (^done)(NSString *, NSInteger)) {
    NSURL *url = HTTPS([NSString stringWithFormat:@"https://api.themoviedb.org/3/find/%@?external_source=imdb_id", imdb]);
    ReadTMDB(url, token, ^(NSDictionary *json, NSInteger status) {
        NSString *key = [type isEqual:@"series"] ? @"tv_results" : @"movie_results";
        id match = List(json[key]).firstObject;
        id value = [match isKindOfClass:NSDictionary.class] ? match[@"id"] : nil;
        NSString *identifier = [value isKindOfClass:NSNumber.class] ? PluginTMDB(@{@"tmdbId":[value stringValue]}) : nil;
        done(identifier, status);
    });
}

static void ReadTMDBReviews(NSString *identifier, NSString *type, NSString *token, NSString *language, NSUInteger page,
    void (^done)(NSDictionary *, NSInteger)) {
    NSString *resource = [type isEqual:@"series"] ? @"tv" : @"movie";
    NSString *path = [NSString stringWithFormat:@"https://api.themoviedb.org/3/%@/%@/reviews", resource, identifier];
    NSURLComponents *url = [NSURLComponents componentsWithString:path];
    url.queryItems = @[[NSURLQueryItem queryItemWithName:@"language" value:language],
        [NSURLQueryItem queryItemWithName:@"page" value:[@(page) stringValue]]];
    ReadTMDB(url.URL, token, done);
}
