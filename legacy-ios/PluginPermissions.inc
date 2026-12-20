// SPDX-License-Identifier: GPL-3.0-only

static NSMutableDictionary *AccountJSONQuery(NSString *account) {
    NSMutableDictionary *query = AccountQuery();
    query[(__bridge id)kSecAttrAccount] = account;
    return query;
}

static NSMutableDictionary *ReadAccountJSON(NSString *account) {
    NSMutableDictionary *query = AccountJSONQuery(account);
    query[(__bridge id)kSecReturnData] = @YES;
    CFTypeRef value = NULL;
    if (SecItemCopyMatching((__bridge CFDictionaryRef)query, &value) != errSecSuccess) return [NSMutableDictionary dictionary];
    id json = [NSJSONSerialization JSONObjectWithData:CFBridgingRelease(value) options:0 error:NULL];
    return [json isKindOfClass:NSDictionary.class] ? [json mutableCopy] : [NSMutableDictionary dictionary];
}

static BOOL WriteAccountJSON(NSString *account, NSDictionary *value) {
    NSData *data = [NSJSONSerialization dataWithJSONObject:value options:0 error:NULL];
    if (!data) return NO;
    NSMutableDictionary *query = AccountJSONQuery(account);
    NSDictionary *updated = @{(__bridge id)kSecValueData:data};
    OSStatus status = SecItemUpdate((__bridge CFDictionaryRef)query, (__bridge CFDictionaryRef)updated);
    if (status == errSecItemNotFound) {
        [query addEntriesFromDictionary:updated];
        query[(__bridge id)kSecAttrAccessible] = (__bridge id)kSecAttrAccessibleWhenUnlockedThisDeviceOnly;
        status = SecItemAdd((__bridge CFDictionaryRef)query, NULL);
    }
    return status == errSecSuccess;
}

static NSMutableDictionary *ReadPluginPermissions(void) {
    return ReadAccountJSON(@"plugin-permissions");
}

static BOOL WritePluginPermissions(NSDictionary *permissions) {
    return WriteAccountJSON(@"plugin-permissions", permissions);
}
