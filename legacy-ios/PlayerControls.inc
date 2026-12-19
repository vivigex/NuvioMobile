// SPDX-License-Identifier: GPL-3.0-only
#import "PlaybackSegments.inc"

@interface PlayerControls : UIViewController
@property (strong) AVPlayerViewController *video;
@property (copy) void (^showEpisodes)(PlayerControls *player);
@property (copy) void (^showTracks)(PlayerControls *player);
@property (nonatomic, copy) NSArray<NSDictionary *> *segments;
@property (strong) UIButton *skipButton;
@property (strong) id segmentObserver;
- (void)close;
@end

@implementation PlayerControls
- (UIButton *)button:(NSString *)title action:(SEL)action {
    UIButton *button = [UIButton buttonWithType:UIButtonTypeSystem];
    [button setTitle:title forState:UIControlStateNormal];
    [button setTitleColor:UIColor.whiteColor forState:UIControlStateNormal];
    button.titleLabel.font = [UIFont preferredFontForTextStyle:UIFontTextStyleSubheadline];
    button.titleLabel.adjustsFontForContentSizeCategory = YES;
    button.contentEdgeInsets = UIEdgeInsetsMake(0, 8, 0, 8);
    [button.heightAnchor constraintGreaterThanOrEqualToConstant:44].active = YES;
    [button addTarget:self action:action forControlEvents:UIControlEventTouchUpInside];
    return button;
}

- (void)viewDidLoad {
    [super viewDidLoad];
    self.view.backgroundColor = UIColor.blackColor;
    [self addChildViewController:self.video];
    UIView *video = self.video.view;
    video.translatesAutoresizingMaskIntoConstraints = NO;
    [self.view addSubview:video];
    [self.video didMoveToParentViewController:self];

    UIButton *close = [self button:@"Fermer" action:@selector(close)];
    MPVolumeView *volume = [MPVolumeView new];
    volume.showsRouteButton = NO;
    volume.accessibilityLabel = @"Volume";
    NSLayoutConstraint *volumeWidth = [volume.widthAnchor constraintEqualToConstant:112];
    volumeWidth.priority = UILayoutPriorityDefaultHigh - 1;
    volumeWidth.active = YES;
    [volume.widthAnchor constraintGreaterThanOrEqualToConstant:64].active = YES;
    UIStackView *bar = [[UIStackView alloc] initWithArrangedSubviews:@[close, [UIView new], volume]];
    if (self.showTracks) [bar insertArrangedSubview:[self button:@"Pistes" action:@selector(tracks)] atIndex:1];
    if (self.showEpisodes) [bar insertArrangedSubview:[self button:@"Épisodes" action:@selector(episodes)] atIndex:1];
    bar.spacing = 8;
    bar.alignment = UIStackViewAlignmentCenter;
    bar.translatesAutoresizingMaskIntoConstraints = NO;
    [self.view addSubview:bar];

    UIButton *skip = [self button:@"Passer" action:@selector(skipSegment)];
    skip.backgroundColor = [UIColor colorWithWhite:0.11 alpha:0.95];
    skip.layer.cornerRadius = 8;
    skip.hidden = YES;
    skip.translatesAutoresizingMaskIntoConstraints = NO;
    [self.view addSubview:skip];
    self.skipButton = skip;
    UILayoutGuide *safe = self.view.safeAreaLayoutGuide;
    [NSLayoutConstraint activateConstraints:@[
        [bar.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:8],
        [bar.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor constant:-12],
        [bar.topAnchor constraintEqualToAnchor:safe.topAnchor],
        [volume.heightAnchor constraintEqualToConstant:32],
        [video.topAnchor constraintEqualToAnchor:bar.bottomAnchor],
        [video.leadingAnchor constraintEqualToAnchor:self.view.leadingAnchor],
        [video.trailingAnchor constraintEqualToAnchor:self.view.trailingAnchor],
        [video.bottomAnchor constraintEqualToAnchor:self.view.bottomAnchor],
        [skip.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor constant:-20],
        [skip.bottomAnchor constraintEqualToAnchor:safe.bottomAnchor constant:-100],
        [skip.leadingAnchor constraintGreaterThanOrEqualToAnchor:safe.leadingAnchor constant:20]
    ]];
}

- (void)close {
    [self.video.player pause];
    [self dismissViewControllerAnimated:YES completion:nil];
}

- (void)episodes {
    self.showEpisodes(self);
}

- (void)tracks {
    self.showTracks(self);
}

- (NSDictionary *)activeSegment {
    AVPlayer *player = self.video.player;
    return ActivePlaybackSegment(self.segments, CMTimeGetSeconds(player.currentTime),
        CMTimeGetSeconds(player.currentItem.duration));
}

- (void)setSegments:(NSArray<NSDictionary *> *)segments {
    _segments = [segments copy];
    if (!segments.count || self.segmentObserver) return;
    __weak PlayerControls *weakSelf = self;
    self.segmentObserver = [self.video.player addPeriodicTimeObserverForInterval:CMTimeMake(1, 4)
        queue:dispatch_get_main_queue() usingBlock:^(CMTime time) {
            PlayerControls *player = weakSelf;
            NSDictionary *segment = [player activeSegment];
            player.skipButton.hidden = !segment;
            if (segment) [player.skipButton setTitle:segment[@"name"] forState:UIControlStateNormal];
        }];
}

- (void)skipSegment {
    NSDictionary *segment = [self activeSegment];
    if (!segment) return;
    double end = [segment[@"end"] doubleValue];
    [self.video.player seekToTime:CMTimeMakeWithSeconds(end, 600) toleranceBefore:kCMTimeZero toleranceAfter:kCMTimeZero];
    self.skipButton.hidden = YES;
}

- (void)dealloc {
    if (_segmentObserver) [_video.player removeTimeObserver:_segmentObserver];
}
@end

static NSURL *SegmentURL(NSString *identifier, NSString *type, NSNumber *season, NSNumber *episode) {
    if (!identifier.length ||
        [identifier rangeOfString:@"^tt[0-9]{7,8}$" options:NSRegularExpressionSearch].location == NSNotFound) return nil;
    NSURLComponents *url = [NSURLComponents componentsWithString:@"https://api.introdb.app/segments"];
    NSMutableArray *query = [NSMutableArray arrayWithObject:[NSURLQueryItem queryItemWithName:@"imdb_id" value:identifier]];
    if ([type isEqual:@"movie"]) {
        [query addObject:[NSURLQueryItem queryItemWithName:@"is_movie" value:@"true"]];
    } else {
        if (![type isEqual:@"series"] || season.integerValue < 1 || episode.integerValue < 1) return nil;
        [query addObject:[NSURLQueryItem queryItemWithName:@"season" value:season.stringValue]];
        [query addObject:[NSURLQueryItem queryItemWithName:@"episode" value:episode.stringValue]];
    }
    url.queryItems = query;
    return url.URL;
}
