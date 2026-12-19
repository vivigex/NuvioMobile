// SPDX-License-Identifier: GPL-3.0-only
#import "PlaybackState.inc"

@interface PlayerStartup : NSObject
@property (weak) AVPlayerViewController *controller;
@property (weak) UIViewController *presenter;
@property (strong) UIView *overlay;
@property (strong) NSTimer *timer;
@property NSTimeInterval startedAt;
@property (copy) void (^onReady)(void);
- (void)check;
@end

@implementation PlayerStartup
- (void)dealloc {
    [_timer invalidate];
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
    BOOL ready = controller.readyForDisplay || (controller.player.timeControlStatus == AVPlayerTimeControlStatusPlaying &&
        CMTimeGetSeconds(item.currentTime) > 0.25);
    PlaybackStartupState state = PlaybackStartup(ready, item.status == AVPlayerItemStatusFailed, elapsed);
    if (state == PlaybackStartupWaiting) return;

    [self.timer invalidate];
    self.timer = nil;
    [self.overlay removeFromSuperview];
    self.overlay = nil;
    if (state == PlaybackStartupReady) {
        if (self.onReady) self.onReady();
        self.onReady = nil;
        return;
    }
    self.onReady = nil;
    if (!presenter.presentingViewController) return;

    [controller.player pause];
    NSString *message = state == PlaybackStartupTimedOut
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

static void ShowPlaybackStartup(AVPlayerViewController *controller, UIViewController *presenter, NSString *title, void (^onReady)(void)) {
    PlayerStartup *startup = [PlayerStartup new];
    startup.controller = controller;
    startup.presenter = presenter;
    startup.onReady = onReady;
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
}
