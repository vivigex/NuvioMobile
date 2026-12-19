// SPDX-License-Identifier: GPL-3.0-only
#import "SubtitleCues.inc"

static BOOL SupportsSubtitles(NSDictionary *manifest, NSString *type, NSString *videoID) {
    for (id resource in List(manifest[@"resources"])) {
        NSDictionary *rule = [resource isKindOfClass:NSDictionary.class] ? resource : @{};
        NSString *name = (rule.count ? Text(rule[@"name"]) : Text(resource)).lowercaseString;
        if (![@[@"subtitles", @"subtitle"] containsObject:name]) continue;
        NSArray *types = List(rule[@"types"] ?: manifest[@"types"]);
        if (types.count && ![types containsObject:type] && !([type isEqual:@"series"] && [types containsObject:@"tv"])) continue;
        if (MatchesPrefixes(rule[@"idPrefixes"] ?: manifest[@"idPrefixes"], videoID)) return YES;
    }
    return NO;
}

static NSURL *SubtitleResource(NSURL *manifest, NSString *type, NSString *videoID, NSDictionary *source) {
    NSURL *base = Resource(manifest, @"subtitles", type, videoID);
    if (!base) return nil;
    NSDictionary *hints = [source[@"hints"] isKindOfClass:NSDictionary.class] ? source[@"hints"] : @{};
    NSString *filename = Text(hints[@"filename"]);
    NSURL *stream = HTTPS(Text(source[@"url"]));
    if (!filename.length && stream.pathExtension.length) filename = stream.lastPathComponent;
    NSMutableArray *extras = [NSMutableArray array];
    NSCharacterSet *allowed = [NSCharacterSet characterSetWithCharactersInString:@"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~"];
    for (NSString *key in @[@"videoHash", @"videoSize", @"filename"]) {
        id value = [key isEqual:@"filename"] ? filename : hints[key];
        NSString *text = [value isKindOfClass:NSNumber.class] ? [value stringValue] : Text(value);
        if (text.length && text.length <= 512) {
            [extras addObject:[NSString stringWithFormat:@"%@=%@", key, [text stringByAddingPercentEncodingWithAllowedCharacters:allowed]]];
        }
    }
    if (!extras.count) return base;
    NSURLComponents *parts = [NSURLComponents componentsWithURL:base resolvingAgainstBaseURL:NO];
    parts.percentEncodedPath = [NSString stringWithFormat:@"%@/%@.json", parts.percentEncodedPath.stringByDeletingPathExtension,
        [extras componentsJoinedByString:@"&"]];
    return parts.URL;
}

static void CollectSubtitleRows(NSMutableArray *tracks, NSMutableSet *seen, id items, NSString *provider) {
    NSLocale *locale = [[NSLocale alloc] initWithLocaleIdentifier:@"fr"];
    for (id item in List(items)) {
        if (![item isKindOfClass:NSDictionary.class]) continue;
        NSURL *url = HTTPS(Text(item[@"url"]));
        if (!url || [seen containsObject:url.absoluteString]) continue;
        [seen addObject:url.absoluteString];
        NSString *language = Text(item[@"lang"] ?: item[@"language"] ?: item[@"languageCode"] ?: item[@"locale"]);
        NSString *name = Text(item[@"label"]);
        if (!name.length) name = [locale localizedStringForLanguageCode:language] ?: language;
        if (!name.length || [name isEqual:@"unknown"]) name = @"Langue non précisée";
        [tracks addObject:@{@"name":name, @"detail":provider, @"url":url.absoluteString, @"action":@"playSubtitle",
            @"language":language}];
    }
}

static void DownloadSubtitle(NSURL *url, void (^done)(NSArray *)) {
    NSMutableURLRequest *request = [NSMutableURLRequest requestWithURL:url];
    request.timeoutInterval = 15;
    [[NSURLSession.sharedSession downloadTaskWithRequest:request completionHandler:^(NSURL *file, NSURLResponse *response, NSError *error) {
        NSInteger status = [(NSHTTPURLResponse *)response statusCode];
        NSArray *cues = @[];
        if (!error && file && status >= 200 && status < 300 && HTTPS(response.URL.absoluteString)) {
            NSNumber *size = nil;
            if ([file getResourceValue:&size forKey:NSURLFileSizeKey error:NULL] && size.unsignedLongLongValue <= 2 * 1024 * 1024) {
                cues = ParseSubtitleCues([NSData dataWithContentsOfURL:file]);
            }
        }
        dispatch_async(dispatch_get_main_queue(), ^{ done(cues); });
    }] resume];
}

@interface SubtitleOverlay : NSObject
@property (strong) AVPlayer *player;
@property (strong) id observer;
@property (strong) UILabel *label;
@end
@implementation SubtitleOverlay
- (void)dealloc {
    if (_observer) [_player removeTimeObserver:_observer];
    [_label removeFromSuperview];
}
@end

static char subtitleOverlayKey;

static void ShowSubtitleOverlay(AVPlayerViewController *controller, NSArray *cues) {
    objc_setAssociatedObject(controller, &subtitleOverlayKey, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    UIView *overlay = controller.contentOverlayView;
    if (!overlay || !cues.count) return;
    UILabel *label = [UILabel new];
    label.translatesAutoresizingMaskIntoConstraints = NO;
    label.textColor = UIColor.whiteColor;
    label.font = [UIFont boldSystemFontOfSize:23];
    label.textAlignment = NSTextAlignmentCenter;
    label.numberOfLines = 4;
    label.backgroundColor = [UIColor colorWithWhite:0 alpha:0.72];
    label.layer.cornerRadius = 4;
    label.clipsToBounds = YES;
    label.hidden = YES;
    [overlay addSubview:label];
    [NSLayoutConstraint activateConstraints:@[
        [label.centerXAnchor constraintEqualToAnchor:overlay.centerXAnchor],
        [label.bottomAnchor constraintEqualToAnchor:overlay.safeAreaLayoutGuide.bottomAnchor constant:-70],
        [label.widthAnchor constraintLessThanOrEqualToAnchor:overlay.widthAnchor multiplier:0.88]
    ]];
    SubtitleOverlay *tracker = [SubtitleOverlay new];
    tracker.player = controller.player;
    tracker.label = label;
    tracker.observer = [controller.player addPeriodicTimeObserverForInterval:CMTimeMake(1, 10)
        queue:dispatch_get_main_queue() usingBlock:^(CMTime time) {
            NSString *text = ActiveSubtitle(cues, CMTimeGetSeconds(time));
            if (label.text != text && ![label.text isEqualToString:text]) label.text = text;
            label.hidden = !text.length;
        }];
    objc_setAssociatedObject(controller, &subtitleOverlayKey, tracker, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}
