// SPDX-License-Identifier: GPL-3.0-only
#import <Foundation/Foundation.h>

static NSURL *PluginScriptURL(NSURL *manifestURL, NSString *filename) {
    if (!manifestURL || !filename.length) return nil;
    NSURL *absolute = [NSURL URLWithString:filename];
    if (absolute.scheme.length) return absolute;

    // Nuvio treats a leading slash as relative to the repository directory.
    NSUInteger start = 0;
    while (start < filename.length && [filename characterAtIndex:start] == '/') start++;
    if (start == filename.length) return nil;
    return [NSURL URLWithString:[filename substringFromIndex:start] relativeToURL:manifestURL].absoluteURL;
}

static NSArray *PluginArgumentsForTypes(NSArray *args, NSArray *types) {
    NSString *mediaType = args[1];
    BOOL matches = !types.count;
    BOOL episodic = NO;
    for (id type in types) {
        if (![type isKindOfClass:NSString.class]) continue;
        if ([type caseInsensitiveCompare:mediaType] == NSOrderedSame) matches = YES;
        if ([type caseInsensitiveCompare:@"series"] == NSOrderedSame) episodic = YES;
    }
    if ([mediaType isEqual:@"tv"] && episodic &&
        args[2] != NSNull.null && args[3] != NSNull.null) {
        return @[args[0], @"series", args[2], args[3]];
    }
    return matches ? args : nil;
}

static NSArray *PluginProviderOrder(NSArray<NSArray *> *repositories) {
    NSMutableArray *ordered = [NSMutableArray array];
    NSUInteger longest = 0;
    for (NSArray *providers in repositories) longest = MAX(longest, providers.count);
    for (NSUInteger index = 0; index < longest; index++) {
        for (NSArray *providers in repositories) {
            if (index < providers.count) [ordered addObject:providers[index]];
        }
    }
    return ordered;
}
