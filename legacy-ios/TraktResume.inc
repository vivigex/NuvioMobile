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

static NSDictionary *TraktProgressItem(NSDictionary *entry, BOOL completed) {
    BOOL series = [entry[@"type"] isEqual:@"episode"];
    if (completed && !series) return nil;
    if (!series && ![entry[@"type"] isEqual:@"movie"]) return nil;
    NSDictionary *title = TraktResumeDictionary(entry[series ? @"show" : @"movie"]);
    NSDictionary *video = series ? TraktResumeDictionary(entry[@"episode"]) : title;
    NSString *identifier = TraktResumeDictionary(title[@"ids"])[@"imdb"];
    if (!TraktResumeIMDb(identifier) || (series && !TraktResumeEpisode(video[@"season"], video[@"number"]))) return nil;
    if (!completed && ![entry[@"progress"] isKindOfClass:NSNumber.class]) return nil;
    double percent = completed ? 0 : [entry[@"progress"] doubleValue];
    double minutes = [video[@"runtime"] isKindOfClass:NSNumber.class] ? [video[@"runtime"] doubleValue] : 0;
    if (!completed && (!isfinite(percent) || percent <= 0 || percent >= 100)) return nil;
    NSString *resumeID = series ? [NSString stringWithFormat:@"%@:%@:%@", identifier, video[@"season"], video[@"number"]] : identifier;
    NSString *name = [title[@"title"] isKindOfClass:NSString.class] ? title[@"title"] : identifier;
    NSMutableDictionary *item = [@{@"id":identifier, @"type":series ? @"series" : @"movie",
        @"name":name, @"resumeID":resumeID, @"resumePercent":@(percent),
        @"resumeSeconds":@(isfinite(minutes) && minutes > 0 ? minutes * 60 * percent / 100.0 : 0)} mutableCopy];
    if (series) {
        item[@"season"] = video[@"season"];
        item[@"episode"] = video[@"number"];
    }
    id timestamp = entry[completed ? @"watched_at" : @"paused_at"];
    if ([timestamp isKindOfClass:NSString.class]) {
        NSISO8601DateFormatter *formatter = [NSISO8601DateFormatter new];
        formatter.formatOptions = NSISO8601DateFormatWithInternetDateTime | NSISO8601DateFormatWithFractionalSeconds;
        NSDate *date = [formatter dateFromString:timestamp];
        if (!date) {
            formatter.formatOptions = NSISO8601DateFormatWithInternetDateTime;
            date = [formatter dateFromString:timestamp];
        }
        item[@"resumeDate"] = date;
    }
    if (completed) {
        if (!item[@"resumeDate"]) return nil;
        item[@"resumeCompleted"] = @YES;
    }
    return item;
}

static NSDictionary *TraktResumeItem(NSDictionary *entry) {
    return TraktProgressItem(entry, NO);
}

static NSDictionary *TraktWatchedEpisode(NSDictionary *entry) {
    return TraktProgressItem(entry, YES);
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
