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

static void FindTMDBID(NSString *imdb, NSString *type, NSString *token, void (^done)(NSString *, NSInteger)) {
    NSURL *url = HTTPS([NSString stringWithFormat:@"https://api.themoviedb.org/3/find/%@?external_source=imdb_id", imdb]);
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
        NSString *identifier = nil;
        if (!error && status == 200 && data.length) {
            id json = [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL];
            NSString *key = [type isEqual:@"series"] ? @"tv_results" : @"movie_results";
            id match = [json isKindOfClass:NSDictionary.class] ? List(json[key]).firstObject : nil;
            id value = [match isKindOfClass:NSDictionary.class] ? match[@"id"] : nil;
            if ([value isKindOfClass:NSNumber.class]) identifier = PluginTMDB(@{@"tmdbId":[value stringValue]});
        }
        dispatch_async(dispatch_get_main_queue(), ^{ done(identifier, status); });
    }] resume];
    [session finishTasksAndInvalidate];
}
