// SPDX-License-Identifier: GPL-3.0-only
#import <Foundation/Foundation.h>

typedef NS_ENUM(NSInteger, PlaybackStartupState) {
    PlaybackStartupWaiting,
    PlaybackStartupReady,
    PlaybackStartupFailed,
    PlaybackStartupTimedOut
};

static PlaybackStartupState PlaybackStartup(BOOL ready, BOOL failed, NSTimeInterval elapsed) {
    if (failed) return PlaybackStartupFailed;
    if (ready) return PlaybackStartupReady;
    if (elapsed >= 30) return PlaybackStartupTimedOut;
    return PlaybackStartupWaiting;
}
