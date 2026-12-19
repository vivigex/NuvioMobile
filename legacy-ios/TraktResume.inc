// SPDX-License-Identifier: GPL-3.0-only
#import <Foundation/Foundation.h>
#include <math.h>

static NSDictionary *TraktResumeDictionary(id value) {
    return [value isKindOfClass:NSDictionary.class] ? value : @{};
}

static BOOL TraktResumeIMDb(id value) {
    return [value isKindOfClass:NSString.class] &&
        [value rangeOfString:@"^tt[0-9]{7,10}$" options:NSRegularExpressionSearch].location != NSNotFound;
}

static BOOL TraktResumeEpisode(id season, id episode) {
    return [season isKindOfClass:NSNumber.class] && [episode isKindOfClass:NSNumber.class] &&
        [season integerValue] >= 0 && [episode integerValue] > 0;
}

static NSDictionary *TraktResumeItem(NSDictionary *entry) {
    BOOL series = [entry[@"type"] isEqual:@"episode"];
    if (!series && ![entry[@"type"] isEqual:@"movie"]) return nil;
    NSDictionary *title = TraktResumeDictionary(entry[series ? @"show" : @"movie"]);
    NSDictionary *video = series ? TraktResumeDictionary(entry[@"episode"]) : title;
    NSString *identifier = TraktResumeDictionary(title[@"ids"])[@"imdb"];
    if (!TraktResumeIMDb(identifier) || (series && !TraktResumeEpisode(video[@"season"], video[@"number"]))) return nil;
    if (![entry[@"progress"] isKindOfClass:NSNumber.class]) return nil;
    double percent = [entry[@"progress"] doubleValue];
    double minutes = [video[@"runtime"] isKindOfClass:NSNumber.class] ? [video[@"runtime"] doubleValue] : 0;
    if (!isfinite(percent) || percent <= 0 || percent >= 100) return nil;
    NSString *resumeID = series ? [NSString stringWithFormat:@"%@:%@:%@", identifier, video[@"season"], video[@"number"]] : identifier;
    NSString *name = [title[@"title"] isKindOfClass:NSString.class] ? title[@"title"] : identifier;
    NSMutableDictionary *item = [@{@"id":identifier, @"type":series ? @"series" : @"movie",
        @"name":name, @"resumeID":resumeID, @"resumePercent":@(percent),
        @"resumeSeconds":@(isfinite(minutes) && minutes > 0 ? minutes * 60 * percent / 100.0 : 0)} mutableCopy];
    if (series) {
        item[@"season"] = video[@"season"];
        item[@"episode"] = video[@"number"];
    }
    if ([entry[@"paused_at"] isKindOfClass:NSString.class]) {
        NSISO8601DateFormatter *formatter = [NSISO8601DateFormatter new];
        formatter.formatOptions = NSISO8601DateFormatWithInternetDateTime | NSISO8601DateFormatWithFractionalSeconds;
        NSDate *date = [formatter dateFromString:entry[@"paused_at"]];
        if (!date) {
            formatter.formatOptions = NSISO8601DateFormatWithInternetDateTime;
            date = [formatter dateFromString:entry[@"paused_at"]];
        }
        item[@"resumeDate"] = date;
    }
    return item;
}

static NSDictionary *TraktStopPayload(NSString *identifier, NSString *type, NSNumber *season, NSNumber *episode,
    double elapsed, double duration) {
    if (!TraktResumeIMDb(identifier) || !isfinite(elapsed) || !isfinite(duration) || elapsed < 3 || duration <= 0) return nil;
    NSNumber *progress = @(MIN(100.0, elapsed / duration * 100.0));
    NSDictionary *title = @{@"ids":@{@"imdb":identifier}};
    if ([type isEqual:@"movie"]) return @{@"movie":title, @"progress":progress};
    if (![type isEqual:@"series"] || !TraktResumeEpisode(season, episode)) return nil;
    return @{@"show":title, @"episode":@{@"season":season, @"number":episode}, @"progress":progress};
}
