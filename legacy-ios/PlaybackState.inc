// SPDX-License-Identifier: GPL-3.0-only
#import <Foundation/Foundation.h>
#include <math.h>

static double PlaybackResumeTarget(double savedSeconds, double percent, double duration) {
    BOOL hasDuration = isfinite(duration) && duration > 0;
    double target = hasDuration && isfinite(percent) && percent > 0 && percent < 100
        ? duration * percent / 100.0 : savedSeconds;
    if (!isfinite(target) || target <= 0 || (hasDuration && target >= duration)) return 0;
    return target;
}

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
