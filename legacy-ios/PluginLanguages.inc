// SPDX-License-Identifier: GPL-3.0-only
#import <Foundation/Foundation.h>

static NSString *PluginLanguageCode(id source) {
    if (![source isKindOfClass:NSString.class]) return @"";
    NSString *clean = [source stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    NSString *code = [clean.lowercaseString componentsSeparatedByCharactersInSet:
        [NSCharacterSet characterSetWithCharactersInString:@"-_"]].firstObject ?: @"";
    NSDictionary *aliases = @{@"fra":@"fr", @"fre":@"fr", @"french":@"fr", @"eng":@"en", @"spa":@"es",
        @"deu":@"de", @"ger":@"de", @"ita":@"it", @"por":@"pt", @"jpn":@"ja", @"ara":@"ar"};
    return aliases[code] ?: code;
}

static NSUInteger PluginLanguageMatches(NSDictionary *manifest, NSString *language) {
    NSString *chosen = PluginLanguageCode(language);
    id scrapers = manifest[@"scrapers"];
    if (!chosen.length || ![scrapers isKindOfClass:NSArray.class]) return 0;
    NSUInteger count = 0;
    for (id scraper in scrapers) {
        if (![scraper isKindOfClass:NSDictionary.class] || [scraper[@"enabled"] isEqual:@NO]) continue;
        id identifier = scraper[@"id"];
        id filename = scraper[@"filename"];
        id languages = scraper[@"contentLanguage"];
        if (![identifier isKindOfClass:NSString.class] || ![identifier length] ||
            ![filename isKindOfClass:NSString.class] || ![filename length] ||
            ![languages isKindOfClass:NSArray.class]) continue;
        for (id candidate in languages) {
            if (![PluginLanguageCode(candidate) isEqual:chosen]) continue;
            count++;
            break;
        }
    }
    return count;
}
