// SPDX-License-Identifier: GPL-3.0-only
#import "PluginLanguages.inc"

int main(void) {
    @autoreleasepool {
        NSArray *scrapers = @[
            @{@"id":@"fr", @"filename":@"fr.js", @"contentLanguage":@[@"fr-CA", @"fra", @"EN"]},
            @{@"id":@"disabled", @"filename":@"disabled.js", @"enabled":@NO, @"contentLanguage":@[@"fr"]},
            @{@"id":@"other", @"filename":@"other.js", @"contentLanguage":@[@"es", NSNull.null]},
            @{@"id":@"missing-file", @"contentLanguage":@[@"fr"]},
            @{@"filename":@"no-id.js", @"contentLanguage":@[@"fr"]},
            @{@"id":@"unspecified", @"filename":@"unspecified.js"}
        ];
        NSDictionary *manifest = @{@"scrapers":scrapers};
        NSCAssert(PluginLanguageMatches(manifest, @"fr") == 1, @"Accept regional and ISO variants without counting the same scraper twice");
        NSCAssert(PluginLanguageMatches(manifest, @"en-GB") == 1, @"Match language across locale regions");
        NSCAssert(PluginLanguageMatches(manifest, @"es") == 1, @"Count enabled matching scrapers");
        NSCAssert(PluginLanguageMatches(manifest, @"ja") == 0, @"Do not infer a language from a missing declaration");
        NSCAssert(PluginLanguageMatches(@{@"scrapers":NSNull.null}, @"fr") == 0, @"Ignore malformed manifests");
    }
    return 0;
}
