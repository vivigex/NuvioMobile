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
    return 0;
}
