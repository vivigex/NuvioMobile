// SPDX-License-Identifier: GPL-3.0-only
#import <Foundation/Foundation.h>
#include <math.h>

static double SubtitleTimestamp(NSString *value) {
    NSArray<NSString *> *parts = [[value stringByReplacingOccurrencesOfString:@"," withString:@"."]
        componentsSeparatedByString:@":"];
    if (parts.count != 2 && parts.count != 3) return -1;
    double seconds = 0;
    for (NSUInteger i = 0; i < parts.count; i++) {
        NSScanner *scanner = [NSScanner scannerWithString:parts[i]];
        scanner.locale = [NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
        scanner.charactersToBeSkipped = nil;
        double part = 0;
        if (![scanner scanDouble:&part] || !scanner.isAtEnd || !isfinite(part) || part < 0 ||
            (i > 0 && part >= 60) || (i + 1 < parts.count && floor(part) != part)) return -1;
        seconds = seconds * 60 + part;
    }
    return seconds;
}

static NSArray<NSDictionary *> *ParseSubtitleCues(NSData *data) {
    if (!data.length || data.length > 2 * 1024 * 1024) return @[];
    NSString *text = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
    if (!text && data.length >= 2) {
        const unsigned char *bytes = data.bytes;
        if ((bytes[0] == 0xff && bytes[1] == 0xfe) || (bytes[0] == 0xfe && bytes[1] == 0xff)) {
            text = [[NSString alloc] initWithData:data encoding:NSUTF16StringEncoding];
        }
    }
    if (!text) text = [[NSString alloc] initWithData:data encoding:NSWindowsCP1252StringEncoding];
    text = [[text stringByReplacingOccurrencesOfString:@"\r\n" withString:@"\n"]
        stringByReplacingOccurrencesOfString:@"\r" withString:@"\n"];
    if ([text hasPrefix:@"\uFEFF"]) text = [text substringFromIndex:1];
    NSRegularExpression *timing = [NSRegularExpression regularExpressionWithPattern:
        @"^\\s*((?:[0-9]{1,6}:)?[0-9]{1,2}:[0-9]{2}[.,][0-9]{1,3})\\s*-->\\s*((?:[0-9]{1,6}:)?[0-9]{1,2}:[0-9]{2}[.,][0-9]{1,3})(?:\\s.*)?$"
        options:0 error:NULL];
    NSRegularExpression *markup = [NSRegularExpression regularExpressionWithPattern:@"<[^>\\n]+>|\\{\\\\[^}\\n]+\\}" options:0 error:NULL];
    NSRegularExpression *blankLines = [NSRegularExpression regularExpressionWithPattern:@"\\n[\\t ]*\\n+" options:0 error:NULL];
    if (!text.length) return @[];
    text = [blankLines stringByReplacingMatchesInString:text options:0 range:NSMakeRange(0, text.length) withTemplate:@"\n\n"];
    NSMutableArray *cues = [NSMutableArray array];
    for (NSString *block in [text componentsSeparatedByString:@"\n\n"]) {
        if ([block hasPrefix:@"WEBVTT"] || [block hasPrefix:@"NOTE"] ||
            [block hasPrefix:@"STYLE"] || [block hasPrefix:@"REGION"]) continue;
        NSArray *lines = [block componentsSeparatedByString:@"\n"];
        for (NSUInteger i = 0; i < MIN(lines.count, 2); i++) {
            NSString *line = lines[i];
            NSTextCheckingResult *match = [timing firstMatchInString:line options:0 range:NSMakeRange(0, line.length)];
            if (!match) continue;
            double start = SubtitleTimestamp([line substringWithRange:[match rangeAtIndex:1]]);
            double end = SubtitleTimestamp([line substringWithRange:[match rangeAtIndex:2]]);
            if (start < 0 || end <= start || i + 1 >= lines.count) break;
            NSArray *body = [lines subarrayWithRange:NSMakeRange(i + 1, lines.count - i - 1)];
            NSString *label = [body componentsJoinedByString:@"\n"];
            label = [markup stringByReplacingMatchesInString:label options:0 range:NSMakeRange(0, label.length) withTemplate:@""];
            for (NSArray *pair in @[@[@"&lt;", @"<"], @[@"&gt;", @">"], @[@"&nbsp;", @" "], @[@"&amp;", @"&"]]) {
                label = [label stringByReplacingOccurrencesOfString:pair[0] withString:pair[1]];
            }
            if (label.length) [cues addObject:@{@"start":@(start), @"end":@(end), @"text":label}];
            break;
        }
    }
    NSArray *sorted = [cues sortedArrayUsingComparator:^NSComparisonResult(NSDictionary *a, NSDictionary *b) {
        return [a[@"start"] compare:b[@"start"]];
    }];
    NSMutableArray *indexed = [NSMutableArray arrayWithCapacity:sorted.count];
    double previousEnd = 0;
    for (NSDictionary *cue in sorted) {
        previousEnd = MAX(previousEnd, [cue[@"end"] doubleValue]);
        NSMutableDictionary *entry = [cue mutableCopy];
        entry[@"maximumEnd"] = @(previousEnd);
        [indexed addObject:entry];
    }
    return indexed;
}

static NSString *ActiveSubtitle(NSArray<NSDictionary *> *cues, double time) {
    if (!isfinite(time)) return nil;
    NSUInteger low = 0, high = cues.count;
    while (low < high) {
        NSUInteger middle = low + (high - low) / 2;
        if ([cues[middle][@"start"] doubleValue] <= time) low = middle + 1;
        else high = middle;
    }
    while (low > 0) {
        NSDictionary *cue = cues[--low];
        if (time >= [cue[@"maximumEnd"] doubleValue]) break;
        if (time < [cue[@"end"] doubleValue]) return cue[@"text"];
    }
    return nil;
}
