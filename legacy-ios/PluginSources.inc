// SPDX-License-Identifier: GPL-3.0-only
#import "PluginRuntime.inc"

static NSString *PluginTMDB(NSDictionary *item) {
    NSString *identifier = Text(item[@"tmdbId"]);
    NSString *contentID = Text(item[@"id"]);
    if (!identifier.length && [contentID hasPrefix:@"tmdb:"]) identifier = [contentID substringFromIndex:5];
    if ([identifier rangeOfString:@"^[1-9][0-9]{0,10}$" options:NSRegularExpressionSearch].location == NSNotFound) return nil;
    return identifier;
}

static NSArray *CompatiblePluginSources(NSArray *repositories, NSArray *args) {
    NSMutableArray *sources = [NSMutableArray array];
    NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:20];
    for (NSDictionary *repo in repositories) {
        if (deadline.timeIntervalSinceNow <= 0) break;
        NSURL *manifestURL = HTTPS(repo[@"url"]);
        NSDictionary *response = PluginReadURL(manifestURL, manifestURL, MIN(4, deadline.timeIntervalSinceNow));
        if ([response[@"status"] integerValue] != 200) continue;
        NSData *data = [Text(response[@"body"]) dataUsingEncoding:NSUTF8StringEncoding];
        id manifest = data.length ? [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL] : nil;
        if (![manifest isKindOfClass:NSDictionary.class]) continue;
        for (id scraper in List(manifest[@"scrapers"])) {
            if (deadline.timeIntervalSinceNow <= 0 || sources.count >= 100) break;
            if (![scraper isKindOfClass:NSDictionary.class] || [scraper[@"enabled"] isEqual:@NO]) continue;
            NSString *filename = Text(scraper[@"filename"]);
            if (!filename.length) continue;
            NSArray *types = List(scraper[@"supportedTypes"]);
            if (types.count && ![types containsObject:args[1]] &&
                !([args[1] isEqual:@"tv"] && [types containsObject:@"series"])) continue;
            NSURL *scriptURL = [NSURL URLWithString:filename relativeToURL:manifestURL].absoluteURL;
            NSDictionary *code = PluginReadURL(scriptURL, manifestURL, MIN(4, deadline.timeIntervalSinceNow));
            if ([code[@"status"] integerValue] != 200) continue;
            NSArray *results = RunPluginScript(Text(code[@"body"]), args, Text(scraper[@"id"]), manifestURL,
                MIN(7, deadline.timeIntervalSinceNow));
            for (id stream in results) {
                if (![stream isKindOfClass:NSDictionary.class] || !HTTPS(Text(stream[@"url"])) ||
                    ([stream[@"headers"] isKindOfClass:NSDictionary.class] && [stream[@"headers"] count]) ||
                    Text(stream[@"clearKeys"]).length) continue;
                NSString *name = Text(stream[@"title"] ?: stream[@"name"]);
                NSString *provider = Text(scraper[@"name"]);
                if (!provider.length) provider = Text(repo[@"name"]);
                [sources addObject:@{@"name":name.length ? name : provider, @"detail":provider,
                    @"url":stream[@"url"], @"subtitles":List(stream[@"subtitles"]), @"action":@"play"}];
                if (sources.count >= 100) break;
            }
        }
    }
    return sources;
}
