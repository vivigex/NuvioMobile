// SPDX-License-Identifier: GPL-3.0-only
// Compile the production Sources screen and player into the simulator harness.
#define main NuvioLegacyMain
#import "main.m"
#undef main

static NSString *const BipBopName = @"Apple Bip Bop";
static NSString *const AddedRepository = @"https://new.example.invalid/manifest.json";

@interface PlaybackSmokeTest : UIResponder <UIApplicationDelegate>
@property (strong) UIWindow *window;
@property (strong) Screen *sourceSettings;
@end

static void WriteResult(NSString *result) {
    NSString *documents = NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES).firstObject;
    NSString *path = [documents stringByAppendingPathComponent:@"playback-result.txt"];
    [[result stringByAppendingString:@"\n"] writeToFile:path atomically:YES encoding:NSUTF8StringEncoding error:NULL];
}

@interface SourcePlaybackSmokeScreen : Screen
@property BOOL testedSelection;
@end

@implementation SourcePlaybackSmokeScreen
- (void)viewDidAppear:(BOOL)animated {
    [super viewDidAppear:animated];
    if (self.testedSelection) return;
    self.testedSelection = YES;
    dispatch_async(dispatch_get_main_queue(), ^{
        NSIndexPath *index = [NSIndexPath indexPathForRow:0 inSection:0];
        UITableView *table = self.tableView;
        [table layoutIfNeeded];
        UITableViewCell *cell = [table cellForRowAtIndexPath:index];
        if (![cell.textLabel.text isEqualToString:BipBopName] || cell.accessoryType != UITableViewCellAccessoryDetailButton) {
            WriteResult(@"FAIL sources-hls expected the Bip Bop row with a separate options button");
            return;
        }

        [table.delegate tableView:table didSelectRowAtIndexPath:index];
        UIViewController *presented = self.presentedViewController;
        if (![presented isKindOfClass:PlayerControls.class]) {
            WriteResult([NSString stringWithFormat:@"FAIL sources-hls expected internal player, got %@",
                presented ? NSStringFromClass(presented.class) : @"no presented controller"]);
            return;
        }

        AVPlayerViewController *controller = ((PlayerControls *)presented).video;
        AVPlayer *player = controller.player;
        AVPlayerItem *item = player.currentItem;
        AVAsset *asset = item.asset;
        NSString *actualURL = [asset isKindOfClass:AVURLAsset.class] ? ((AVURLAsset *)asset).URL.absoluteString : nil;
        if (![actualURL isEqualToString:AppleSampleStream]) {
            WriteResult([NSString stringWithFormat:@"FAIL sources-hls unexpected player URL: %@", actualURL]);
            return;
        }

        __block double firstPosition = CMTimeGetSeconds(player.currentTime);
        NSTimeInterval deadline = NSProcessInfo.processInfo.systemUptime + 35;
        [NSTimer scheduledTimerWithTimeInterval:0.25 repeats:YES block:^(NSTimer *timer) {
            double position = CMTimeGetSeconds(player.currentTime);
            if (!isfinite(firstPosition)) firstPosition = position;
            BOOL controls = controller.view.window && controller.showsPlaybackControls;
            if (controls && position > firstPosition + 0.25) {
                [timer invalidate];
                WriteResult([NSString stringWithFormat:@"PASS sources-hls exact URL, controls visible, advanced %.2f s",
                    position - firstPosition]);
            } else if (item.status == AVPlayerItemStatusFailed || NSProcessInfo.processInfo.systemUptime >= deadline) {
                [timer invalidate];
                WriteResult([NSString stringWithFormat:@"FAIL sources-hls start=%.2f current=%.2f controls=%d error=%@",
                    firstPosition, position, controls, item.error.localizedDescription]);
            }
        }];
    });
}
@end

@interface StartupProfileSmokeBrowse : Browse
@property (copy) void (^profilePickerRequested)(void);
@end

@implementation StartupProfileSmokeBrowse
- (void)chooseProfile:(UIButton *)button {
    if (self.profilePickerRequested) self.profilePickerRequested();
}
@end

@interface RecommendationSmokeScreen : Screen
@end

@implementation RecommendationSmokeScreen
- (NSDictionary *)readSourceManifest:(NSURL *)url {
    NSString *language = [url.host isEqual:@"other.example.invalid"] ? @"en" : @"fr-CA";
    return @{@"scrapers":@[@{@"id":@"fixture", @"filename":@"fixture.js", @"contentLanguage":@[language]}]};
}

- (void)askURL:(NSString *)title placeholder:(NSString *)placeholder addon:(BOOL)addon submit:(void (^)(NSURL *))submit {
    submit(HTTPS(AddedRepository));
}
@end

@interface CloudLoadSmokeBrowse : Browse
@property (strong) NSNumber *requestedLibrary;
@property (copy) NSString *addonSelection;
@property (copy) NSString *pluginSelection;
@property (copy) void (^addonsFinished)(NSString *);
@property (copy) void (^pluginsFinished)(NSString *);
@property NSUInteger addonReads;
@end

@implementation CloudLoadSmokeBrowse
- (void)readLibrary:(NSDictionary *)profile offset:(NSUInteger)offset items:(NSMutableArray *)items
    generation:(NSUInteger)generation revision:(NSUInteger)revision {
    self.requestedLibrary = profile[@"profile_index"];
}
- (void)readCloudAddons:(NSDictionary *)profile selection:(NSString *)selection done:(void (^)(NSString *))done {
    self.addonSelection = selection;
    self.addonsFinished = done;
    self.addonReads++;
}
- (void)readCloudPlugins:(NSDictionary *)profile selection:(NSString *)selection done:(void (^)(NSString *))done {
    self.pluginSelection = selection;
    self.pluginsFinished = done;
}
@end

@implementation PlaybackSmokeTest
- (void)runCloudSourceCache {
    NSString *scope = CloudSourcesCacheScope(@"link-a", @"profile.A", @{});
    BOOL scoped = scope.length &&
        ![scope isEqual:CloudSourcesCacheScope(@"link-b", @"profile.A", @{})] &&
        ![scope isEqual:CloudSourcesCacheScope(@"link-a", @"profile.B", @{})] &&
        ![scope isEqual:CloudSourcesCacheScope(@"link-a", @"profile.A", @{@"uses_primary_addons":@YES})] &&
        ![scope isEqual:CloudSourcesCacheScope(@"link-a", @"profile.A", @{@"uses_primary_plugins":@YES})];
    NSDictionary *addon = @{@"url":@"https://catalog.example.invalid/manifest.json", @"name":@"Catalogue",
        @"manifest":@{@"resources":@[@"catalog"]}, @"data":[NSData data]};
    NSDictionary *plugin = @{@"url":@"https://plugins.example.invalid/manifest.json", @"name":@"Dépôt"};
    NSDictionary *snapshot = CloudSourcesSnapshot(@[addon], @[plugin]);
    NSData *encoded = [NSJSONSerialization dataWithJSONObject:snapshot options:0 error:NULL];
    NSDictionary *decoded = encoded ? [NSJSONSerialization JSONObjectWithData:encoded options:0 error:NULL] : nil;
    NSArray *restoredAddons = CloudCachedSources(decoded[@"addons"], YES);
    BOOL restored = [restoredAddons.firstObject[@"manifest"] isEqual:addon[@"manifest"]] &&
        [CloudCachedSources(decoded[@"plugins"], NO) isEqual:@[plugin]] &&
        CloudCachedSources(@[plugin], YES).count == 0;
    WriteResult(scoped && restored ? @"PASS cloud-source-cache restores manifest definitions and isolates profiles and account links" :
        @"FAIL cloud-source-cache invalid scope or definitions");
}

- (void)runCloudLoad {
    self.sourceSettings = [[Screen alloc] initWithStyle:UITableViewStylePlain];
    CloudLoadSmokeBrowse *browse = [CloudLoadSmokeBrowse new];
    browse.settings = self.sourceSettings;
    browse.page = 2;
    self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    self.window.rootViewController = [[UINavigationController alloc] initWithRootViewController:browse];
    [self.window makeKeyAndVisible];
    [browse loadProfile:@{@"profile_index":@3, @"pin_enabled":@YES} generation:browse.generation];
    NSString *selection = self.sourceSettings.cloudSelection;
    BOOL requestsStarted = [browse.requestedLibrary isEqual:@3] && [browse.addonSelection isEqual:selection] &&
        [browse.pluginSelection isEqual:selection];
    if (!requestsStarted) {
        WriteResult(@"FAIL cloud-load did not start all profile requests independently");
        return;
    }
    self.sourceSettings.refreshCloudSources();
    BOOL skippedDuplicate = browse.addonReads == 1;
    browse.addonsFinished(@"Test réseau indisponible.");
    browse.pluginsFinished(nil);
    dispatch_async(dispatch_get_main_queue(), ^{
        Screen *sources = [[Screen alloc] initWithStyle:UITableViewStylePlain];
        sources.mode = @"sourcesSettings";
        sources.settings = self.sourceSettings;
        sources.cloudSelection = selection;
        [sources reloadSourcesSettings];
        NSDictionary *row = sources.rows.firstObject;
        if (!skippedDuplicate || ![row[@"action"] isEqual:@"refreshCloudSources"] ||
            ![row[@"detail"] isEqual:@"Test réseau indisponible."]) {
            WriteResult(@"FAIL cloud-load source refresh action or status unavailable after failure");
            return;
        }
        [sources tableView:sources.tableView didSelectRowAtIndexPath:[NSIndexPath indexPathForRow:0 inSection:0]];
        BOOL refreshed = self.sourceSettings.cloudSourcesRefreshing && browse.addonReads == 2 &&
            [browse.addonSelection isEqual:selection] && [browse.pluginSelection isEqual:selection];
        browse.addonsFinished(nil);
        browse.pluginsFinished(nil);
        WriteResult(refreshed ? @"PASS cloud-load starts each profile request independently and retries sources from settings" :
            @"FAIL cloud-load settings action did not refresh sources for the current profile");
    });
}

- (void)runRecommendations {
    [NSUserDefaults.standardUserDefaults setObject:@"fr" forKey:PreferredSourceLanguageKey];
    self.sourceSettings = [[Screen alloc] initWithStyle:UITableViewStylePlain];
    NSMutableArray *repositories = [NSMutableArray arrayWithArray:@[
        @{@"name":@"En français", @"url":@"https://french.example.invalid/manifest.json"},
        @{@"name":@"En anglais", @"url":@"https://other.example.invalid/manifest.json"}
    ]];
    for (NSUInteger index = 0; index < 7; index++) {
        [repositories addObject:@{@"name":@"Autre dépôt", @"url":
            [NSString stringWithFormat:@"https://fixture-%lu.example.invalid/manifest.json", (unsigned long)index]}];
    }
    self.sourceSettings.localPlugins = repositories;
    RecommendationSmokeScreen *screen = [[RecommendationSmokeScreen alloc] initWithStyle:UITableViewStylePlain];
    screen.settings = self.sourceSettings;
    screen.mode = @"recommendedSources";
    self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    self.window.rootViewController = [[UINavigationController alloc] initWithRootViewController:screen];
    [self.window makeKeyAndVisible];

    __block BOOL added = NO;
    NSTimeInterval deadline = NSProcessInfo.processInfo.systemUptime + 10;
    [NSTimer scheduledTimerWithTimeInterval:0.1 repeats:YES block:^(NSTimer *timer) {
        NSArray *names = [screen.rows valueForKey:@"name"];
        if (!added && [names containsObject:@"En français"] && ![names containsObject:@"En anglais"]) {
            NSUInteger index = [screen.rows indexOfObjectPassingTest:^BOOL(NSDictionary *row, NSUInteger idx, BOOL *stop) {
                return [row[@"action"] isEqual:@"addPlugin"];
            }];
            if (index != NSNotFound) {
                added = YES;
                [screen tableView:screen.tableView didSelectRowAtIndexPath:[NSIndexPath indexPathForRow:index inSection:0]];
            }
        } else if (added && [names containsObject:@"new.example.invalid"]) {
            [timer invalidate];
            BOOL saved = [[List([NSUserDefaults.standardUserDefaults objectForKey:LocalPluginsKey]) valueForKey:@"url"]
                containsObject:AddedRepository];
            BOOL enabled = [self.sourceSettings.enabledPluginURLs containsObject:AddedRepository];
            WriteResult(saved && !enabled ? @"PASS recommended-sources filters automatically and surfaces a new repository before authorization" :
                @"FAIL recommended-sources invalid persistence or authorization state");
        }
        if (NSProcessInfo.processInfo.systemUptime >= deadline && timer.valid) {
            [timer invalidate];
            WriteResult(@"FAIL recommended-sources did not surface the expected repositories");
        }
    }];
}

- (void)runStartupProfile {
    self.sourceSettings = [[Screen alloc] initWithStyle:UITableViewStylePlain];
    StartupProfileSmokeBrowse *library = [StartupProfileSmokeBrowse new];
    library.settings = self.sourceSettings;
    library.page = 2;
    BrowseTabs *root = [BrowseTabs new];
    root.viewControllers = @[
        [[UINavigationController alloc] initWithRootViewController:[UIViewController new]],
        [[UINavigationController alloc] initWithRootViewController:[UIViewController new]],
        [[UINavigationController alloc] initWithRootViewController:library],
        [[UINavigationController alloc] initWithRootViewController:[UIViewController new]]
    ];
    [root showPage:3];
    __weak BrowseTabs *weakRoot = root;
    __weak StartupProfileSmokeBrowse *weakLibrary = library;
    library.profilePickerRequested = ^{
        dispatch_async(dispatch_get_main_queue(), ^{
            BOOL opensBeforeHome = weakRoot.selectedIndex == 2;
            [weakLibrary completeStartupProfile];
            BOOL returnedHome = weakRoot.selectedIndex == 0;
            WriteResult(opensBeforeHome && returnedHome ?
                @"PASS startup-profile opens the picker and returns Home on completion" :
                @"FAIL startup-profile unexpected tab before or after selection");
        });
    };
    self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    self.window.rootViewController = root;
    [self.window makeKeyAndVisible];
    [root showStartupProfilePicker];
}

- (void)runSourcePlayback {
    self.sourceSettings = [[Screen alloc] initWithStyle:UITableViewStylePlain];
    SourcePlaybackSmokeScreen *sources = [[SourcePlaybackSmokeScreen alloc] initWithStyle:UITableViewStylePlain];
    sources.settings = self.sourceSettings;
    sources.title = @"Sources";
    sources.mode = @"streams";
    // A track makes the options button available. Selecting the row must still play directly.
    sources.addonSourceRows = @[@{@"name":BipBopName, @"action":@"play", @"url":AppleSampleStream,
        @"subtitles":@[@{@"lang":@"eng", @"url":@"https://example.invalid/fixture.vtt"}]}];
    [sources renderSources];
    self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    self.window.rootViewController = [[UINavigationController alloc] initWithRootViewController:sources];
    [self.window makeKeyAndVisible];
}

- (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)options {
    NSString *mode = NSProcessInfo.processInfo.arguments.lastObject;
    if ([mode isEqualToString:@"startup-profile"]) {
        [self runStartupProfile];
        return YES;
    }
    if ([mode isEqualToString:@"cloud-load"]) {
        [self runCloudLoad];
        return YES;
    }
    if ([mode isEqualToString:@"cloud-source-cache"]) {
        [self runCloudSourceCache];
        return YES;
    }
    if ([mode isEqualToString:@"recommended-sources"]) {
        [self runRecommendations];
        return YES;
    }
    if ([mode isEqualToString:@"sources-hls"]) {
        [self runSourcePlayback];
        return YES;
    }
    BOOL hls = [mode hasPrefix:@"hls-"];
    double seconds = [mode hasSuffix:@"seconds"] ? 8 : 0;
    double percent = [mode isEqual:@"percent"] ? 25 : 0;
    double expected = percent > 0 ? 5 : seconds;
    NSURL *url = hls ?
        [NSURL URLWithString:AppleSampleStream] :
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
