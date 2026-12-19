// SPDX-License-Identifier: GPL-3.0-only
#import "PlaybackState.inc"

@interface PlayerStartup : NSObject
@property (weak) AVPlayerViewController *controller;
@property (weak) UIViewController *presenter;
@property (strong) UIView *overlay;
@property (strong) NSTimer *timer;
@property NSTimeInterval startedAt;
@property double resumeSeconds;
@property double resumePercent;
@property double startPosition;
@property BOOL seeking;
@property BOOL seekFailed;
@property BOOL playing;
@property (copy) void (^onReady)(double startPosition);
- (void)check;
@end

@implementation PlayerStartup
- (void)dealloc {
    [_timer invalidate];
}

- (void)startPlayback {
    self.playing = YES;
    [self.controller.player play];
}

- (void)prepareResume:(AVPlayerItem *)item {
    double target = PlaybackResumeTarget(self.resumeSeconds, self.resumePercent, CMTimeGetSeconds(item.duration));
    if (target <= 0) {
        [self startPlayback];
        return;
    }
    self.seeking = YES;
    __weak PlayerStartup *weakSelf = self;
    [self.controller.player seekToTime:CMTimeMakeWithSeconds(target, 600) toleranceBefore:kCMTimeZero
        toleranceAfter:kCMTimeZero completionHandler:^(BOOL finished) {
        dispatch_async(dispatch_get_main_queue(), ^{
            PlayerStartup *startup = weakSelf;
            if (!startup.timer || startup.presenter.isBeingDismissed || !startup.presenter.presentingViewController) return;
            startup.seeking = NO;
            startup.seekFailed = !finished;
            if (!finished) return;
            double actual = CMTimeGetSeconds(item.currentTime);
            startup.startPosition = isfinite(actual) ? actual : target;
            [startup startPlayback];
        });
    }];
}

- (void)check {
    AVPlayerViewController *controller = self.controller;
    UIViewController *presenter = self.presenter;
    if (!controller || !presenter || presenter.isBeingDismissed) {
        [self.timer invalidate];
        self.timer = nil;
        return;
    }
    AVPlayerItem *item = controller.player.currentItem;
    NSTimeInterval elapsed = NSProcessInfo.processInfo.systemUptime - self.startedAt;
    BOOL ready = self.playing && (controller.readyForDisplay ||
        (controller.player.timeControlStatus == AVPlayerTimeControlStatusPlaying &&
         CMTimeGetSeconds(item.currentTime) > self.startPosition + 0.25));
    PlaybackStartupState state = PlaybackStartup(ready, self.seekFailed || item.status == AVPlayerItemStatusFailed, elapsed);
    if (state == PlaybackStartupWaiting) {
        if (!self.playing && !self.seeking && item.status == AVPlayerItemStatusReadyToPlay) [self prepareResume:item];
        return;
    }

    [self.timer invalidate];
    self.timer = nil;
    [self.overlay removeFromSuperview];
    self.overlay = nil;
    if (state == PlaybackStartupReady) {
        controller.showsPlaybackControls = YES;
        if (self.onReady) self.onReady(self.startPosition);
        self.onReady = nil;
        return;
    }
    self.onReady = nil;
    if (!presenter.presentingViewController) return;

    [controller.player pause];
    NSString *message = self.seekFailed ? @"Cette source n’a pas pu atteindre la position enregistrée." : state == PlaybackStartupTimedOut
        ? @"La source n’a pas démarré dans les 30 secondes."
        : @"Le lecteur intégré n’a pas pu démarrer cette source. Le lien ou le format peut être incompatible.";
    UIAlertController *alert = [UIAlertController alertControllerWithTitle:@"Lecture impossible"
        message:message preferredStyle:UIAlertControllerStyleAlert];
    __weak UIViewController *weakPresenter = presenter;
    [alert addAction:[UIAlertAction actionWithTitle:@"Retour aux sources" style:UIAlertActionStyleDefault
        handler:^(UIAlertAction *action) {
            [weakPresenter.presentingViewController dismissViewControllerAnimated:YES completion:nil];
        }]];
    UIViewController *visible = presenter.presentedViewController ?: presenter;
    [visible presentViewController:alert animated:YES completion:nil];
}
@end

static void ShowPlaybackStartup(AVPlayerViewController *controller, UIViewController *presenter, NSString *title,
    double seconds, double percent, void (^onReady)(double)) {
    PlayerStartup *startup = [PlayerStartup new];
    startup.controller = controller;
    startup.presenter = presenter;
    startup.onReady = onReady;
    startup.resumeSeconds = seconds;
    startup.resumePercent = percent;
    startup.startedAt = NSProcessInfo.processInfo.systemUptime;
    UIView *container = controller.contentOverlayView;
    if (container) {
        UIActivityIndicatorView *spinner = [[UIActivityIndicatorView alloc] initWithActivityIndicatorStyle:UIActivityIndicatorViewStyleWhiteLarge];
        [spinner startAnimating];
        UILabel *label = [UILabel new];
        label.text = title.length ? [NSString stringWithFormat:@"%@\nChargement de la vidéo…", title] : @"Chargement de la vidéo…";
        label.font = [UIFont preferredFontForTextStyle:UIFontTextStyleHeadline];
        label.adjustsFontForContentSizeCategory = YES;
        label.numberOfLines = 0;
        label.textAlignment = NSTextAlignmentCenter;
        label.textColor = UIColor.whiteColor;
        UIStackView *status = [[UIStackView alloc] initWithArrangedSubviews:@[spinner, label]];
        status.axis = UILayoutConstraintAxisVertical;
        status.alignment = UIStackViewAlignmentCenter;
        status.spacing = 14;
        status.translatesAutoresizingMaskIntoConstraints = NO;
        status.userInteractionEnabled = NO;
        [container addSubview:status];
        [NSLayoutConstraint activateConstraints:@[
            [status.centerXAnchor constraintEqualToAnchor:container.centerXAnchor],
            [status.centerYAnchor constraintEqualToAnchor:container.centerYAnchor],
            [status.widthAnchor constraintLessThanOrEqualToAnchor:container.widthAnchor multiplier:0.80]
        ]];
        startup.overlay = status;
    }
    __weak PlayerStartup *weakStartup = startup;
    startup.timer = [NSTimer scheduledTimerWithTimeInterval:0.25 repeats:YES block:^(NSTimer *timer) {
        [weakStartup check];
    }];
    static char startupKey;
    objc_setAssociatedObject(controller, &startupKey, startup, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    if (!(seconds > 0) && !(percent > 0)) [startup startPlayback];
}
