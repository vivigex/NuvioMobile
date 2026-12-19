// SPDX-License-Identifier: GPL-3.0-only
#import "PluginRuntime.inc"
#import "PluginCompatibility.inc"
#include <assert.h>

int main(void) {
    @autoreleasepool {
        NSArray *args = @[@"42", @"tv", @2, @3];
        NSURL *origin = [NSURL URLWithString:@"https://my-addon.invalid/manifest.json"];
        NSURL *nestedManifest = [NSURL URLWithString:@"https://my-addon.invalid/releases/v1/manifest.json?rev=9"];
        NSURL *nestedScript = PluginScriptURL(nestedManifest, @"/providers/scraper.js");
        assert([nestedScript.absoluteString isEqual:@"https://my-addon.invalid/releases/v1/providers/scraper.js"]);
        assert(PluginSameOrigin(nestedScript, nestedManifest));
        assert(!PluginSameOrigin(PluginScriptURL(nestedManifest, @"https://other.invalid/script.js"), nestedManifest));
        assert(PluginArgumentsForTypes(args, @[@"Movie"]) == nil);
        assert(PluginArgumentsForTypes(args, @[@"TV"]) == args);
        NSArray *seriesArgs = PluginArgumentsForTypes(args, @[@"tv", @"Series"]);
        NSArray *order = PluginProviderOrder(@[@[@"A1", @"A2", @"A3"], @[], @[@"B1", @"B2"], @[@"C1"]]);
        assert(([order isEqual:@[@"A1", @"B1", @"C1", @"A2", @"B2", @"A3"]]));
        assert(([seriesArgs isEqual:@[@"42", @"series", @2, @3]]));
        assert(PluginSameOrigin([NSURL URLWithString:@"https://my-addon.invalid:443/media"], origin));
        assert(!PluginSameOrigin([NSURL URLWithString:@"https://my-addon.invalid.evil.invalid/media"], origin));
        assert(!PluginSameOrigin([NSURL URLWithString:@"https://user@my-addon.invalid/media"], origin));
        NSString *script = @"exports.getStreams = async (id, type, season, episode) => [{ title: `${id}:${type}:${season}:${episode}`,"
            @"url:'https://example.invalid/video.mp4', subtitles:[{url:'https://example.invalid/fr.srt', language:'fra'}] }];";
        NSArray *result = RunPluginScript(script, args, @"fixture", origin, 2, nil, nil, NULL);
        assert(result.count == 1 && [result.firstObject[@"title"] isEqual:@"42:tv:2:3"]);
        assert([result.firstObject[@"subtitles"] firstObject] != nil);
        NSArray *episodicResult = RunPluginScript(
            @"exports.getStreams = (_, type) => type === 'series' ? [{url:'https://example.invalid/episode.mp4'}] : [];",
            seriesArgs, @"fixture", origin, 2, nil, nil, NULL);
        assert(episodicResult.count == 1);
        BOOL blockedOrigin = NO;
        NSMutableOrderedSet *requests = [NSMutableOrderedSet orderedSet];
        NSArray *blocked = RunPluginScript(
            @"exports.getStreams = async () => { try { await fetch('https://other.invalid/private') } catch (_) {} return [] }",
            args, @"fixture", origin, 2, nil, requests, &blockedOrigin);
        assert(blocked && !blocked.count && blockedOrigin);
        assert([requests.firstObject isEqual:@"other.invalid"]);
        NSSet *allowed = [NSSet setWithObject:@"other.invalid"];
        assert(PluginMayRequestURL([NSURL URLWithString:@"https://OTHER.invalid:443/media"], origin, allowed, nil));
        assert(!PluginMayRequestURL([NSURL URLWithString:@"https://other.invalid:444/media"], origin, allowed, nil));
        assert(!PluginMayRequestURL([NSURL URLWithString:@"https://other.invalid.evil.invalid/media"], origin, allowed, nil));
        assert(!PluginMayRequestURL([NSURL URLWithString:@"https://user@other.invalid/media"], origin, allowed, nil));
        assert(!PluginMayRequestURL([NSURL URLWithString:@"http://other.invalid/media"], origin, allowed, nil));
        assert(!PluginMayRequestURL([NSURL URLWithString:@"https://127.0.0.1/media"], origin, nil, requests));
        assert(requests.count == 1);
        assert(!RunPluginScript(@"while (true) {}", args, @"fixture", origin, 0.1, nil, nil, NULL));
    }
    return 0;
}
