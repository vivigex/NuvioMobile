// SPDX-License-Identifier: GPL-3.0-only
#import "PluginRuntime.inc"
#import "PluginCompatibility.inc"

static NSString *PluginTMDB(NSDictionary *item) {
    NSString *identifier = Text(item[@"tmdbId"]);
    NSString *contentID = Text(item[@"id"]);
    if (!identifier.length && [contentID hasPrefix:@"tmdb:"]) identifier = [contentID substringFromIndex:5];
    if ([identifier rangeOfString:@"^[1-9][0-9]{0,10}$" options:NSRegularExpressionSearch].location == NSNotFound) return nil;
    return identifier;
}

static NSArray *PluginProviderRows(NSDictionary *job, NSDate *deadline, NSSet *allowedHosts,
    NSMutableOrderedSet *requestedHosts, NSMutableOrderedSet *reasons) {
    NSDictionary *repo = job[@"repo"];
    NSDictionary *scraper = job[@"scraper"];
    NSURL *manifestURL = job[@"manifestURL"];
    NSURL *scriptURL = PluginScriptURL(manifestURL, Text(scraper[@"filename"]));
    if (scriptURL && !PluginMayRequestURL(scriptURL, manifestURL, allowedHosts, requestedHosts)) {
        [reasons addObject:@"script hébergé sur un autre domaine"];
        return @[];
    }
    NSDictionary *code = PluginReadURL(scriptURL, scriptURL, MIN(4, deadline.timeIntervalSinceNow));
    if ([code[@"status"] integerValue] != 200) {
        [reasons addObject:@"script inaccessible"];
        return @[];
    }
    NSTimeInterval remaining = MIN(7, deadline.timeIntervalSinceNow);
    if (remaining <= 0) return @[];
    BOOL blockedOrigin = NO;
    NSArray *results = RunPluginScript(Text(code[@"body"]), job[@"args"], Text(scraper[@"id"]), manifestURL,
        remaining, allowedHosts, requestedHosts, &blockedOrigin);
    if (blockedOrigin) [reasons addObject:@"requête vers un autre domaine bloquée"];
    else if (!results) [reasons addObject:@"script non exécuté ou résultat invalide"];

    NSMutableArray *rows = [NSMutableArray array];
    NSString *provider = Text(scraper[@"name"]);
    if (!provider.length) provider = Text(repo[@"name"]);
    for (id stream in results) {
        if (![stream isKindOfClass:NSDictionary.class] || !HTTPS(Text(stream[@"url"])) ||
            ([stream[@"headers"] isKindOfClass:NSDictionary.class] && [stream[@"headers"] count]) ||
            Text(stream[@"clearKeys"]).length) {
            [reasons addObject:@"format de source incompatible"];
            continue;
        }
        NSString *name = Text(stream[@"title"] ?: stream[@"name"]);
        [rows addObject:@{@"name":name.length ? name : provider, @"detail":provider,
            @"url":stream[@"url"], @"subtitles":List(stream[@"subtitles"]), @"action":@"play"}];
        if (rows.count >= 100) break;
    }
    return rows;
}

typedef void (^PluginSearchUpdate)(NSArray *rows, NSString *status);

static void SearchPluginSources(NSArray *repositories, NSArray *args, NSDictionary *hostPermissions,
    BOOL (^cancelled)(void), PluginSearchUpdate update) {
    NSMutableArray *sources = [NSMutableArray array];
    NSMutableArray *permissions = [NSMutableArray array];
    NSMutableSet *permissionPairs = [NSMutableSet set];
    NSMutableOrderedSet<NSString *> *reasons = [NSMutableOrderedSet orderedSet];
    NSMutableArray *repositoryJobs = [NSMutableArray array];
    NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:45];
    for (NSDictionary *repo in repositories) {
        if (cancelled() || deadline.timeIntervalSinceNow <= 0) break;
        NSURL *manifestURL = HTTPS(repo[@"url"]);
        NSDictionary *response = PluginReadURL(manifestURL, manifestURL, MIN(4, deadline.timeIntervalSinceNow));
        if ([response[@"status"] integerValue] != 200) {
            [reasons addObject:@"dépôt inaccessible"];
            continue;
        }
        NSData *data = [Text(response[@"body"]) dataUsingEncoding:NSUTF8StringEncoding];
        id manifest = data.length ? [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL] : nil;
        if (![manifest isKindOfClass:NSDictionary.class] || !List(manifest[@"scrapers"]).count) {
            [reasons addObject:@"manifeste de plugins invalide"];
            continue;
        }
        NSMutableArray *providers = [NSMutableArray array];
        for (id scraper in List(manifest[@"scrapers"])) {
            if (![scraper isKindOfClass:NSDictionary.class] || [scraper[@"enabled"] isEqual:@NO] ||
                !Text(scraper[@"filename"]).length) continue;
            NSArray *scraperArgs = PluginArgumentsForTypes(args, List(scraper[@"supportedTypes"]));
            if (scraperArgs) [providers addObject:@{@"repo":repo, @"scraper":scraper, @"args":scraperArgs,
                @"manifestURL":manifestURL}];
        }
        [repositoryJobs addObject:providers];
    }

    NSArray *jobs = PluginProviderOrder(repositoryJobs);
    __block NSUInteger next = 0;
    __block NSUInteger finished = 0;
    if (jobs.count) {
        update(@[], [NSString stringWithFormat:@"Recherche · 0 sur %lu fournisseurs", (unsigned long)jobs.count]);
        dispatch_apply(MIN(3, jobs.count), dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^(size_t worker) {
            while (!cancelled() && deadline.timeIntervalSinceNow > 0) {
                NSDictionary *job;
                @synchronized (sources) {
                    if (next >= jobs.count || sources.count >= 100) break;
                    job = jobs[next++];
                }
                @autoreleasepool {
                    NSDictionary *repo = job[@"repo"];
                    NSMutableOrderedSet *hosts = [NSMutableOrderedSet orderedSet];
                    NSMutableOrderedSet *failure = [NSMutableOrderedSet orderedSet];
                    NSArray *rows = PluginProviderRows(job, deadline, hostPermissions[repo[@"url"]], hosts, failure);
                    @synchronized (sources) {
                        NSUInteger previousCount = sources.count;
                        NSUInteger count = MIN(rows.count, 100 - previousCount);
                        if (count) [sources addObjectsFromArray:[rows subarrayWithRange:NSMakeRange(0, count)]];
                        [reasons unionOrderedSet:failure];
                        for (NSString *host in hosts) {
                            if (permissions.count >= 24) break;
                            NSArray *key = @[repo[@"url"], host];
                            if ([permissionPairs containsObject:key]) continue;
                            [permissionPairs addObject:key];
                            [permissions addObject:@{@"name":host, @"detail":Text(repo[@"name"]),
                                @"action":@"authorizePluginHost", @"pluginURL":repo[@"url"]}];
                        }
                        finished++;
                        if (count || finished % 8 == 0) {
                            update([sources copy], [NSString stringWithFormat:@"Recherche · %lu sur %lu fournisseurs",
                                (unsigned long)finished, (unsigned long)jobs.count]);
                        }
                    }
                }
            }
        });
    }
    if (cancelled()) return;
    if (deadline.timeIntervalSinceNow <= 0) [reasons addObject:@"délai de recherche dépassé"];
    NSString *status = nil;
    if (permissions.count) {
        status = @"Touche un domaine pour examiner la demande du plugin et relancer la recherche.";
    } else if (!sources.count) {
        status = reasons.count
            ? [NSString stringWithFormat:@"Aucune source lisible (%@).", [reasons.array componentsJoinedByString:@", "]]
            : @"Les plugins n’ont renvoyé aucune source pour ce titre.";
    }
    update([sources arrayByAddingObjectsFromArray:permissions], status);
}
