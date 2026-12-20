// SPDX-License-Identifier: GPL-3.0-only
#import <UIKit/UIKit.h>
#import <AVKit/AVKit.h>
#import <objc/runtime.h>
#import "PlaybackStartup.inc"

@interface PlaybackSmokeTest : UIResponder <UIApplicationDelegate>
@property (strong) UIWindow *window;
@end

static void WriteResult(NSString *result) {
    NSString *documents = NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES).firstObject;
    NSString *path = [documents stringByAppendingPathComponent:@"playback-result.txt"];
    [[result stringByAppendingString:@"\n"] writeToFile:path atomically:YES encoding:NSUTF8StringEncoding error:NULL];
}

@implementation PlaybackSmokeTest
- (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)options {
    NSString *mode = NSProcessInfo.processInfo.arguments.lastObject;
    BOOL hls = [mode hasPrefix:@"hls-"];
    double seconds = [mode hasSuffix:@"seconds"] ? 8 : 0;
    double percent = [mode isEqual:@"percent"] ? 25 : 0;
    double expected = percent > 0 ? 5 : seconds;
    NSURL *url = hls ?
        [NSURL URLWithString:@"https://devstreaming-cdn.apple.com/videos/streaming/examples/bipbop_16x9/bipbop_16x9_variant.m3u8"] :
        [NSBundle.mainBundle URLForResource:@"video" withExtension:@"mp4"];
    if (!url) {
        WriteResult(@"FAIL fixture missing");
        return YES;
    }

    self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    UIViewController *root = [UIViewController new];
    root.view.backgroundColor = UIColor.blackColor;
    self.window.rootViewController = root;
    [self.window makeKeyAndVisible];

    AVPlayerViewController *controller = [AVPlayerViewController new];
    controller.modalPresentationStyle = UIModalPresentationFullScreen;
    controller.player = [AVPlayer playerWithURL:url];
    controller.showsPlaybackControls = NO;
    [root presentViewController:controller animated:NO completion:^{
        __weak AVPlayerViewController *weakController = controller;
        ShowPlaybackStartup(controller, controller, @"Playback fixture", seconds, percent, ^(double startPosition) {
            double firstPosition = CMTimeGetSeconds(weakController.player.currentTime);
            BOOL controls = weakController.showsPlaybackControls;
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (hls ? 3 : 1) * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
                double current = CMTimeGetSeconds(weakController.player.currentTime);
                BOOL resumed = fabs(startPosition - expected) < 0.3 && firstPosition >= expected - 0.3;
                BOOL advanced = current > firstPosition + 0.25;
                NSString *result = resumed && advanced && controls ? @"PASS" : @"FAIL";
                WriteResult([NSString stringWithFormat:@"%@ %@ expected=%.2f start=%.2f first=%.2f after=%.2f controls=%d",
                    result, mode, expected, startPosition, firstPosition, current, controls]);
            });
        });
    }];
    return YES;
}
@end

int main(int argc, char **argv) {
    @autoreleasepool {
        return UIApplicationMain(argc, argv, nil, NSStringFromClass(PlaybackSmokeTest.class));
    }
}
