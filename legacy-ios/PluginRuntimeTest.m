// SPDX-License-Identifier: GPL-3.0-only
#import "PluginRuntime.inc"
#include <assert.h>

int main(void) {
    @autoreleasepool {
        NSArray *args = @[@"42", @"tv", @2, @3];
        NSURL *origin = [NSURL URLWithString:@"https://my-addon.invalid/manifest.json"];
        assert(PluginSameOrigin([NSURL URLWithString:@"https://my-addon.invalid:443/media"], origin));
        assert(!PluginSameOrigin([NSURL URLWithString:@"https://my-addon.invalid.evil.invalid/media"], origin));
        assert(!PluginSameOrigin([NSURL URLWithString:@"https://user@my-addon.invalid/media"], origin));
        NSString *script = @"exports.getStreams = async (id, type, season, episode) => [{ title: `${id}:${type}:${season}:${episode}`,"
            @"url:'https://example.invalid/video.mp4', subtitles:[{url:'https://example.invalid/fr.srt', language:'fra'}] }];";
        NSArray *result = RunPluginScript(script, args, @"fixture", origin, 2);
        assert(result.count == 1 && [result.firstObject[@"title"] isEqual:@"42:tv:2:3"]);
        assert([result.firstObject[@"subtitles"] firstObject] != nil);
        assert(!RunPluginScript(@"exports.getStreams = async () => await fetch('https://other.invalid/private')",
            args, @"fixture", origin, 2));
        assert(!RunPluginScript(@"while (true) {}", args, @"fixture", origin, 0.1));
    }
    return 0;
}
