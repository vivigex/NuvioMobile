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

static NSArray *CompatiblePluginSources(NSArray *repositories, NSArray *args, NSDictionary *hostPermissions, NSString **emptyStatus) {
    NSMutableArray *sources = [NSMutableArray array];
    NSMutableArray *permissions = [NSMutableArray array];
    NSMutableOrderedSet<NSString *> *reasons = [NSMutableOrderedSet orderedSet];
    NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:20];
    for (NSDictionary *repo in repositories) {
        if (deadline.timeIntervalSinceNow <= 0) break;
        NSURL *manifestURL = HTTPS(repo[@"url"]);
        NSSet *allowedHosts = hostPermissions[repo[@"url"]];
        NSMutableOrderedSet *requestedHosts = [NSMutableOrderedSet orderedSet];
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
        for (id scraper in List(manifest[@"scrapers"])) {
            if (deadline.timeIntervalSinceNow <= 0 || sources.count >= 100) break;
            if (![scraper isKindOfClass:NSDictionary.class] || [scraper[@"enabled"] isEqual:@NO]) continue;
            NSString *filename = Text(scraper[@"filename"]);
            if (!filename.length) continue;
            NSArray *scraperArgs = PluginArgumentsForTypes(args, List(scraper[@"supportedTypes"]));
            if (!scraperArgs) continue;
            NSURL *scriptURL = PluginScriptURL(manifestURL, filename);
            if (scriptURL && !PluginMayRequestURL(scriptURL, manifestURL, allowedHosts, requestedHosts)) {
                [reasons addObject:@"script hébergé sur un autre domaine"];
                continue;
            }
            NSDictionary *code = PluginReadURL(scriptURL, scriptURL, MIN(4, deadline.timeIntervalSinceNow));
            if ([code[@"status"] integerValue] != 200) {
                [reasons addObject:@"script inaccessible"];
                continue;
            }
            BOOL blockedOrigin = NO;
            NSArray *results = RunPluginScript(Text(code[@"body"]), scraperArgs, Text(scraper[@"id"]), manifestURL,
                MIN(7, deadline.timeIntervalSinceNow), allowedHosts, requestedHosts, &blockedOrigin);
            if (blockedOrigin) [reasons addObject:@"requête vers un autre domaine bloquée"];
            else if (!results) [reasons addObject:@"script non exécuté ou résultat invalide"];
            for (id stream in results) {
                if (![stream isKindOfClass:NSDictionary.class] || !HTTPS(Text(stream[@"url"])) ||
                    ([stream[@"headers"] isKindOfClass:NSDictionary.class] && [stream[@"headers"] count]) ||
                    Text(stream[@"clearKeys"]).length) {
                    [reasons addObject:@"format de source incompatible"];
                    continue;
                }
                NSString *name = Text(stream[@"title"] ?: stream[@"name"]);
                NSString *provider = Text(scraper[@"name"]);
                if (!provider.length) provider = Text(repo[@"name"]);
                [sources addObject:@{@"name":name.length ? name : provider, @"detail":provider,
                    @"url":stream[@"url"], @"subtitles":List(stream[@"subtitles"]), @"action":@"play"}];
                if (sources.count >= 100) break;
            }
        }
        for (NSString *host in requestedHosts) {
            if (permissions.count >= 24) break;
            [permissions addObject:@{@"name":host, @"detail":Text(repo[@"name"]), @"action":@"authorizePluginHost",
                @"pluginURL":repo[@"url"]}];
        }
    }
    if (deadline.timeIntervalSinceNow <= 0) [reasons addObject:@"délai de recherche dépassé"];
    if (emptyStatus && permissions.count) {
        *emptyStatus = @"Touche un domaine ci-dessous pour examiner la demande du plugin et relancer la recherche.";
    } else if (emptyStatus && !sources.count) {
        *emptyStatus = reasons.count
            ? [NSString stringWithFormat:@"Aucune source lisible (%@).", [reasons.array componentsJoinedByString:@", "]]
            : @"Les plugins n’ont renvoyé aucune source pour ce titre.";
    }
    return [sources arrayByAddingObjectsFromArray:permissions];
}
