// SPDX-License-Identifier: GPL-3.0-only
#import "PlaybackState.inc"
#include <assert.h>

int main(void) {
    assert(PlaybackStartup(NO, NO, 0) == PlaybackStartupWaiting);
    assert(PlaybackStartup(NO, NO, 29.99) == PlaybackStartupWaiting);
    assert(PlaybackStartup(YES, NO, 1) == PlaybackStartupReady);
    assert(PlaybackStartup(NO, YES, 1) == PlaybackStartupFailed);
    assert(PlaybackStartup(NO, NO, 30) == PlaybackStartupTimedOut);
    assert(PlaybackStartup(YES, NO, 30) == PlaybackStartupReady);
    assert(PlaybackResumeTarget(600, 25, 2000) == 500);
    assert(PlaybackResumeTarget(600, 25, NAN) == 600);
    assert(PlaybackResumeTarget(410, 0, 2000) == 410);
    assert(PlaybackResumeTarget(2100, 0, 2000) == 0);
    assert(PlaybackResumeTarget(NAN, 0, 2000) == 0);
    assert(PlaybackResumeTarget(-5, 0, 2000) == 0);
    assert(PlaybackResumeTarget(0, 100, 2000) == 0);
    return 0;
}
