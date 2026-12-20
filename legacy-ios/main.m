// SPDX-License-Identifier: GPL-3.0-only
#import <UIKit/UIKit.h>
#import <AVKit/AVKit.h>
#import <AVFoundation/AVFoundation.h>
#import <MediaPlayer/MediaPlayer.h>
#import <objc/runtime.h>
#import "PluginLanguages.inc"

static NSString *Text(id object) {
    return [object isKindOfClass:NSString.class] ? object : @"";
}

static NSArray *List(id object) {
    return [object isKindOfClass:NSArray.class] ? object : @[];
}

static NSURL *HTTPS(NSString *value) {
    if (!value.length) return nil;
    NSURLComponents *parts = [NSURLComponents componentsWithString:value];
    if (![parts.scheme.lowercaseString isEqualToString:@"https"] || !parts.host.length ||
        parts.user || parts.password) return nil;
    return parts.URL;
}

static NSURL *AddonManifestURL(NSString *raw) {
    NSString *value = [raw stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if ([value.lowercaseString hasPrefix:@"stremio://"]) {
        value = [@"https://" stringByAppendingString:[value substringFromIndex:10]];
    }
    NSURL *url = HTTPS(value);
    if (!url || [url.lastPathComponent isEqual:@"manifest.json"]) return url;
    NSURLComponents *parts = [NSURLComponents componentsWithURL:url resolvingAgainstBaseURL:NO];
    if (parts.path.pathExtension.length) return url;
    parts.percentEncodedPath = [(parts.percentEncodedPath.length ? parts.percentEncodedPath : @"/")
        stringByAppendingPathComponent:@"manifest.json"];
    return parts.URL;
}

static NSURL *Resource(NSURL *manifest, NSString *kind, NSString *type, NSString *identifier) {
    NSURLComponents *parts = [NSURLComponents componentsWithURL:manifest resolvingAgainstBaseURL:NO];
    NSMutableCharacterSet *allowed = [NSCharacterSet.URLPathAllowedCharacterSet mutableCopy];
    [allowed removeCharactersInString:@"/%;?#"];
    NSString *encoded = [identifier stringByAddingPercentEncodingWithAllowedCharacters:allowed];
    if (!encoded.length || [identifier isEqualToString:@"."] || [identifier isEqualToString:@".."]) return nil;
    NSString *base = parts.percentEncodedPath.stringByDeletingLastPathComponent;
    if ([base isEqualToString:@"/"]) base = @"";
    parts.percentEncodedPath = [NSString stringWithFormat:@"%@/%@/%@/%@.json", base, kind, type, encoded];
    parts.fragment = nil;
    return parts.URL;
}

typedef void (^JSONResult)(NSDictionary *json);

static void GetJSON(NSURL *url, JSONResult completion) {
    if (!url) {
        completion(nil);
        return;
    }
    NSMutableURLRequest *request = [NSMutableURLRequest requestWithURL:url];
    request.timeoutInterval = 15;
    [request setValue:@"application/json" forHTTPHeaderField:@"Accept"];
    [[NSURLSession.sharedSession dataTaskWithRequest:request
        completionHandler:^(NSData *data, NSURLResponse *response, NSError *error) {
            NSHTTPURLResponse *http = (NSHTTPURLResponse *)response;
            id json = nil;
            if (!error && http.statusCode >= 200 && http.statusCode < 300 && data.length &&
                HTTPS(http.URL.absoluteString)) {
                json = [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL];
            }
            dispatch_async(dispatch_get_main_queue(), ^{
                completion([json isKindOfClass:NSDictionary.class] ? json : nil);
            });
    }] resume];
}

static BOOL MatchesPrefixes(id prefixes, NSString *identifier) {
    NSArray *values = List(prefixes);
    if (!values.count) return YES;
    for (id prefix in values) {
        if (Text(prefix).length && [identifier hasPrefix:prefix]) return YES;
    }
    return NO;
}

static BOOL ProvidesResource(NSDictionary *manifest, NSString *name, NSString *type, NSString *identifier) {
    for (id resource in List(manifest[@"resources"])) {
        if ([Text(resource) isEqualToString:name] &&
            [List(manifest[@"types"]) containsObject:type] &&
            MatchesPrefixes(manifest[@"idPrefixes"], identifier)) return YES;
        if (![resource isKindOfClass:NSDictionary.class]) continue;
        NSDictionary *rule = resource;
        if ([Text(rule[@"name"]) isEqualToString:name] &&
            [List(rule[@"types"] ?: manifest[@"types"]) containsObject:type] &&
            MatchesPrefixes(rule[@"idPrefixes"] ?: manifest[@"idPrefixes"], identifier)) return YES;
    }
    return NO;
}

static NSString *const ProgressKey = @"NuvioLocalProgress";
static NSString *const SavedTitles = @"NuvioSavedTitles";
static NSString *const AccountLinkKey = @"NuvioLocalAccountLink";
static NSString *const TraktProgressKey = @"NuvioLocalTraktProgress";
static NSString *const ResumeProviderKey = @"NuvioResumeProvider";
static NSString *const ResumeProviderDidChange = @"NuvioResumeProviderDidChange";
static NSString *const CloudLibraryDidUpdate = @"NuvioCloudLibraryDidUpdate";
static NSString *const CloudWatchedDidUpdate = @"NuvioCloudWatchedDidUpdate";
static NSString *const CloudBrowseDidUpdate = @"NuvioCloudBrowseDidUpdate";
static NSString *const CloudSourcesDidUpdate = @"NuvioCloudSourcesDidUpdate";
static NSString *const CloudSourcesCacheAccount = @"cloud-sources-cache";
static NSString *const WatchedTitlesKey = @"NuvioManuallyWatchedTitles";
static NSString *const LocalPluginsKey = @"NuvioLegacyPluginRepositories";
static NSString *const DisabledAddonsKey = @"NuvioLegacyDisabledAddonURLs";
static NSString *const SetupSeenKey = @"NuvioLegacySetupSeen";
static NSString *const PreferredSubtitleLanguageKey = @"NuvioLegacyPreferredSubtitleLanguage";
static NSString *const PreferredSourceLanguageKey = @"NuvioLegacyPreferredSourceLanguage";
static NSString *const OpenSubtitlesManifest = @"https://opensubtitles-v3.strem.io/manifest.json";
static NSString *const AppleSampleStream = @"https://devstreaming-cdn.apple.com/videos/streaming/examples/bipbop_16x9/bipbop_16x9_variant.m3u8";

static NSString *PreferredSubtitleLanguage(void) {
    NSString *configured = [NSUserDefaults.standardUserDefaults stringForKey:PreferredSubtitleLanguageKey];
    if (configured.length) return configured;
    return [NSLocale componentsFromLocaleIdentifier:NSLocale.preferredLanguages.firstObject ?: @"fr"][NSLocaleLanguageCode] ?: @"fr";
}

static NSString *PreferredSourceLanguage(void) {
    NSString *configured = [NSUserDefaults.standardUserDefaults stringForKey:PreferredSourceLanguageKey];
    return configured.length ? configured : PreferredSubtitleLanguage();
}

static NSString *WatchKey(NSDictionary *item) {
    return [NSString stringWithFormat:@"%@:%@", item[@"type"], item[@"id"]];
}

static NSString *NuvioSyncOrigin(void) {
    NSUserDefaults *defaults = NSUserDefaults.standardUserDefaults;
    NSString *origin = [defaults stringForKey:@"NuvioSyncClientID"];
    if (!origin.length) {
        origin = NSUUID.UUID.UUIDString;
        [defaults setObject:origin forKey:@"NuvioSyncClientID"];
    }
    return origin;
}
#import "Account.inc"
#import "PluginPermissions.inc"
#import "Downloads.inc"
#import "Trakt.inc"
#import "TraktResume.inc"
#import "Subtitles.inc"
#import "PlaybackStartup.inc"
#import "PluginSources.inc"
#import "TMDB.inc"
#import "ResumeHistory.inc"
#import "WatchedSelection.inc"
#import "PlayerControls.inc"

static NSString *const CatalogHost = @"https://v3-cinemeta.strem.io";

static BOOL UsesTraktResume(void) {
    return [[NSUserDefaults.standardUserDefaults stringForKey:ResumeProviderKey] isEqual:@"trakt"];
}

static NSURL *TitleMetadataURL(NSDictionary *item, NSArray *addons) {
    NSString *identifier = Text(item[@"id"]);
    NSString *type = Text(item[@"type"]);
    NSURL *manifest = HTTPS([CatalogHost stringByAppendingString:@"/manifest.json"]);
    if (![identifier hasPrefix:@"tt"]) {
        for (NSDictionary *addon in addons) {
            if (!ProvidesResource(addon[@"manifest"], @"meta", type, identifier)) continue;
            manifest = HTTPS(addon[@"url"]);
            break;
        }
    }
    return Resource(manifest, @"meta", type, identifier);
}

static NSArray<NSDictionary *> *SeasonRows(NSDictionary *metadata) {
    NSMutableDictionary<NSNumber *, NSMutableArray *> *seasons = [NSMutableDictionary dictionary];
    NSISO8601DateFormatter *releaseFormatter = [NSISO8601DateFormatter new];
    NSISO8601DateFormatter *fractionalReleaseFormatter = [NSISO8601DateFormatter new];
    fractionalReleaseFormatter.formatOptions = NSISO8601DateFormatWithInternetDateTime | NSISO8601DateFormatWithFractionalSeconds;
    NSDate *now = NSDate.date;
    for (id video in List(metadata[@"videos"])) {
        if (![video isKindOfClass:NSDictionary.class] || !Text(video[@"id"]).length) continue;
        NSNumber *season = [video[@"season"] isKindOfClass:NSNumber.class] ? video[@"season"] : @0;
        NSNumber *episode = [video[@"episode"] isKindOfClass:NSNumber.class] ? video[@"episode"] : nil;
        if (!seasons[season]) seasons[season] = [NSMutableArray array];
        NSString *name = [NSString stringWithFormat:@"Épisode %@  %@", episode ?: @"–", Text(video[@"title"])];
        NSString *released = Text(video[@"released"]);
        NSDate *release = released.length ? [releaseFormatter dateFromString:released] ?: [fractionalReleaseFormatter dateFromString:released] : nil;
        BOOL unreleased = release && [release compare:now] == NSOrderedDescending;
        [seasons[season] addObject:@{@"name":name, @"action":@"streams", @"id":video[@"id"], @"type":@"series",
            @"season":season, @"episode":episode ?: NSNull.null, @"unreleased":@(unreleased)}];
    }
    NSMutableArray *rows = [NSMutableArray array];
    for (NSNumber *season in [seasons.allKeys sortedArrayUsingSelector:@selector(compare:)]) {
        NSString *name = season.integerValue == 0 ? @"Épisodes spéciaux" : [NSString stringWithFormat:@"Saison %@", season];
        NSArray *episodes = seasons[season];
        [rows addObject:@{@"name":name, @"action":@"season", @"season":season, @"episodes":episodes,
            @"detail":[NSString stringWithFormat:@"%lu épisode(s)", (unsigned long)episodes.count]}];
    }
    return rows;
}

static NSDictionary *AddonFromManifest(NSURL *url, NSDictionary *manifest) {
    NSString *name = Text(manifest[@"name"]);
    if (!Text(manifest[@"id"]).length || !name.length) return nil;
    NSMutableDictionary *definition = [NSMutableDictionary dictionary];
    for (NSString *key in @[@"catalogs", @"resources", @"types", @"idPrefixes"]) {
        definition[key] = List(manifest[key]);
    }
    NSData *data = [NSJSONSerialization dataWithJSONObject:definition options:0 error:NULL];
    if (!data) return nil;
    return @{@"url":url.absoluteString, @"name":name, @"data":data, @"manifest":definition};
}

@interface ResumePlayer : NSObject
@property (strong) AVPlayer *player;
@property (copy) NSDictionary *media;
@property (copy) NSString *videoID;
@property (copy) NSString *progressKey;
@property (strong) id observer;
@property (copy) void (^syncProgress)(double elapsed, double duration);
@property (copy) void (^syncOnClose)(double elapsed, double duration);
@property double initialPosition;
@property double lastSentPosition;
@property BOOL playbackStarted;
@end
@implementation ResumePlayer
- (void)savePositionForClosing:(BOOL)closing {
    if (!self.playbackStarted || !self.media || !self.videoID.length) return;
    double seconds = CMTimeGetSeconds(self.player.currentTime);
    if (!isfinite(seconds) || seconds < 3 || fabs(seconds - self.initialPosition) < 1) return;
    double duration = CMTimeGetSeconds(self.player.currentItem.duration);
    NSUserDefaults *defaults = NSUserDefaults.standardUserDefaults;
    NSString *key = self.progressKey ?: ProgressKey;
    NSMutableDictionary *progress = [[defaults dictionaryForKey:key] mutableCopy] ?: [NSMutableDictionary dictionary];
    BOOL finished = isfinite(duration) && duration > 0 && seconds >= duration - 2;
    progress[self.videoID] = @{@"media":self.media, @"seconds":finished ? @0 : @(seconds), @"completed":@(finished), @"date":NSDate.date};
    [defaults setObject:progress forKey:key];
    if (closing && self.syncOnClose && fabs(seconds - self.initialPosition) >= 1 && isfinite(duration) && duration > 0) {
        self.syncOnClose(seconds, duration);
    }
    double change = fabs(seconds - self.lastSentPosition);
    if (self.syncProgress && isfinite(duration) && duration > 0 &&
        (change >= 30 || (change >= 1 && (closing || seconds >= duration - 2)))) {
        self.lastSentPosition = seconds;
        self.syncProgress(seconds, duration);
    }
}
- (void)dealloc {
    if (_observer) [self.player removeTimeObserver:_observer];
    [self savePositionForClosing:YES];
}
@end

@interface Screen : UITableViewController
@property (strong) DeviceLink *deviceLink;
@property (strong) OfflineDownload *offlineDownload;
@property (strong) TraktLogin *traktLogin;
@property (strong) TraktDeviceLink *traktDeviceLink;
@property (copy) NSDictionary *media;
@property (copy) NSString *videoID;
@property double resumeSeconds;
@property (copy) NSDictionary *subtitleSource;
@property (copy) NSString *resourceType;
@property BOOL subtitleLoading;
@property (copy) NSNumber *seasonNumber;
@property (copy) NSNumber *episodeNumber;
@property (copy) NSString *mode;
@property (copy) NSArray<NSDictionary *> *rows;
@property (copy) NSArray<NSDictionary *> *addons;
@property (copy) NSArray<NSDictionary *> *cloudAddons;
@property (copy) NSArray<NSDictionary *> *cloudPlugins;
@property (copy) void (^refreshCloudSources)(void);
@property (copy) NSString *cloudSourcesStatus;
@property (copy) NSString *cloudSourcesCacheScope;
@property BOOL cloudSourcesRefreshing;
@property (copy) NSArray<NSDictionary *> *localPlugins;
@property (strong) NSMutableSet<NSString *> *disabledAddonURLs;
@property (strong) NSMutableSet<NSString *> *enabledPluginURLs;
@property (strong) NSMutableDictionary<NSString *, NSSet<NSString *> *> *pluginHostPermissions;
@property (copy) NSArray<NSDictionary *> *cloudProgress;
@property (copy) NSString *cloudProgressRequest;
@property (copy) NSString *cloudProgressWritingSelection;
@property (copy) NSArray<NSDictionary *> *traktProgress;
@property (copy) NSArray<NSDictionary *> *cloudLibrary;
@property (strong) NSMutableSet<NSString *> *pendingCloudLibraryKeys;
@property NSUInteger cloudLibraryRevision;
@property (copy) NSDictionary<NSString *, NSDictionary *> *cloudWatched;
@property (copy) NSString *watchedSnapshotRequest;
@property (strong) NSDate *watchedSnapshotDate;
@property NSUInteger cloudWatchedRevision;
@property BOOL syncingWatched;
@property (copy) NSNumber *cloudProfile;
@property (copy) NSString *cloudSelection;
@property (copy) NSString *profileStorageScope;
@property (weak) Screen *settings;
@property (copy) NSString *status;
@property (copy) NSString *pluginSearchID;
@property (copy) NSArray *addonSourceRows;
@property (copy) NSArray *pluginSourceRows;
@property (copy) NSString *addonSourceStatus;
@property (copy) NSString *pluginSourceStatus;
@property (copy) NSArray<NSDictionary *> *seasons;
@property (copy) void (^selectPlayerEpisode)(NSDictionary *episode);
@property (copy) NSString *playingEpisodeID;
@property (copy) void (^finishSetup)(void);
@property (copy) void (^selectPlayerTrack)(NSDictionary *track);
@property (copy) NSArray<NSDictionary *> *scannedRepositories;
@property (copy) NSArray<NSDictionary *> *sourceManifests;
@property (copy) NSString *prioritySourceRepositoryURL;
@property NSUInteger sourceRepositoryOffset;
@property BOOL scanningSourceManifests;
@end

static BOOL SameSourceSession(Screen *screen, Screen *settings) {
    return screen && settings &&
        (screen.cloudSelection == settings.cloudSelection || [screen.cloudSelection isEqual:settings.cloudSelection]);
}

@implementation Screen

- (void)configureTrakt {
    if (self.traktDeviceLink || (self.traktLogin && !self.traktLogin.browserCallback)) return;
    if (ReadTraktSession()) {
        UIAlertController *menu = [UIAlertController alertControllerWithTitle:@"Compte Trakt"
            message:@"Ta liste de suivi est disponible dans Bibliothèque." preferredStyle:UIAlertControllerStyleAlert];
        [menu addAction:[UIAlertAction actionWithTitle:@"Fermer" style:UIAlertActionStyleCancel handler:nil]];
        [menu addAction:[UIAlertAction actionWithTitle:@"Déconnecter cet iPad de Trakt" style:UIAlertActionStyleDestructive
            handler:^(UIAlertAction *action) {
                if (SecItemDelete((__bridge CFDictionaryRef)TraktQuery()) != errSecSuccess) return;
                [NSUserDefaults.standardUserDefaults removeObjectForKey:TraktProgressKey];
                self.traktProgress = nil;
                [self reloadHome];
                [NSNotificationCenter.defaultCenter postNotificationName:ResumeProviderDidChange object:self];
            }]];
        [self presentViewController:menu animated:YES completion:nil];
        return;
    }

    NSString *configured = [NSUserDefaults.standardUserDefaults stringForKey:TraktClientStorageKey];
    NSString *instructions = [NSString stringWithFormat:
        @"Entre le Client ID de ton application de développement Trakt. Adresse de retour : %@.", TraktRedirectURI];
    UIAlertController *prompt = [UIAlertController alertControllerWithTitle:@"Associer Trakt" message:instructions
        preferredStyle:UIAlertControllerStyleAlert];
    [prompt addTextFieldWithConfigurationHandler:^(UITextField *field) {
        field.placeholder = @"Client ID Trakt";
        field.text = configured;
        field.autocorrectionType = UITextAutocorrectionTypeNo;
        field.autocapitalizationType = UITextAutocapitalizationTypeNone;
    }];
    __weak UIAlertController *weakPrompt = prompt;
    [prompt addAction:[UIAlertAction actionWithTitle:@"Fermer" style:UIAlertActionStyleCancel handler:nil]];
    void (^connect)(BOOL) = ^(BOOL device) {
        NSString *client = [weakPrompt.textFields.firstObject.text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
        id<UIViewControllerTransitionCoordinator> transition = weakPrompt.transitionCoordinator;
        void (^launch)(void) = ^{ [self startTrakt:client byDevice:device]; };
        if (![transition animateAlongsideTransition:nil completion:^(id<UIViewControllerTransitionCoordinatorContext> context) {
            launch();
        }]) dispatch_async(dispatch_get_main_queue(), launch);
    };
    [prompt addAction:[UIAlertAction actionWithTitle:@"Code sur un autre appareil" style:UIAlertActionStyleDefault handler:^(UIAlertAction *action) {
        connect(YES);
    }]];
    [prompt addAction:[UIAlertAction actionWithTitle:@"Connexion dans Safari" style:UIAlertActionStyleDefault handler:^(UIAlertAction *action) {
        connect(NO);
    }]];
    [self presentViewController:prompt animated:YES completion:nil];
}

- (void)startTrakt:(NSString *)client byDevice:(BOOL)device {
    NSCharacterSet *valid = [NSCharacterSet characterSetWithCharactersInString:@"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-"];
    if (!client.length || client.length > 128 || [client rangeOfCharacterFromSet:valid.invertedSet].location != NSNotFound) {
        [self notice:@"Entre un Client ID Trakt valide."];
        return;
    }
    [NSUserDefaults.standardUserDefaults setObject:client forKey:TraktClientStorageKey];
    if (device) {
        self.traktLogin = nil;
        self.traktDeviceLink = [TraktDeviceLink new];
        self.traktDeviceLink.client = client;
        self.traktDeviceLink.screen = self;
        __weak Screen *weakSelf = self;
        self.traktDeviceLink.finished = ^(NSString *message) {
            weakSelf.traktDeviceLink = nil;
            [weakSelf reloadHome];
            if (message.length && weakSelf.view.window) [weakSelf notice:message];
        };
        [self.traktDeviceLink start];
        return;
    }
    self.traktLogin = [TraktLogin new];
    self.traktLogin.window = self.view.window;
    __weak Screen *weakSelf = self;
    [self.traktLogin start:client completion:^(NSString *message) {
        weakSelf.traktLogin = nil;
        [weakSelf reloadHome];
        if (weakSelf.view.window) [weakSelf notice:message];
    }];
}

- (void)reloadDownloads {
    NSMutableArray *rows = [NSMutableArray array];
    for (id file in List([NSUserDefaults.standardUserDefaults objectForKey:OfflineVideos])) {
        if (![file isKindOfClass:NSDictionary.class]) continue;
        NSURL *url = OfflineFile(Text(file[@"file"]), NO);
        if (!url || ![NSFileManager.defaultManager fileExistsAtPath:url.path]) continue;
        NSMutableDictionary *row = [file mutableCopy];
        row[@"action"] = @"offline";
        [rows addObject:row];
    }
    [self updateRows:rows status:@"Aucun téléchargement sur cet iPad."];
}

- (void)downloadSource:(NSURL *)url title:(NSString *)title {
    if (self.offlineDownload) return;
    UIAlertController *prompt = [UIAlertController alertControllerWithTitle:@"Téléchargement"
        message:@"Garde Nuvio ouvert pendant le téléchargement." preferredStyle:UIAlertControllerStyleAlert];
    OfflineDownload *download = [OfflineDownload new];
    self.offlineDownload = download;
    __weak Screen *weakSelf = self;
    __weak UIAlertController *weakPrompt = prompt;
    __weak OfflineDownload *weakDownload = download;
    [prompt addAction:[UIAlertAction actionWithTitle:@"Annuler" style:UIAlertActionStyleCancel handler:^(UIAlertAction *action) {
        [weakDownload.task cancel];
    }]];
    download.progress = ^(double fraction) {
        weakPrompt.message = [NSString stringWithFormat:@"%.0f %% téléchargé", fraction * 100];
    };
    download.finished = ^(BOOL success) {
        Screen *screen = weakSelf;
        if (!screen) return;
        if (success) {
            NSMutableDictionary *entry = [@{@"file":weakDownload.identifier, @"name":title} mutableCopy];
            if (screen.media) entry[@"media"] = screen.media;
            if (screen.videoID) entry[@"videoID"] = screen.videoID;
            NSUserDefaults *defaults = NSUserDefaults.standardUserDefaults;
            NSMutableArray *files = [List([defaults objectForKey:OfflineVideos]) mutableCopy];
            [files insertObject:entry atIndex:0];
            [defaults setObject:files forKey:OfflineVideos];
        }
        screen.offlineDownload = nil;
        if (weakPrompt.presentingViewController && !weakPrompt.isBeingDismissed) {
            [weakPrompt dismissViewControllerAnimated:YES completion:^{
                [screen notice:success ? @"Vidéo disponible dans Téléchargements." : @"Téléchargement impossible."];
            }];
        }
    };
    [self presentViewController:prompt animated:YES completion:^{ [download start:url]; }];
}

- (BOOL)sourceHasSubtitles:(NSDictionary *)row {
    if (List(row[@"subtitles"]).count) return YES;
    for (NSDictionary *addon in self.addons) {
        if (self.videoID.length && SupportsSubtitles(addon[@"manifest"], self.resourceType ?: @"movie", self.videoID)) return YES;
    }
    return NO;
}

- (void)playSource:(NSDictionary *)row {
    NSURL *url = HTTPS(Text(row[@"url"]));
    if (!url) {
        [self notice:@"Cette source ne fournit pas de lien vidéo HTTPS valide."];
        return;
    }
    self.subtitleSource = row;
    [self play:url];
}

- (void)choosePlayback:(NSDictionary *)row {
    NSURL *url = HTTPS(Text(row[@"url"]));
    if (!url) { [self notice:@"Cette source ne fournit pas de lien vidéo HTTPS valide."]; return; }
    BOOL hasSubtitles = [self sourceHasSubtitles:row];
    if (!CanDownload(url) && !hasSubtitles) { [self playSource:row]; return; }
    UIAlertController *menu = [UIAlertController alertControllerWithTitle:@"Source vidéo"
        message:nil preferredStyle:UIAlertControllerStyleAlert];
    [menu addAction:[UIAlertAction actionWithTitle:@"Regarder" style:UIAlertActionStyleDefault handler:^(UIAlertAction *action) {
        [self playSource:row];
    }]];
    if (hasSubtitles) {
        [menu addAction:[UIAlertAction actionWithTitle:@"Choisir les sous-titres" style:UIAlertActionStyleDefault handler:^(UIAlertAction *action) {
            [self openSubtitleChoices:row];
        }]];
    }
    if (CanDownload(url)) {
        [menu addAction:[UIAlertAction actionWithTitle:@"Télécharger" style:UIAlertActionStyleDefault handler:^(UIAlertAction *action) {
            dispatch_async(dispatch_get_main_queue(), ^{ [self downloadSource:url title:self.media[@"name"] ?: row[@"name"]]; });
        }]];
    }
    [menu addAction:[UIAlertAction actionWithTitle:@"Annuler" style:UIAlertActionStyleCancel handler:nil]];
    [self presentViewController:menu animated:YES completion:nil];
}

- (void)openSubtitleChoices:(NSDictionary *)source {
    Screen *screen = [self openScreen:@"Sous-titres" mode:@"subtitles"];
    screen.subtitleSource = source;
    screen.media = self.media;
    screen.videoID = self.videoID;
    screen.resourceType = self.resourceType;
    screen.seasonNumber = self.seasonNumber;
    screen.episodeNumber = self.episodeNumber;
    screen.resumeSeconds = self.resumeSeconds;
    [self collectSubtitleChoices:source done:^(NSArray *tracks) {
        NSMutableArray *ordered = [NSMutableArray arrayWithObject:@{@"name":@"Regarder sans sous-titres", @"action":@"playWithoutSubtitle"}];
        [ordered addObjectsFromArray:tracks];
        if (!tracks.count) [ordered addObject:@{@"name":@"Aucun sous-titre proposé pour cette source."}];
        [screen updateRows:ordered status:nil];
    }];
}

- (void)collectSubtitleChoices:(NSDictionary *)source done:(void (^)(NSArray *))done {
    NSMutableArray *tracks = [NSMutableArray array];
    NSMutableSet *seen = [NSMutableSet set];
    CollectSubtitleRows(tracks, seen, source[@"subtitles"], @"Fournis par la source vidéo");
    dispatch_group_t group = dispatch_group_create();
    NSString *type = self.resourceType ?: @"movie";
    for (NSDictionary *addon in self.addons) {
        if (!self.videoID.length || !SupportsSubtitles(addon[@"manifest"], type, self.videoID)) continue;
        dispatch_group_enter(group);
        NSURL *manifest = HTTPS(addon[@"url"]);
        NSURL *resource = SubtitleResource(manifest, type, self.videoID, source);
        GetJSON(resource, ^(NSDictionary *response) {
            if (!List(response[@"subtitles"]).count && ![resource isEqual:Resource(manifest, @"subtitles", type, self.videoID)]) {
                GetJSON(Resource(manifest, @"subtitles", type, self.videoID), ^(NSDictionary *fallback) {
                    CollectSubtitleRows(tracks, seen, fallback[@"subtitles"], addon[@"name"]);
                    dispatch_group_leave(group);
                });
            } else {
                CollectSubtitleRows(tracks, seen, response[@"subtitles"], addon[@"name"]);
                dispatch_group_leave(group);
            }
        });
    }
    dispatch_group_notify(group, dispatch_get_main_queue(), ^{
        NSString *language = PreferredSubtitleLanguage();
        NSIndexSet *preferred = [tracks indexesOfObjectsPassingTest:^BOOL(NSDictionary *track, NSUInteger index, BOOL *stop) {
            return [PluginLanguageCode(track[@"language"]) isEqual:PluginLanguageCode(language)];
        }];
        NSMutableArray *ordered = [[tracks objectsAtIndexes:preferred] mutableCopy];
        NSMutableArray *others = [tracks mutableCopy];
        [others removeObjectsAtIndexes:preferred];
        [ordered addObjectsFromArray:others];
        done(ordered);
    });
}

- (void)playWithSubtitle:(NSURL *)subtitle {
    if (!subtitle || self.subtitleLoading) return;
    self.subtitleLoading = YES;
    self.tableView.userInteractionEnabled = NO;
    DownloadSubtitle(subtitle, ^(NSArray *cues) {
        self.subtitleLoading = NO;
        self.tableView.userInteractionEnabled = YES;
        if (self.navigationController.topViewController != self || !self.view.window) return;
        if (cues.count) [self play:HTTPS(self.subtitleSource[@"url"]) cues:cues];
        else [self notice:@"Ce sous-titre est indisponible ou illisible. Essaie une autre piste SRT ou WebVTT."];
    });
}

- (BOOL)cloudLibraryContains:(NSDictionary *)item {
    NSString *key = WatchKey(item);
    for (NSDictionary *entry in self.settings.cloudLibrary) {
        if ([WatchKey(entry) isEqual:key]) return YES;
    }
    return NO;
}

- (void)updateCloudLibraryButton {
    NSMutableArray *rows = [self.rows mutableCopy];
    for (NSUInteger index = 0; index < rows.count; index++) {
        NSDictionary *row = rows[index];
        if (![row[@"action"] isEqual:@"cloudBookmark"]) continue;
        NSMutableDictionary *updated = [row mutableCopy];
        BOOL stored = [self cloudLibraryContains:row[@"item"]];
        updated[@"name"] = stored ? @"Retirer de Nuvio Cloud" : @"Enregistrer dans Nuvio Cloud";
        NSString *key = WatchKey(row[@"item"]);
        if ([self.settings.pendingCloudLibraryKeys containsObject:key]) updated[@"detail"] = @"Synchronisation…";
        else if (!self.settings.cloudLibrary) updated[@"detail"] = @"Bibliothèque Cloud indisponible";
        else [updated removeObjectForKey:@"detail"];
        rows[index] = updated;
        [self updateRows:rows status:self.status];
        return;
    }
}

- (void)toggleCloudLibraryItem:(NSDictionary *)item {
    Screen *settings = self.settings;
    if (!settings.cloudProfile || ![self.cloudSelection isEqual:settings.cloudSelection] || !AccountConnected()) {
        [self notice:@"Choisis de nouveau un profil dans Bibliothèque."];
        return;
    }
    if (!settings.cloudLibrary) {
        [self notice:@"Ouvre Bibliothèque pour actualiser les titres de ce profil."];
        return;
    }
    NSString *key = WatchKey(item);
    if ([settings.pendingCloudLibraryKeys containsObject:key]) return;
    if (!settings.pendingCloudLibraryKeys) settings.pendingCloudLibraryKeys = [NSMutableSet set];
    [settings.pendingCloudLibraryKeys addObject:key];
    [self updateCloudLibraryButton];
    BOOL removing = [self cloudLibraryContains:item];
    NSMutableDictionary *entry = [@{@"content_id":item[@"id"], @"content_type":item[@"type"], @"name":item[@"name"],
        @"added_at":@((long long)(NSDate.date.timeIntervalSince1970 * 1000))} mutableCopy];
    for (NSString *key in @[@"poster", @"background", @"description"]) {
        if (Text(item[key]).length) entry[key] = item[key];
    }
    if (Text(item[@"releaseInfo"]).length) entry[@"release_info"] = item[@"releaseInfo"];
    NSString *selection = self.cloudSelection;
    NSDictionary *identity = @{@"content_id":item[@"id"], @"content_type":item[@"type"]};
    ProfileRequest(removing ? @"sync_delete_library_items" : @"sync_push_library_items",
        @{@"p_profile_id":settings.cloudProfile, (removing ? @"p_keys" : @"p_items") : @[(removing ? identity : entry)],
          @"p_origin_client_id":NuvioSyncOrigin()}, ^(id result) {
        if (![selection isEqual:settings.cloudSelection]) return;
        [settings.pendingCloudLibraryKeys removeObject:key];
        if (result) {
            NSMutableArray *items = [NSMutableArray array];
            if (!removing) [items addObject:item];
            for (NSDictionary *saved in settings.cloudLibrary) {
                if (![WatchKey(saved) isEqual:key]) [items addObject:saved];
            }
            settings.cloudLibrary = items;
            settings.cloudLibraryRevision++;
        }
        [NSNotificationCenter.defaultCenter postNotificationName:CloudLibraryDidUpdate object:settings];
        if (!result && self.view.window) [self notice:@"La bibliothèque Cloud n’a pas pu être mise à jour."];
    });
}

- (void)resetCloudWatched {
    self.cloudWatched = nil;
    self.watchedSnapshotRequest = nil;
    self.watchedSnapshotDate = nil;
    self.syncingWatched = NO;
    self.cloudWatchedRevision++;
}

- (void)loadCloudWatchedPage:(NSUInteger)page items:(NSMutableDictionary *)items request:(NSString *)request
    revision:(NSUInteger)revision {
    NSNumber *profile = self.cloudProfile;
    ProfileRequest(@"sync_pull_watched_items", @{@"p_profile_id":profile, @"p_page":@(page), @"p_page_size":@100}, ^(id result) {
        if (![self.watchedSnapshotRequest isEqual:request]) return;
        if (revision != self.cloudWatchedRevision) {
            self.watchedSnapshotRequest = nil;
            self.watchedSnapshotDate = nil;
            [self refreshCloudWatched];
            return;
        }
        if ([result isKindOfClass:NSArray.class]) {
            for (id row in result) {
                if (![row isKindOfClass:NSDictionary.class]) continue;
                NSDictionary *entry = WatchedEntry(Text(row[@"content_id"]), Text(row[@"content_type"]),
                    Text(row[@"title"]), row[@"season"], row[@"episode"]);
                if (entry) items[WatchedEntryKey(entry)] = entry;
            }
            if ([result count] == 100) {
                [self loadCloudWatchedPage:page + 1 items:items request:request revision:revision];
                return;
            }
            self.cloudWatched = items;
            self.watchedSnapshotDate = NSDate.date;
        }
        self.watchedSnapshotRequest = nil;
        [NSNotificationCenter.defaultCenter postNotificationName:CloudWatchedDidUpdate object:self];
    });
}

- (void)refreshCloudWatched {
    if (!self.cloudProfile || !AccountConnected() || self.watchedSnapshotRequest || self.syncingWatched) return;
    if (self.watchedSnapshotDate && [NSDate.date timeIntervalSinceDate:self.watchedSnapshotDate] < 60) return;
    self.watchedSnapshotRequest = NSUUID.UUID.UUIDString;
    [self loadCloudWatchedPage:1 items:[NSMutableDictionary dictionary] request:self.watchedSnapshotRequest
        revision:self.cloudWatchedRevision];
}

- (NSArray *)watchedTargets:(NSDictionary *)item {
    NSString *identifier = Text(item[@"id"]);
    NSString *type = Text(item[@"type"]);
    NSString *title = Text(item[@"name"]);
    if ([type isEqual:@"movie"]) {
        NSDictionary *entry = WatchedEntry(identifier, type, title, nil, nil);
        return entry ? @[entry] : @[];
    }
    NSMutableArray *targets = [NSMutableArray array];
    for (NSDictionary *section in self.seasons) {
        if ([section[@"season"] integerValue] <= 0) continue;
        for (NSDictionary *episode in List(section[@"episodes"])) {
            if ([episode[@"unreleased"] boolValue]) continue;
            NSDictionary *entry = WatchedEntry(identifier, type, title, episode[@"season"], episode[@"episode"]);
            if (entry) [targets addObject:entry];
        }
    }
    return MissingWatchedEntries(targets, nil);
}

- (void)updateCloudWatchedButton {
    if (!self.cloudSelection.length) return;
    NSMutableArray *rows = [self.rows mutableCopy];
    for (NSUInteger index = 0; index < rows.count; index++) {
        NSDictionary *row = rows[index];
        if (![row[@"action"] isEqual:@"toggleWatched"]) continue;
        NSArray *targets = [self watchedTargets:row[@"item"]];
        NSDictionary *known = self.settings.cloudWatched;
        NSUInteger remaining = MissingWatchedEntries(targets, known).count;
        NSMutableDictionary *updated = [row mutableCopy];
        updated[@"name"] = @"Marquer comme déjà vu";
        if (targets.count && !remaining) updated[@"name"] = @"Déjà vu · Retirer le marquage";
        else if (remaining < targets.count) updated[@"name"] = @"Gérer les épisodes vus";
        if (self.settings.syncingWatched) updated[@"detail"] = @"Synchronisation…";
        else if (![self.cloudSelection isEqual:self.settings.cloudSelection]) updated[@"detail"] = @"Le profil a changé";
        else if (!targets.count) updated[@"detail"] = @"Aucun épisode disponible à marquer";
        else if (!known) updated[@"detail"] = self.settings.watchedSnapshotRequest ? @"Chargement de l’historique…" : @"Historique indisponible · toucher pour réessayer";
        else if (targets.count > 1) updated[@"detail"] = [NSString stringWithFormat:@"%lu/%lu épisodes sortis vus · Nuvio Cloud",
            (unsigned long)(targets.count - remaining), (unsigned long)targets.count];
        else updated[@"detail"] = @"Nuvio Cloud";
        rows[index] = updated;
        [self updateRows:rows status:self.status];
        return;
    }
}

- (void)applyWatchedBatch:(NSArray *)targets offset:(NSUInteger)offset removing:(BOOL)removing selection:(NSString *)selection {
    Screen *settings = self.settings;
    if (![selection isEqual:settings.cloudSelection]) return;
    NSArray *batch = [targets subarrayWithRange:NSMakeRange(offset, MIN(50, targets.count - offset))];
    NSMutableArray *payload = [NSMutableArray array];
    NSNumber *now = @((long long)(NSDate.date.timeIntervalSince1970 * 1000));
    for (NSDictionary *entry in batch) {
        if (removing) [payload addObject:WatchedDeletionKey(entry)];
        else {
            NSMutableDictionary *record = [entry mutableCopy];
            record[@"watched_at"] = now;
            [payload addObject:record];
        }
    }
    ProfileRequest(removing ? @"sync_delete_watched_items" : @"sync_push_watched_items",
        @{@"p_profile_id":settings.cloudProfile, (removing ? @"p_keys" : @"p_items") : payload,
          @"p_origin_client_id":NuvioSyncOrigin()}, ^(id result) {
        if (![selection isEqual:settings.cloudSelection]) return;
        if (result) {
            NSMutableDictionary *known = [settings.cloudWatched mutableCopy] ?: [NSMutableDictionary dictionary];
            for (NSDictionary *entry in batch) {
                NSString *key = WatchedEntryKey(entry);
                if (removing) [known removeObjectForKey:key];
                else known[key] = entry;
            }
            settings.cloudWatched = known;
            settings.cloudWatchedRevision++;
            if (offset + batch.count < targets.count) {
                [self applyWatchedBatch:targets offset:offset + batch.count removing:removing selection:selection];
                return;
            }
        }
        settings.syncingWatched = NO;
        if (!result) {
            settings.watchedSnapshotDate = nil;
            if (self.view.window) [self notice:@"La synchronisation s’est interrompue. Tu peux reprendre depuis cette fiche."];
            [settings refreshCloudWatched];
        }
        [NSNotificationCenter.defaultCenter postNotificationName:CloudWatchedDidUpdate object:settings];
    });
}

- (void)toggleCloudWatched:(NSDictionary *)item {
    Screen *settings = self.settings;
    NSString *selection = self.cloudSelection;
    if (![selection isEqual:settings.cloudSelection] || !AccountConnected()) {
        [self notice:@"Choisis de nouveau un profil dans Bibliothèque."];
        return;
    }
    if (settings.syncingWatched) return;
    if (!settings.cloudWatched) {
        [settings refreshCloudWatched];
        [self updateCloudWatchedButton];
        return;
    }
    NSArray *targets = [self watchedTargets:item];
    if (!targets.count) return;
    NSArray *missing = MissingWatchedEntries(targets, settings.cloudWatched);
    NSMutableArray *known = [NSMutableArray array];
    for (NSDictionary *entry in targets) {
        if (settings.cloudWatched[WatchedEntryKey(entry)]) [known addObject:entry];
    }
    void (^apply)(BOOL) = ^(BOOL removing) {
        if (![selection isEqual:settings.cloudSelection] || settings.syncingWatched) return;
        settings.syncingWatched = YES;
        settings.watchedSnapshotRequest = nil;
        [NSNotificationCenter.defaultCenter postNotificationName:CloudWatchedDidUpdate object:settings];
        [self applyWatchedBatch:removing ? known : missing offset:0 removing:removing selection:selection];
    };
    if (!known.count) { apply(NO); return; }
    NSString *message = targets.count > 1 ? @"Tu peux compléter ou retirer le marquage des épisodes sortis pour ce profil." :
        @"Ce titre sera retiré de l’historique de ce profil.";
    UIAlertController *confirm = [UIAlertController alertControllerWithTitle:@"Marquage « Déjà vu »"
        message:message preferredStyle:UIAlertControllerStyleAlert];
    [confirm addAction:[UIAlertAction actionWithTitle:@"Annuler" style:UIAlertActionStyleCancel handler:nil]];
    if (missing.count) {
        [confirm addAction:[UIAlertAction actionWithTitle:@"Marquer les épisodes restants" style:UIAlertActionStyleDefault
            handler:^(UIAlertAction *action) { apply(NO); }]];
    }
    [confirm addAction:[UIAlertAction actionWithTitle:@"Retirer le marquage" style:UIAlertActionStyleDestructive
        handler:^(UIAlertAction *action) { apply(YES); }]];
    [self presentViewController:confirm animated:YES completion:nil];
}

- (void)viewDidLoad {
    [super viewDidLoad];
    if ([self.mode isEqual:@"details"] && self.settings) {
        [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(cloudLibraryChanged:)
            name:CloudLibraryDidUpdate object:self.settings];
        [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(cloudWatchedChanged:)
            name:CloudWatchedDidUpdate object:self.settings];
    }
    if ([self.mode isEqual:@"sourcesSettings"] && self.settings) {
        [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(cloudSourcesChanged:)
            name:CloudSourcesDidUpdate object:self.settings];
    }
    self.tableView.backgroundColor = UIColor.blackColor;
    self.tableView.separatorColor = [UIColor colorWithWhite:0.19 alpha:1];
    self.tableView.tableFooterView = [UIView new];
    self.tableView.rowHeight = 62;
    if ([self.mode isEqualToString:@"home"]) {
        self.navigationItem.rightBarButtonItem = [[UIBarButtonItem alloc]
            initWithBarButtonSystemItem:UIBarButtonSystemItemAdd target:self action:@selector(addAddon)];
        [self reloadHome];
    }
}
- (void)viewWillAppear:(BOOL)animated {
    [super viewWillAppear:animated];
    if ([self.mode isEqual:@"setup"]) [self reloadSetup];
    else if ([self.mode isEqual:@"sourcesSettings"]) [self reloadSourcesSettings];
    else if ([self.mode isEqual:@"recommendedSources"]) {
        NSArray *repositories = [self recommendationRepositories];
        if ((repositories.count || self.scannedRepositories.count) &&
            ![self.scannedRepositories isEqualToArray:repositories]) [self scanSourceLanguages];
        else [self reloadRecommendedSources];
    }
}
- (void)cloudLibraryChanged:(NSNotification *)notification {
    [self updateCloudLibraryButton];
}
- (void)cloudWatchedChanged:(NSNotification *)notification {
    [self updateCloudWatchedButton];
}
- (void)cloudSourcesChanged:(NSNotification *)notification {
    [self reloadSourcesSettings];
}
- (CGFloat)tableView:(UITableView *)table heightForRowAtIndexPath:(NSIndexPath *)index {
    NSDictionary *row = index.row < self.rows.count ? self.rows[index.row] : nil;
    return row && !row[@"action"] ? UITableViewAutomaticDimension : 62;
}
- (BOOL)tableView:(UITableView *)table canEditRowAtIndexPath:(NSIndexPath *)index {
    return [self.mode isEqual:@"downloads"] && index.row < self.rows.count;
}
- (void)tableView:(UITableView *)table commitEditingStyle:(UITableViewCellEditingStyle)style forRowAtIndexPath:(NSIndexPath *)index {
    if (style != UITableViewCellEditingStyleDelete || ![self tableView:table canEditRowAtIndexPath:index]) return;
    NSString *identifier = self.rows[index.row][@"file"];
    NSURL *file = OfflineFile(identifier, NO);
    if (!file || ![NSFileManager.defaultManager removeItemAtURL:file error:NULL]) {
        [self notice:@"Impossible de supprimer cette vidéo."];
        return;
    }
    NSUserDefaults *defaults = NSUserDefaults.standardUserDefaults;
    NSArray *files = List([defaults objectForKey:OfflineVideos]);
    NSIndexSet *remaining = [files indexesOfObjectsPassingTest:^BOOL(id item, NSUInteger idx, BOOL *stop) {
        return [item isKindOfClass:NSDictionary.class] && ![item[@"file"] isEqual:identifier];
    }];
    [defaults setObject:[files objectsAtIndexes:remaining] forKey:OfflineVideos];
    [self reloadDownloads];
}

- (void)updateRows:(NSArray<NSDictionary *> *)rows status:(NSString *)status {
    self.rows = rows;
    self.status = status;
    [self.tableView reloadData];
}

- (void)reloadHome {
    NSArray *rows = @[
        @{@"name":@"Compte Nuvio", @"detail":AccountConnected() ? @"Appareil associé" : @"Associer cet iPad", @"action":@"account"},
        @{@"name":@"Trakt", @"detail":ReadTraktSession() ? @"Compte connecté" : @"Associer un compte", @"action":@"trakt"},
        @{@"name":@"Progression de visionnage", @"detail":UsesTraktResume() ? @"Trakt" : @"Nuvio", @"action":@"resumeProvider"},
        @{@"name":@"Extensions et plugins", @"detail":@"Ajouter, activer et désactiver les sources", @"action":@"cloudProviders"},
        @{@"name":@"Configuration rapide", @"detail":@"Compte, catalogues et sous-titres", @"action":@"setup"},
        @{@"name":@"Téléchargements", @"detail":@"Vidéos disponibles hors connexion", @"action":@"downloads"},
        @{@"name":@"Ouvrir une vidéo HTTPS", @"detail":@"Lien direct MP4 ou HLS", @"action":@"video"}
    ];
    [self updateRows:rows status:nil];
}

- (void)chooseResumeProvider {
    UIAlertController *alert = [UIAlertController alertControllerWithTitle:@"Progression de visionnage"
        message:@"Cette source alimente « Continuer à regarder » et la reprise de lecture." preferredStyle:UIAlertControllerStyleAlert];
    for (NSString *provider in @[@"Nuvio", @"Trakt"]) {
        [alert addAction:[UIAlertAction actionWithTitle:provider style:UIAlertActionStyleDefault handler:^(UIAlertAction *action) {
            [NSUserDefaults.standardUserDefaults setObject:provider.lowercaseString forKey:ResumeProviderKey];
            [self reloadHome];
            [NSNotificationCenter.defaultCenter postNotificationName:ResumeProviderDidChange object:self];
        }]];
    }
    [alert addAction:[UIAlertAction actionWithTitle:@"Annuler" style:UIAlertActionStyleCancel handler:nil]];
    [self presentViewController:alert animated:YES completion:nil];
}

- (NSString *)permissionScope {
    return self.cloudProfile ? [NSString stringWithFormat:@"profile:%@", self.cloudProfile] : @"guest";
}

- (void)restorePluginPermissions {
    NSDictionary *scope = ReadPluginPermissions()[[self permissionScope]];
    self.enabledPluginURLs = [NSMutableSet set];
    self.pluginHostPermissions = [NSMutableDictionary dictionary];
    for (id url in List(scope[@"enabled"])) {
        if (HTTPS(Text(url))) [self.enabledPluginURLs addObject:url];
    }
    NSDictionary *stored = [scope[@"hosts"] isKindOfClass:NSDictionary.class] ? scope[@"hosts"] : @{};
    for (NSString *url in self.enabledPluginURLs) {
        NSMutableSet *hosts = [NSMutableSet set];
        for (id host in List(stored[url])) if (Text(host).length) [hosts addObject:host];
        if (hosts.count) self.pluginHostPermissions[url] = hosts;
    }
}

- (BOOL)persistPluginPermissions {
    NSMutableDictionary *permissions = ReadPluginPermissions();
    NSMutableDictionary *hosts = [NSMutableDictionary dictionary];
    for (NSString *url in self.enabledPluginURLs) {
        if (self.pluginHostPermissions[url].count) hosts[url] = self.pluginHostPermissions[url].allObjects;
    }
    permissions[[self permissionScope]] = @{@"enabled":self.enabledPluginURLs.allObjects ?: @[], @"hosts":hosts};
    return WritePluginPermissions(permissions);
}

- (void)notice:(NSString *)message {
    UIAlertController *alert = [UIAlertController alertControllerWithTitle:@"Nuvio Legacy"
        message:message preferredStyle:UIAlertControllerStyleAlert];
    [alert addAction:[UIAlertAction actionWithTitle:@"OK" style:UIAlertActionStyleCancel handler:nil]];
    [self presentViewController:alert animated:YES completion:nil];
}

- (void)askURL:(NSString *)title placeholder:(NSString *)placeholder addon:(BOOL)addon submit:(void (^)(NSURL *))submit {
    UIAlertController *alert = [UIAlertController alertControllerWithTitle:title
        message:nil preferredStyle:UIAlertControllerStyleAlert];
    [alert addTextFieldWithConfigurationHandler:^(UITextField *field) {
        field.placeholder = placeholder;
        field.keyboardType = UIKeyboardTypeURL;
        field.autocapitalizationType = UITextAutocapitalizationTypeNone;
        field.autocorrectionType = UITextAutocorrectionTypeNo;
    }];
    [alert addAction:[UIAlertAction actionWithTitle:@"Annuler" style:UIAlertActionStyleCancel handler:nil]];
    __weak Screen *weakSelf = self;
    __weak UIAlertController *weakAlert = alert;
    [alert addAction:[UIAlertAction actionWithTitle:@"Ouvrir" style:UIAlertActionStyleDefault
        handler:^(UIAlertAction *action) {
            NSString *input = [weakAlert.textFields.firstObject.text
                stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
            NSURL *url = addon ? AddonManifestURL(input ?: @"") : HTTPS(input ?: @"");
            // Wait for the text prompt to dismiss before presenting another controller.
            id<UIViewControllerTransitionCoordinator> transition = weakAlert.transitionCoordinator;
            void (^finish)(void) = ^{
                if (url) submit(url);
                else [weakSelf notice:@"Entre une adresse HTTPS valide."];
            };
            if (![transition animateAlongsideTransition:nil completion:
                ^(id<UIViewControllerTransitionCoordinatorContext> context) { finish(); }]) {
                dispatch_async(dispatch_get_main_queue(), finish);
            }
    }]];
    [self presentViewController:alert animated:YES completion:nil];
}

- (void)saveAddons {
    NSMutableArray *saved = [NSMutableArray arrayWithCapacity:self.addons.count];
    for (NSDictionary *addon in self.addons) {
        [saved addObject:@{@"url": addon[@"url"], @"name": addon[@"name"], @"data": addon[@"data"]}];
    }
    [NSUserDefaults.standardUserDefaults setObject:saved forKey:@"NuvioLegacyAddons"];
    [self reloadHome];
}

- (NSArray<NSDictionary *> *)allAddons {
    NSMutableArray *addons = [NSMutableArray arrayWithArray:self.addons ?: @[]];
    NSMutableSet *urls = [NSMutableSet setWithArray:[self.addons valueForKey:@"url"] ?: @[]];
    for (NSDictionary *addon in self.cloudAddons) {
        if ([urls containsObject:addon[@"url"]]) continue;
        [addons addObject:addon];
        [urls addObject:addon[@"url"]];
    }
    return addons;
}

- (NSArray<NSDictionary *> *)playbackAddons {
    NSMutableArray *active = [NSMutableArray array];
    for (NSDictionary *addon in [self allAddons]) {
        if (![self.disabledAddonURLs containsObject:addon[@"url"]]) [active addObject:addon];
    }
    return active;
}

- (NSArray<NSDictionary *> *)allPlugins {
    NSMutableArray *plugins = [NSMutableArray arrayWithArray:self.localPlugins ?: @[]];
    NSMutableSet *urls = [NSMutableSet setWithArray:[self.localPlugins valueForKey:@"url"] ?: @[]];
    for (NSDictionary *plugin in self.cloudPlugins) {
        if ([urls containsObject:plugin[@"url"]]) continue;
        [plugins addObject:plugin];
        [urls addObject:plugin[@"url"]];
    }
    return plugins;
}

- (void)reloadSourcesSettings {
    Screen *settings = self.settings;
    if (!SameSourceSession(self, settings)) {
        [self updateRows:@[] status:@"Le profil a changé. Rouvre cet écran pour voir ses sources."];
        return;
    }
    NSMutableArray *rows = [NSMutableArray arrayWithArray:@[
        @{@"name":@"Sources recommandées", @"detail":@"Trouver les dépôts dans ta langue", @"action":@"recommendedSources"},
        @{@"name":@"Ajouter une extension", @"detail":@"Adresse du manifeste Stremio", @"action":@"addAddon"},
        @{@"name":@"Ajouter un dépôt de plugins", @"detail":@"Adresse du manifeste Nuvio", @"action":@"addPlugin"}
    ]];
    if (settings.refreshCloudSources) {
        NSString *status = settings.cloudSourcesStatus ?: @"Retrouve les sources modifiées sur un autre appareil.";
        [rows insertObject:settings.cloudSourcesRefreshing ? @{@"name":@"Actualisation des sources Cloud…"} :
            @{@"name":@"Actualiser les sources Nuvio Cloud", @"detail":status, @"action":@"refreshCloudSources"} atIndex:0];
    }
    NSArray *localAddons = [settings.addons valueForKey:@"url"];
    for (NSDictionary *addon in [settings allAddons]) {
        NSString *url = addon[@"url"];
        BOOL local = [localAddons containsObject:url];
        BOOL enabled = ![settings.disabledAddonURLs containsObject:url];
        NSString *detail = [NSString stringWithFormat:@"Extension %@ · %@", local ? @"sur cet iPad" : @"Cloud",
            enabled ? @"active" : @"désactivée"];
        [rows addObject:@{@"name":addon[@"name"], @"detail":detail, @"action":@"addon", @"manifestURL":url, @"local":@(local)}];
    }
    NSArray *localPlugins = [settings.localPlugins valueForKey:@"url"];
    for (NSDictionary *plugin in [settings allPlugins]) {
        BOOL enabled = [settings.enabledPluginURLs containsObject:plugin[@"url"]];
        BOOL local = [localPlugins containsObject:plugin[@"url"]];
        NSString *detail = [NSString stringWithFormat:@"Plugin %@ · %@", local ? @"sur cet iPad" : @"Cloud",
            enabled ? @"autorisé sur cet iPad" : @"désactivé"];
        [rows addObject:@{@"name":plugin[@"name"], @"detail":detail, @"local":@(local),
            @"action":@"authorizePlugin", @"plugin":plugin}];
    }
    [self updateRows:rows status:nil];
}

- (void)showSourcesSettings {
    Screen *screen = [self makeScreen:@"Extensions et plugins" mode:@"sourcesSettings"];
    screen.settings = self.settings ?: self;
    screen.cloudSelection = screen.settings.cloudSelection;
    [self.navigationController pushViewController:screen animated:YES];
}

- (void)reloadSetup {
    NSString *language = PreferredSubtitleLanguage();
    NSString *languageName = [[NSLocale localeWithLocaleIdentifier:@"fr"] localizedStringForLanguageCode:language] ?: language;
    BOOL hasSubtitles = NO;
    for (NSDictionary *addon in [self.settings playbackAddons]) {
        if ([addon[@"url"] isEqual:OpenSubtitlesManifest]) { hasSubtitles = YES; break; }
    }
    NSMutableArray *rows = [NSMutableArray arrayWithArray:@[
        @{@"name":@"Compte Nuvio", @"detail":@"Retrouve tes profils, ta bibliothèque et ta progression.", @"action":@"setupAccount"},
        @{@"name":@"Langue des sous-titres", @"detail":languageName.capitalizedString, @"action":@"subtitleLanguage"},
        @{@"name":hasSubtitles ? @"OpenSubtitles v3 est actif" : @"Ajouter OpenSubtitles v3",
          @"detail":[NSString stringWithFormat:@"Sous-titres multilingues · %@ en priorité", languageName],
          @"action":hasSubtitles ? @"cloudProviders" : @"setupSubtitles"},
        @{@"name":@"Sources recommandées", @"detail":@"Extensions et dépôts selon ta langue", @"action":@"recommendedSources"},
        @{@"name":@"Extensions et plugins", @"detail":@"Ajoute tes sources ou retrouve celles de ton profil.", @"action":@"cloudProviders"},
        @{@"name":@"Créer un Client ID Trakt", @"detail":@"Facultatif · puis associe Trakt dans Paramètres.", @"action":@"traktApplications"},
        @{@"name":@"Configurer TMDB", @"detail":TMDBToken().length ? @"Jeton enregistré sur cet iPad" :
          @"Facultatif · identifie les titres pour les plugins", @"action":@"setupTMDB"}
    ]];
    if (self.finishSetup) {
        NSString *next = AccountConnected() && !self.settings.cloudProfile ? @"Choisir un profil Nuvio" : @"Continuer vers l’accueil";
        [rows addObject:@{@"name":next, @"action":@"finishSetup"}];
    }
    [self updateRows:rows status:nil];
}

- (NSArray<NSDictionary *> *)recommendationRepositories {
    NSArray *repositories = [self.settings allPlugins];
    if (!self.prioritySourceRepositoryURL.length) return repositories;
    NSUInteger index = [[repositories valueForKey:@"url"] indexOfObject:self.prioritySourceRepositoryURL];
    if (index == NSNotFound || index == 0) return repositories;
    NSMutableArray *ordered = [repositories mutableCopy];
    NSDictionary *first = ordered[index];
    [ordered removeObjectAtIndex:index];
    [ordered insertObject:first atIndex:0];
    return ordered;
}

- (void)reloadRecommendedSources {
    if (!SameSourceSession(self, self.settings)) {
        [self updateRows:@[] status:@"Le profil a changé."];
        return;
    }
    NSString *language = PreferredSourceLanguage();
    NSString *name = [[NSLocale localeWithLocaleIdentifier:@"fr"] localizedStringForLanguageCode:language] ?: language;
    BOOL hasSubtitles = NO;
    for (NSDictionary *addon in [self.settings playbackAddons]) {
        if ([addon[@"url"] isEqual:OpenSubtitlesManifest]) { hasSubtitles = YES; break; }
    }
    NSMutableArray *rows = [NSMutableArray arrayWithArray:@[
        @{@"name":@"Langue des sources", @"detail":name.capitalizedString, @"action":@"sourceLanguage"},
        @{@"name":hasSubtitles ? @"OpenSubtitles v3 est actif" : @"Ajouter OpenSubtitles v3",
          @"detail":@"Extension de sous-titres multilingue", @"action":hasSubtitles ? @"cloudProviders" : @"setupSubtitles"},
        @{@"name":@"Essayer le lecteur", @"detail":@"Vidéo de test Apple · pistes audio et sous-titres", @"action":@"playSample"}
    ]];
    NSArray *repositories = self.scannedRepositories ?: [self recommendationRepositories];
    if (self.scanningSourceManifests) {
        [rows addObject:@{@"name":@"Lecture des manifestes des dépôts…"}];
    } else if (repositories.count) {
        NSString *action = self.sourceRepositoryOffset < repositories.count ? @"Vérifier les dépôts suivants" : @"Relire mes dépôts";
        [rows addObject:@{@"name":action, @"detail":@"Consulte les manifestes HTTPS de tes dépôts.", @"action":@"scanSourceLanguages"}];
    }
    if (!self.scanningSourceManifests) {
        [rows addObject:@{@"name":@"Ajouter un dépôt de plugins", @"detail":@"Colle l’adresse de son manifeste pour vérifier les langues proposées.", @"action":@"addPlugin"}];
    }
    NSUInteger matches = 0;
    for (NSDictionary *entry in self.sourceManifests) {
        NSUInteger count = PluginLanguageMatches(entry[@"manifest"], language);
        if (!count) continue;
        matches++;
        NSDictionary *repository = entry[@"repository"];
        BOOL enabled = [self.settings.enabledPluginURLs containsObject:repository[@"url"]];
        NSString *detail = count == 1 ? @"1 plugin déclare cette langue" :
            [NSString stringWithFormat:@"%lu plugins déclarent cette langue", (unsigned long)count];
        if (enabled) detail = [detail stringByAppendingString:@" · Autorisé"];
        [rows addObject:@{@"name":repository[@"name"], @"detail":detail, @"action":@"authorizePlugin", @"plugin":repository}];
    }
    if (self.sourceRepositoryOffset && !matches && !self.scanningSourceManifests) {
        [rows addObject:@{@"name":@"Aucun dépôt vérifié n’a déclaré cette langue."}];
    }
    if (!self.scanningSourceManifests && self.sourceManifests.count < self.sourceRepositoryOffset) {
        [rows addObject:@{@"name":@"Certains manifestes étaient injoignables ou illisibles."}];
    }
    [self updateRows:rows status:nil];
}

- (NSDictionary *)readSourceManifest:(NSURL *)url {
    NSDictionary *response = PluginReadURL(url, url, 4);
    NSData *data = [Text(response[@"body"]) dataUsingEncoding:NSUTF8StringEncoding];
    if (![response[@"status"] isEqual:@200] || !data.length) return nil;
    id manifest = [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL];
    return [manifest isKindOfClass:NSDictionary.class] && [manifest[@"scrapers"] isKindOfClass:NSArray.class] ? manifest : nil;
}

- (void)scanSourceLanguages {
    Screen *settings = self.settings;
    if (self.scanningSourceManifests || !SameSourceSession(self, settings)) return;
    NSArray *current = [self recommendationRepositories];
    if (![self.scannedRepositories isEqualToArray:current] || self.sourceRepositoryOffset >= current.count) {
        self.scannedRepositories = current;
        self.sourceRepositoryOffset = 0;
        self.sourceManifests = @[];
    }
    NSUInteger count = MIN(8, self.scannedRepositories.count - self.sourceRepositoryOffset);
    if (!count) { [self reloadRecommendedSources]; return; }
    NSArray *repositories = [self.scannedRepositories subarrayWithRange:NSMakeRange(self.sourceRepositoryOffset, count)];
    self.scanningSourceManifests = YES;
    [self reloadRecommendedSources];
    NSMutableDictionary *results = [NSMutableDictionary dictionary];
    dispatch_group_t group = dispatch_group_create();
    for (NSDictionary *entry in repositories) {
        NSURL *url = HTTPS(Text(entry[@"url"]));
        if (!url) continue;
        dispatch_group_enter(group);
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
            NSDictionary *manifest = [self readSourceManifest:url];
            dispatch_async(dispatch_get_main_queue(), ^{
                if (manifest) {
                    results[entry[@"url"]] = @{@"manifest":manifest, @"repository":entry};
                }
                dispatch_group_leave(group);
            });
        });
    }
    __weak Screen *weakSelf = self;
    dispatch_group_notify(group, dispatch_get_main_queue(), ^{
        Screen *active = weakSelf;
        if (!active) return;
        active.scanningSourceManifests = NO;
        if (SameSourceSession(active, settings)) {
            if (![active.scannedRepositories isEqualToArray:[active recommendationRepositories]]) {
                [active scanSourceLanguages];
                return;
            }
            NSMutableArray *combined = [active.sourceManifests mutableCopy];
            for (NSDictionary *entry in repositories) {
                NSDictionary *result = results[entry[@"url"]];
                if (result) [combined addObject:result];
            }
            active.sourceManifests = combined;
            active.sourceRepositoryOffset += count;
        }
        [active reloadRecommendedSources];
    });
}

- (void)showRecommendedSources {
    Screen *screen = [self makeScreen:@"Sources recommandées" mode:@"recommendedSources"];
    screen.settings = self.settings ?: self;
    screen.cloudSelection = screen.settings.cloudSelection;
    [self.navigationController pushViewController:screen animated:YES];
}

- (Screen *)setupScreen {
    Screen *screen = [self makeScreen:@"Configuration rapide" mode:@"setup"];
    screen.settings = self;
    return screen;
}

- (void)configureNuvio {
    Screen *settings = self.settings ?: self;
    if (AccountConnected()) {
        UIAlertController *sheet = [UIAlertController alertControllerWithTitle:@"Compte Nuvio"
            message:@"Cet iPad est associé à ton compte. Tu peux choisir un profil dans Bibliothèque." preferredStyle:UIAlertControllerStyleAlert];
        [sheet addAction:[UIAlertAction actionWithTitle:@"Fermer" style:UIAlertActionStyleCancel handler:nil]];
        [sheet addAction:[UIAlertAction actionWithTitle:@"Déconnecter cet iPad" style:UIAlertActionStyleDestructive handler:^(UIAlertAction *a) {
            if (!ForgetSession()) return;
            [NSUserDefaults.standardUserDefaults removeObjectForKey:@"NuvioRememberedProfile"];
            [NSUserDefaults.standardUserDefaults removeObjectForKey:AccountLinkKey];
            settings.cloudAddons = nil;
            settings.cloudPlugins = nil;
            settings.refreshCloudSources = nil;
            settings.cloudSourcesStatus = nil;
            settings.cloudSourcesCacheScope = nil;
            settings.cloudSourcesRefreshing = NO;
            SecItemDelete((__bridge CFDictionaryRef)AccountJSONQuery(CloudSourcesCacheAccount));
            NSMutableDictionary *permissions = ReadPluginPermissions();
            for (NSString *scope in permissions.allKeys) {
                if ([scope hasPrefix:@"profile:"]) [permissions removeObjectForKey:scope];
            }
            WritePluginPermissions(permissions);
            settings.cloudProgress = nil;
            settings.cloudProgressRequest = nil;
            settings.cloudLibrary = nil;
            settings.pendingCloudLibraryKeys = nil;
            settings.cloudLibraryRevision++;
            [settings resetCloudWatched];
            settings.cloudProfile = nil;
            settings.cloudSelection = nil;
            settings.profileStorageScope = nil;
            [settings restorePluginPermissions];
            [settings reloadHome];
            if ([self.mode isEqual:@"setup"]) [self reloadSetup];
        }]];
        [self presentViewController:sheet animated:YES completion:nil];
    } else if (!Text([NSBundle.mainBundle objectForInfoDictionaryKey:@"NuvioPublishableKey"]).length) {
        [self notice:@"La connexion au service officiel nécessite sa clé publique dans cette compilation."];
    } else {
        self.deviceLink.cancelled = YES;
        self.deviceLink = [DeviceLink new];
        self.deviceLink.screen = self;
        __weak Screen *weakSelf = self;
        __weak Screen *weakSettings = settings;
        self.deviceLink.finished = ^(NSString *message) {
            [weakSettings reloadHome];
            if ([weakSelf.mode isEqual:@"setup"]) [weakSelf reloadSetup];
            [weakSelf notice:message];
        };
        [self.deviceLink start];
    }
}

- (void)configureTMDB {
    UIAlertController *alert = [UIAlertController alertControllerWithTitle:@"The Movie Database (TMDB)"
        message:@"Crée un jeton de lecture API dans ton compte TMDB. Nuvio l’utilise pour associer les identifiants IMDb et TMDB."
        preferredStyle:UIAlertControllerStyleAlert];
    [alert addTextFieldWithConfigurationHandler:^(UITextField *field) {
        field.secureTextEntry = YES;
        field.autocorrectionType = UITextAutocorrectionTypeNo;
        field.autocapitalizationType = UITextAutocapitalizationTypeNone;
        field.placeholder = @"Jeton d’accès en lecture API";
    }];
    [alert addAction:[UIAlertAction actionWithTitle:@"Annuler" style:UIAlertActionStyleCancel handler:nil]];
    [alert addAction:[UIAlertAction actionWithTitle:@"Ouvrir les réglages TMDB" style:UIAlertActionStyleDefault
        handler:^(UIAlertAction *action) {
            [UIApplication.sharedApplication openURL:HTTPS(@"https://www.themoviedb.org/settings/api") options:@{} completionHandler:nil];
        }]];
    __weak UIAlertController *weakAlert = alert;
    [alert addAction:[UIAlertAction actionWithTitle:@"Enregistrer le jeton" style:UIAlertActionStyleDefault
        handler:^(UIAlertAction *action) {
            NSString *token = [weakAlert.textFields.firstObject.text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
            BOOL valid = token.length && [token rangeOfString:@"^[A-Za-z0-9._-]{20,2048}$" options:NSRegularExpressionSearch].location != NSNotFound;
            if (valid && StoreTMDBToken(token)) [self reloadSetup];
            else dispatch_async(dispatch_get_main_queue(), ^{ [self notice:@"Vérifie le jeton de lecture API indiqué par TMDB."]; });
        }]];
    if (TMDBToken().length) {
        [alert addAction:[UIAlertAction actionWithTitle:@"Retirer le jeton" style:UIAlertActionStyleDestructive
            handler:^(UIAlertAction *action) {
                if (SecItemDelete((__bridge CFDictionaryRef)TMDBTokenQuery()) == errSecSuccess) [self reloadSetup];
            }]];
    }
    [self presentViewController:alert animated:YES completion:nil];
}

- (void)loadReviewsForID:(NSString *)identifier language:(NSString *)language page:(NSUInteger)page {
    NSString *token = TMDBToken();
    if (!token.length) {
        [self updateRows:@[] status:@"Configure TMDB dans Paramètres → Configuration rapide pour lire les avis."];
        return;
    }
    NSMutableArray *rows = [NSMutableArray arrayWithArray:self.rows ?: @[]];
    if ([rows.lastObject[@"action"] isEqual:@"nextReviewPage"]) [rows removeLastObject];
    if (page > 1) [self updateRows:rows status:nil];
    __weak Screen *weakSelf = self;
    ReadTMDBReviews(identifier, Text(self.media[@"type"]), token, language, page, ^(NSDictionary *response, NSInteger status) {
        Screen *active = weakSelf;
        if (!active) return;
        if (!response) {
            if (page > 1) [rows addObject:@{@"name":@"Réessayer la page suivante", @"action":@"nextReviewPage",
                @"tmdbId":identifier, @"language":language, @"page":@(page)}];
            [active updateRows:rows status:status == 401 ? @"Jeton TMDB refusé." : @"Les avis TMDB sont indisponibles."];
            return;
        }
        for (id entry in List(response[@"results"])) {
            if (![entry isKindOfClass:NSDictionary.class] || !Text(entry[@"content"]).length) continue;
            NSString *author = Text(entry[@"author"]);
            [rows addObject:@{@"name":author.length ? author : @"Auteur anonyme", @"detail":@"Avis TMDB",
                @"content":entry[@"content"], @"action":@"readReview"}];
        }
        if (!rows.count && page == 1 && ![language isEqual:@"en-US"]) {
            [active loadReviewsForID:identifier language:@"en-US" page:1];
            return;
        }
        id total = response[@"total_pages"];
        if (rows.count && [total isKindOfClass:NSNumber.class] && page < [total unsignedIntegerValue]) {
            [rows addObject:@{@"name":@"Page suivante", @"action":@"nextReviewPage",
                @"tmdbId":identifier, @"language":language, @"page":@(page + 1)}];
        }
        [active updateRows:rows status:@"Aucun avis pour ce titre."];
    });
}

- (void)showTitleReviews {
    Screen *reviews = [self openScreen:@"Avis du public · TMDB" mode:@"reviews"];
    reviews.media = self.media;
    NSString *token = TMDBToken();
    if (!token.length) {
        [reviews updateRows:@[] status:@"Configure TMDB dans Paramètres → Configuration rapide pour lire les avis."];
        return;
    }
    NSString *preferred = NSLocale.preferredLanguages.firstObject ?: @"fr-FR";
    NSString *language = [preferred stringByReplacingOccurrencesOfString:@"_" withString:@"-"];
    NSString *identifier = PluginTMDB(self.media);
    if (identifier.length) {
        [reviews loadReviewsForID:identifier language:language page:1];
        return;
    }
    NSString *imdb = Text(self.media[@"id"]);
    if ([imdb rangeOfString:@"^tt[0-9]{7,10}$" options:NSRegularExpressionSearch].location == NSNotFound) {
        [reviews updateRows:@[] status:@"Ce titre n’a pas d’identifiant pour la recherche d’avis."];
        return;
    }
    __weak Screen *weakReviews = reviews;
    FindTMDBID(imdb, Text(self.media[@"type"]), token, ^(NSString *result, NSInteger status) {
        if (result.length) [weakReviews loadReviewsForID:result language:language page:1];
        else [weakReviews updateRows:@[] status:status == 401 ? @"Jeton TMDB refusé." : @"Titre indisponible sur TMDB."];
    });
}

- (void)selectLanguageForSources:(BOOL)sources {
    NSDictionary *names = @{@"fr":@"Français", @"en":@"Anglais", @"es":@"Espagnol", @"de":@"Allemand",
        @"it":@"Italien", @"pt":@"Portugais", @"ja":@"Japonais", @"ar":@"Arabe"};
    UIAlertController *alert = [UIAlertController alertControllerWithTitle:sources ? @"Langue des sources" : @"Langue des sous-titres" message:nil
        preferredStyle:UIAlertControllerStyleAlert];
    NSArray *options = @[@"", @"fr", @"en", @"es", @"de", @"it", @"pt", @"ja", @"ar"];
    for (NSString *code in options) {
        NSString *automatic = sources ? @"Langue des sous-titres" : @"Langue de l’iPad";
        [alert addAction:[UIAlertAction actionWithTitle:names[code] ?: automatic style:UIAlertActionStyleDefault
            handler:^(UIAlertAction *action) {
                NSUserDefaults *defaults = NSUserDefaults.standardUserDefaults;
                NSString *key = sources ? PreferredSourceLanguageKey : PreferredSubtitleLanguageKey;
                if (code.length) [defaults setObject:code forKey:key];
                else [defaults removeObjectForKey:key];
                if (sources) [self reloadRecommendedSources];
                else [self reloadSetup];
            }]];
    }
    [alert addAction:[UIAlertAction actionWithTitle:@"Annuler" style:UIAlertActionStyleCancel handler:nil]];
    [self presentViewController:alert animated:YES completion:nil];
}

- (void)authorizePlugin:(NSDictionary *)plugin local:(BOOL)local {
    Screen *settings = self.settings;
    NSString *url = Text(plugin[@"url"]);
    if (!url.length || !SameSourceSession(self, settings)) return;
    BOOL enabled = [settings.enabledPluginURLs containsObject:url];
    UIAlertController *alert = [UIAlertController alertControllerWithTitle:plugin[@"name"]
        message:enabled ? @"Ce dépôt peut proposer des sources et des sous-titres." :
            @"Autorise ce dépôt seulement si tu lui fais confiance. Il pourra exécuter des scripts pour chercher des sources."
        preferredStyle:UIAlertControllerStyleAlert];
    [alert addAction:[UIAlertAction actionWithTitle:@"Annuler" style:UIAlertActionStyleCancel handler:nil]];
    [alert addAction:[UIAlertAction actionWithTitle:enabled ? @"Désactiver" : @"Autoriser sur cet iPad"
        style:UIAlertActionStyleDefault handler:^(UIAlertAction *action) {
            if (!SameSourceSession(self, settings)) return;
            if (enabled) {
                [settings.enabledPluginURLs removeObject:url];
                [settings.pluginHostPermissions removeObjectForKey:url];
            }
            else {
                if (!settings.enabledPluginURLs) settings.enabledPluginURLs = [NSMutableSet set];
                [settings.enabledPluginURLs addObject:url];
            }
            if (![settings persistPluginPermissions]) dispatch_async(dispatch_get_main_queue(), ^{
                [self notice:@"Impossible d’enregistrer cette autorisation sur l’iPad."];
            });
            if ([self.mode isEqual:@"recommendedSources"]) [self reloadRecommendedSources];
            else [self reloadSourcesSettings];
        }]];
    if (local) {
        [alert addAction:[UIAlertAction actionWithTitle:@"Retirer de cet iPad" style:UIAlertActionStyleDestructive
            handler:^(UIAlertAction *action) {
                if (!SameSourceSession(self, settings)) return;
                NSMutableArray *plugins = [settings.localPlugins mutableCopy];
                [plugins removeObject:plugin];
                settings.localPlugins = plugins;
                [settings.enabledPluginURLs removeObject:url];
                [settings.pluginHostPermissions removeObjectForKey:url];
                [settings persistPluginPermissions];
                [NSUserDefaults.standardUserDefaults setObject:plugins forKey:LocalPluginsKey];
                [self reloadSourcesSettings];
            }]];
    }
    [self presentViewController:alert animated:YES completion:nil];
}

- (void)renderSources {
    if (!SameSourceSession(self, self.settings)) {
        [self updateRows:@[] status:@"Le profil Cloud a changé."];
        return;
    }
    NSMutableArray *rows = [NSMutableArray arrayWithArray:self.addonSourceRows ?: @[]];
    NSMutableSet *seen = [NSMutableSet set];
    for (NSDictionary *row in rows) {
        if (row[@"url"]) [seen addObject:row[@"url"]];
    }
    for (NSDictionary *row in self.pluginSourceRows) {
        if (!row[@"url"] || ![seen containsObject:row[@"url"]]) {
            [rows addObject:row];
            if (row[@"url"]) [seen addObject:row[@"url"]];
        }
    }
    if (self.settings.enabledPluginURLs.count) {
        [rows addObject:@{@"name":@"Relancer la recherche des plugins", @"action":@"pluginSources"}];
    }
    NSMutableArray *statuses = [NSMutableArray array];
    if (self.addonSourceStatus.length) [statuses addObject:self.addonSourceStatus];
    if (self.pluginSourceStatus.length) [statuses addObject:self.pluginSourceStatus];
    [self updateRows:rows status:[statuses componentsJoinedByString:@"\n"]];
}

- (void)loadPluginSources {
    Screen *settings = self.settings;
    if (!SameSourceSession(self, settings)) return;
    NSMutableArray *repositories = [NSMutableArray array];
    for (NSDictionary *plugin in [settings allPlugins]) {
        if ([settings.enabledPluginURLs containsObject:plugin[@"url"]]) [repositories addObject:plugin];
    }
    if (!repositories.count) { [self notice:@"Autorise un dépôt dans Paramètres → Extensions et plugins."]; return; }
    BOOL series = [self.resourceType isEqual:@"series"];
    if (series && (!self.seasonNumber || !self.episodeNumber)) {
        [self notice:@"Choisis un épisode depuis la fiche de la série."];
        return;
    }
    NSString *tmdb = PluginTMDB(self.media);
    if (!tmdb.length) {
        NSString *identifier = Text(self.media[@"id"]);
        NSString *token = TMDBToken();
        if (!token.length || [identifier rangeOfString:@"^tt[0-9]{7,10}$" options:NSRegularExpressionSearch].location == NSNotFound) {
            self.pluginSourceStatus = token.length ? @"Ce titre n’a pas d’identifiant utilisable par les plugins." :
                @"Identifiant TMDB manquant · configure TMDB pour rechercher via les plugins.";
            [self renderSources];
            return;
        }
        NSString *lookup = NSUUID.UUID.UUIDString;
        self.pluginSearchID = lookup;
        self.pluginSourceStatus = @"Recherche de l’identifiant TMDB…";
        [self renderSources];
        __weak Screen *weakSelf = self;
        FindTMDBID(identifier, self.resourceType, token, ^(NSString *result, NSInteger status) {
            Screen *active = weakSelf;
            if (![active.pluginSearchID isEqual:lookup] || !SameSourceSession(active, settings)) return;
            if (result.length) {
                NSMutableDictionary *media = [active.media mutableCopy];
                media[@"tmdbId"] = result;
                active.media = media;
                [active loadPluginSources];
            } else {
                active.pluginSourceStatus = status == 401 ? @"Jeton de lecture TMDB refusé." :
                    @"Aucune correspondance TMDB disponible pour les plugins.";
                [active renderSources];
            }
        });
        return;
    }
    self.pluginSourceRows = nil;
    self.pluginSourceStatus = @"Recherche des plugins…";
    [self renderSources];
    NSString *searchID = NSUUID.UUID.UUIDString;
    self.pluginSearchID = searchID;
    __weak Screen *weakScreen = self;
    NSArray *args = @[tmdb, series ? @"tv" : @"movie", self.seasonNumber ?: NSNull.null, self.episodeNumber ?: NSNull.null];
    NSDictionary *hostPermissions = [settings.pluginHostPermissions copy];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        SearchPluginSources(repositories, args, hostPermissions, ^BOOL{
            return ![weakScreen.pluginSearchID isEqual:searchID];
        }, ^(NSArray *rows, NSString *status) {
            dispatch_async(dispatch_get_main_queue(), ^{
                Screen *active = weakScreen;
                if (![active.pluginSearchID isEqual:searchID]) return;
                if (!SameSourceSession(active, settings)) {
                    active.pluginSearchID = nil;
                    [active updateRows:@[] status:@"Le profil Cloud a changé."];
                    return;
                }
                active.pluginSourceRows = rows;
                active.pluginSourceStatus = status;
                [active renderSources];
            });
        });
    });
}

- (void)authorizePluginHost:(NSDictionary *)row {
    Screen *settings = self.settings;
    NSString *repository = row[@"pluginURL"];
    NSString *host = row[@"name"];
    if (!SameSourceSession(self, settings) ||
        ![settings.enabledPluginURLs containsObject:repository]) return;
    NSString *message = [NSString stringWithFormat:
        @"Le dépôt %@ demande à contacter %@ en HTTPS. Ce domaine peut recevoir les informations liées à ta recherche. Autorise-le seulement si tu lui fais confiance.",
        row[@"detail"], host];
    UIAlertController *alert = [UIAlertController alertControllerWithTitle:@"Autoriser ce domaine" message:message
        preferredStyle:UIAlertControllerStyleAlert];
    [alert addAction:[UIAlertAction actionWithTitle:@"Annuler" style:UIAlertActionStyleCancel handler:nil]];
    [alert addAction:[UIAlertAction actionWithTitle:@"Autoriser sur cet iPad" style:UIAlertActionStyleDefault
        handler:^(UIAlertAction *action) {
            if (!SameSourceSession(self, settings) ||
                ![settings.enabledPluginURLs containsObject:repository]) return;
            if (!settings.pluginHostPermissions) settings.pluginHostPermissions = [NSMutableDictionary dictionary];
            NSSet *hosts = settings.pluginHostPermissions[repository] ?: [NSSet set];
            settings.pluginHostPermissions[repository] = [hosts setByAddingObject:host];
            [settings persistPluginPermissions];
            [self loadPluginSources];
        }]];
    [self presentViewController:alert animated:YES completion:nil];
}

- (void)installAddon:(NSURL *)url {
    if (![url.lastPathComponent isEqualToString:@"manifest.json"]) {
        [self notice:@"L’adresse de l’extension doit se terminer par /manifest.json."];
        return;
    }
    Screen *settings = self.settings ?: self;
    self.navigationItem.rightBarButtonItem.enabled = NO;
    GetJSON(url, ^(NSDictionary *manifest) {
        self.navigationItem.rightBarButtonItem.enabled = YES;
        NSDictionary *addon = AddonFromManifest(url, manifest);
        if (!addon) {
            if (self.view.window) [self notice:@"Impossible de lire le manifeste de l’extension."];
            return;
        }
        NSMutableArray *addons = [NSMutableArray array];
        for (NSDictionary *existing in settings.addons) {
            if (![existing[@"url"] isEqual:url.absoluteString]) [addons addObject:existing];
        }
        [addons addObject:addon];
        settings.addons = addons;
        [settings.disabledAddonURLs removeObject:url.absoluteString];
        [NSUserDefaults.standardUserDefaults setObject:settings.disabledAddonURLs.allObjects forKey:DisabledAddonsKey];
        [settings saveAddons];
        if ([self.mode isEqual:@"sourcesSettings"]) [self reloadSourcesSettings];
        if ([self.mode isEqual:@"setup"]) [self reloadSetup];
        if ([self.mode isEqual:@"recommendedSources"]) [self reloadRecommendedSources];
    });
}

- (void)addAddon {
    [self askURL:@"Ajouter une extension Stremio" placeholder:@"https://… ou stremio://…" addon:YES
        submit:^(NSURL *url) { [self installAddon:url]; }];
}

- (void)addPlugin {
    [self askURL:@"Ajouter un dépôt de plugins" placeholder:@"https://…/manifest.json" addon:NO submit:^(NSURL *input) {
        NSURL *url = AddonManifestURL(input.absoluteString);
        if (!url || url.fragment) {
            [self notice:@"Entre l’adresse du manifeste HTTPS du dépôt."];
            return;
        }
        Screen *settings = self.settings;
        if (!SameSourceSession(self, settings)) return;
        for (NSDictionary *repository in [settings allPlugins]) {
            if (![repository[@"url"] isEqual:url.absoluteString]) continue;
            [self notice:@"Ce dépôt est déjà présent."];
            return;
        }
        NSMutableArray *plugins = [NSMutableArray arrayWithArray:settings.localPlugins ?: @[]];
        [plugins addObject:@{@"name":url.host, @"url":url.absoluteString}];
        settings.localPlugins = plugins;
        [NSUserDefaults.standardUserDefaults setObject:plugins forKey:LocalPluginsKey];
        if ([self.mode isEqual:@"recommendedSources"]) {
            self.prioritySourceRepositoryURL = url.absoluteString;
            [self scanSourceLanguages];
        }
        else [self reloadSourcesSettings];
    }];
}

- (void)play:(NSURL *)url {
    [self play:url cues:nil];
}
- (void)closePlayerEpisodeList {
    [self dismissViewControllerAnimated:YES completion:nil];
}
- (void)showTracksOnPlayer:(PlayerControls *)player {
    if (player.presentedViewController) return;
    AVPlayerItem *item = player.video.player.currentItem;
    if (!item) return;
    Screen *picker = [[Screen alloc] initWithStyle:UITableViewStylePlain];
    picker.title = @"Audio et sous-titres";
    picker.status = @"Chargement des pistes…";
    picker.navigationItem.leftBarButtonItem = [[UIBarButtonItem alloc] initWithBarButtonSystemItem:UIBarButtonSystemItemCancel
        target:picker action:@selector(closePlayerEpisodeList)];
    UINavigationController *navigation = [[UINavigationController alloc] initWithRootViewController:picker];
    navigation.modalPresentationStyle = UIModalPresentationFormSheet;
    navigation.navigationBar.barStyle = UIBarStyleBlack;
    navigation.navigationBar.tintColor = UIColor.whiteColor;
    __weak PlayerControls *weakPlayer = player;
    __weak Screen *weakPicker = picker;
    picker.selectPlayerTrack = ^(NSDictionary *track) {
        Screen *active = weakPicker;
        PlayerControls *playing = weakPlayer;
        if (!active.view.window || playing.video.player.currentItem != item || active.subtitleLoading) return;
        AVMediaSelectionGroup *group = track[@"group"];
        AVMediaSelectionOption *option = track[@"option"];
        BOOL caption = [track[@"caption"] boolValue];
        NSURL *url = HTTPS(Text(track[@"url"]));
        if (!url) {
            if (caption) ShowSubtitleOverlay(playing.video, nil);
            if (group && (option || group.allowsEmptySelection)) [item selectMediaOption:option inMediaSelectionGroup:group];
            [active dismissViewControllerAnimated:YES completion:nil];
            return;
        }
        active.subtitleLoading = YES;
        active.tableView.userInteractionEnabled = NO;
        DownloadSubtitle(url, ^(NSArray *cues) {
            Screen *sheet = weakPicker;
            PlayerControls *presentingPlayer = weakPlayer;
            if (!sheet.view.window || presentingPlayer.video.player.currentItem != item) return;
            sheet.subtitleLoading = NO;
            sheet.tableView.userInteractionEnabled = YES;
            if (!cues.count) {
                [sheet notice:@"Ce sous-titre est indisponible ou illisible."];
                return;
            }
            if (group.allowsEmptySelection) [item selectMediaOption:nil inMediaSelectionGroup:group];
            ShowSubtitleOverlay(presentingPlayer.video, cues);
            [sheet dismissViewControllerAnimated:YES completion:nil];
        });
    };
    [player presentViewController:navigation animated:YES completion:nil];
    AVAsset *asset = item.asset;
    NSString *key = @"availableMediaCharacteristicsWithMediaSelectionOptions";
    [asset loadValuesAsynchronouslyForKeys:@[key] completionHandler:^{
        dispatch_async(dispatch_get_main_queue(), ^{
            Screen *active = weakPicker;
            if (!active || weakPlayer.video.player.currentItem != item) return;
            NSMutableArray *rows = [NSMutableArray array];
            BOOL loaded = [asset statusOfValueForKey:key error:NULL] == AVKeyValueStatusLoaded;
            AVMediaSelectionGroup *audio = loaded ? [asset mediaSelectionGroupForMediaCharacteristic:AVMediaCharacteristicAudible] : nil;
            AVMediaSelectionGroup *captions = loaded ? [asset mediaSelectionGroupForMediaCharacteristic:AVMediaCharacteristicLegible] : nil;
            for (AVMediaSelectionOption *option in audio.options) {
                BOOL selected = [option isEqual:[item.currentMediaSelection selectedMediaOptionInMediaSelectionGroup:audio]];
                [rows addObject:@{@"name":option.displayName ?: @"Piste audio", @"detail":selected ? @"Audio · piste active" : @"Audio",
                    @"action":@"playerTrack", @"group":audio, @"option":option}];
            }
            if (!audio.options.count) [rows addObject:@{@"name":@"Piste audio de la source"}];
            NSMutableDictionary *off = [@{@"name":@"Désactiver les sous-titres", @"action":@"playerTrack", @"caption":@YES} mutableCopy];
            if (captions) off[@"group"] = captions;
            [rows addObject:off];
            for (AVMediaSelectionOption *option in captions.options) {
                [rows addObject:@{@"name":option.displayName ?: @"Sous-titres", @"detail":@"Sous-titres intégrés", @"action":@"playerTrack",
                    @"group":captions, @"option":option, @"caption":@YES}];
            }
            [active updateRows:rows status:nil];
            if (!self.subtitleSource) return;
            [self collectSubtitleChoices:self.subtitleSource done:^(NSArray *tracks) {
                for (NSDictionary *row in tracks) {
                    NSMutableDictionary *entry = [row mutableCopy];
                    entry[@"action"] = @"playerTrack";
                    if (captions) entry[@"group"] = captions;
                    [rows addObject:entry];
                }
                [weakPicker updateRows:rows status:nil];
            }];
        });
    }];
}
- (void)showEpisodesOnPlayer:(PlayerControls *)player {
    if (player.presentedViewController) return;
    Screen *picker = [[Screen alloc] initWithStyle:UITableViewStylePlain];
    picker.title = @"Épisodes";
    picker.mode = @"playerEpisodes";
    picker.playingEpisodeID = self.videoID;
    picker.status = @"Chargement des épisodes…";
    picker.navigationItem.leftBarButtonItem = [[UIBarButtonItem alloc] initWithBarButtonSystemItem:UIBarButtonSystemItemCancel
        target:picker action:@selector(closePlayerEpisodeList)];
    picker.navigationItem.leftBarButtonItem.accessibilityLabel = @"Fermer les épisodes";
    UINavigationController *navigation = [[UINavigationController alloc] initWithRootViewController:picker];
    navigation.modalPresentationStyle = UIModalPresentationFormSheet;
    navigation.navigationBar.barStyle = UIBarStyleBlack;
    navigation.navigationBar.tintColor = UIColor.whiteColor;
    __weak PlayerControls *weakPlayer = player;
    __weak Screen *weakSelf = self;
    picker.selectPlayerEpisode = ^(NSDictionary *episode) {
        PlayerControls *active = weakPlayer;
        Screen *source = weakSelf;
        if ([episode[@"id"] isEqual:source.videoID]) {
            [active dismissViewControllerAnimated:YES completion:nil];
            return;
        }
        [active.video.player pause];
        [source dismissViewControllerAnimated:YES completion:^{ [source openStreams:episode]; }];
    };
    [player presentViewController:navigation animated:YES completion:nil];
    if (self.seasons.count) {
        [picker updateRows:self.seasons status:nil];
    } else {
        GetJSON(TitleMetadataURL(self.media, self.addons), ^(NSDictionary *json) {
            NSDictionary *metadata = [json[@"meta"] isKindOfClass:NSDictionary.class] ? json[@"meta"] : nil;
            NSArray *seasons = SeasonRows(metadata);
            if (seasons.count) weakSelf.seasons = seasons;
            NSString *status = json ? @"Aucun épisode disponible." : @"Impossible de charger les épisodes.";
            [picker updateRows:seasons status:seasons.count ? nil : status];
        });
    }
}
- (void)flushPendingProgress {
    NSString *selection = self.cloudSelection;
    NSString *scope = self.profileStorageScope;
    NSNumber *profile = self.cloudProfile;
    if (!profile || !selection.length || !scope.length || UsesTraktResume() || !AccountConnected() ||
        [self.cloudProgressWritingSelection isEqual:selection]) return;
    NSUserDefaults *defaults = NSUserDefaults.standardUserDefaults;
    NSString *key = ProfileStorageKey(PendingCloudProgressKey, scope);
    NSDictionary *pending = [defaults dictionaryForKey:key];
    NSString *identity = pending.allKeys.firstObject;
    if (!identity) return;
    NSDictionary *record = pending[identity];
    NSDictionary *entry = record[@"progress"];
    self.cloudProgressWritingSelection = selection;
    __weak Screen *weakSelf = self;
    ProfileRequest(@"sync_push_watch_progress", @{@"p_profile_id":profile, @"p_entries":@[entry]}, ^(id result) {
        Screen *active = weakSelf;
        if ([active.cloudProgressWritingSelection isEqual:selection]) active.cloudProgressWritingSelection = nil;
        if (!result || ![selection isEqual:active.cloudSelection]) return;
        AcknowledgePendingProgress(defaults, scope, identity, record);
        if ([record[@"completed"] boolValue] && !active.syncingWatched) {
            NSMutableDictionary *watched = [WatchedEntry(entry[@"content_id"], entry[@"content_type"], record[@"title"],
                entry[@"season"], entry[@"episode"]) mutableCopy];
            if (watched) {
                watched[@"watched_at"] = entry[@"last_watched"];
                ProfileRequest(@"sync_push_watched_items", @{@"p_profile_id":profile, @"p_items":@[watched],
                    @"p_origin_client_id":NuvioSyncOrigin()}, ^(id response) {
                    Screen *current = weakSelf;
                    if (!response || ![selection isEqual:current.cloudSelection]) return;
                    current.cloudWatchedRevision++;
                    current.watchedSnapshotDate = nil;
                    if (current.cloudWatched) {
                        NSMutableDictionary *known = [current.cloudWatched mutableCopy];
                        known[identity] = watched;
                        current.cloudWatched = known;
                    }
                    [NSNotificationCenter.defaultCenter postNotificationName:CloudWatchedDidUpdate object:current];
                });
            }
        }
        [active flushPendingProgress];
    });
}

- (void)play:(NSURL *)url cues:(NSArray *)cues {
    if (!url) { [self notice:@"Le lien vidéo est indisponible."]; return; }
    UIViewController *presented = self.presentedViewController;
    if ([presented isKindOfClass:UIAlertController.class]) {
        [presented dismissViewControllerAnimated:YES completion:^{ [self play:url cues:cues]; }];
        return;
    }
    if (presented) return;
    [AVAudioSession.sharedInstance setCategory:AVAudioSessionCategoryPlayback error:NULL];
    AVPlayerViewController *controller = [AVPlayerViewController new];
    controller.player = [AVPlayer playerWithURL:url];
    controller.showsPlaybackControls = NO;
    PlayerControls *player = [PlayerControls new];
    player.video = controller;
    double resumeSeconds = 0;
    double resumePercent = 0;
    __weak ResumePlayer *resumeTracker = nil;
    __weak Screen *trackSource = self;
    player.showTracks = ^(PlayerControls *active) { [trackSource showTracksOnPlayer:active]; };
    if ([self.media[@"type"] isEqual:@"series"]) {
        __weak Screen *weakSelf = self;
        player.showEpisodes = ^(PlayerControls *active) { [weakSelf showEpisodesOnPlayer:active]; };
    }
    if (self.videoID && self.media) {
        ResumePlayer *tracker = [ResumePlayer new];
        BOOL traktResume = UsesTraktResume();
        tracker.progressKey = traktResume ? TraktProgressKey : ProfileStorageKey(ProgressKey, self.settings.profileStorageScope);
        NSMutableDictionary *progressMedia = [self.media mutableCopy];
        if (self.seasonNumber) progressMedia[@"season"] = self.seasonNumber;
        if (self.episodeNumber) progressMedia[@"episode"] = self.episodeNumber;
        tracker.media = progressMedia;
        tracker.videoID = self.videoID;
        tracker.player = controller.player;
        Screen *settings = self.settings;
        NSString *selection = self.cloudSelection;
        NSString *type = self.media[@"type"];
        NSString *contentID = self.media[@"id"];
        NSString *videoID = self.videoID;
        NSString *watchTitle = Text(self.media[@"name"]);
        NSNumber *season = self.seasonNumber;
        NSNumber *episode = self.episodeNumber;
        if (traktResume && ReadTraktSession()) {
            tracker.syncOnClose = ^(double elapsed, double duration) {
                NSDictionary *payload = TraktStopPayload(contentID, type, season, episode, elapsed, duration);
                if (!payload || !UsesTraktResume()) return;
                NSString *path = elapsed >= duration - 2 ? @"/scrobble/stop" : @"/scrobble/pause";
                TraktAuthorizedRequest(path, payload, ^(NSInteger status, id value, NSHTTPURLResponse *http) {
                    if (status >= 200 && status < 300) {
                        [NSNotificationCenter.defaultCenter postNotificationName:ResumeProviderDidChange object:settings];
                    }
                });
            };
        } else if (!traktResume && settings.cloudProfile && selection.length && contentID.length &&
            ([type isEqual:@"movie"] || ([type isEqual:@"series"] && season && episode))) {
            __weak Screen *weakSettings = settings;
            tracker.syncProgress = ^(double elapsed, double duration) {
                Screen *current = weakSettings;
                NSString *scope = current.profileStorageScope;
                if (![selection isEqual:current.cloudSelection] || !current.cloudProfile || !scope.length) return;
                NSDictionary *identity = WatchedEntry(contentID, type, watchTitle, season, episode);
                if (!identity) return;
                NSMutableDictionary *entry = [@{@"content_id":contentID, @"content_type":type, @"video_id":videoID,
                    @"position":@((long long)(elapsed * 1000)), @"duration":@((long long)(duration * 1000)),
                    @"last_watched":@((long long)(NSDate.date.timeIntervalSince1970 * 1000))} mutableCopy];
                if (season && episode) {
                    entry[@"season"] = season;
                    entry[@"episode"] = episode;
                }
                StorePendingProgress(NSUserDefaults.standardUserDefaults, scope, WatchedEntryKey(identity),
                    @{@"progress":entry, @"title":watchTitle, @"completed":@(elapsed >= duration - 2)});
                [current flushPendingProgress];
            };
        }
        static char trackerKey;
        objc_setAssociatedObject(controller, &trackerKey, tracker, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        NSDictionary *progress = [NSUserDefaults.standardUserDefaults dictionaryForKey:tracker.progressKey];
        NSArray *remote = traktResume ? settings.traktProgress : settings.cloudProgress;
        NSDictionary *latest = LatestResumeItems(progress, remote)[self.videoID];
        resumeSeconds = latest ? [latest[@"resumeSeconds"] doubleValue] : self.resumeSeconds;
        resumePercent = [latest[@"resumePercent"] doubleValue];
        resumeTracker = tracker;
        __weak ResumePlayer *weakPlayer = tracker;
        tracker.observer = [controller.player addPeriodicTimeObserverForInterval:CMTimeMake(10, 1)
            queue:dispatch_get_main_queue() usingBlock:^(CMTime time) { [weakPlayer savePositionForClosing:NO]; }];
    }
    player.modalPresentationStyle = UIModalPresentationFullScreen;
    NSURL *segmentsURL = SegmentURL(Text(self.media[@"id"]), Text(self.media[@"type"]), self.seasonNumber, self.episodeNumber);
    [self presentViewController:player animated:YES completion:^{
        NSString *title = Text(self.media[@"name"]);
        if (!title.length) title = Text(self.subtitleSource[@"name"]);
        ShowPlaybackStartup(controller, player, title, resumeSeconds, resumePercent, ^(double startPosition) {
            ResumePlayer *tracker = resumeTracker;
            tracker.initialPosition = startPosition;
            tracker.lastSentPosition = startPosition;
            tracker.playbackStarted = YES;
        });
        if (cues.count) ShowSubtitleOverlay(controller, cues);
        if (segmentsURL) {
            __weak PlayerControls *weakPlayer = player;
            GetJSON(segmentsURL, ^(NSDictionary *response) { weakPlayer.segments = PlaybackSegments(response); });
        }
    }];
}

- (Screen *)makeScreen:(NSString *)title mode:(NSString *)mode {
    Screen *screen = [[Screen alloc] initWithStyle:UITableViewStylePlain];
    screen.title = title;
    screen.mode = mode;
    screen.addons = self.addons;
    screen.settings = self.settings;
    screen.cloudSelection = self.cloudSelection;
    screen.seasons = self.seasons;
    screen.status = @"Chargement…";
    return screen;
}

- (Screen *)openScreen:(NSString *)title mode:(NSString *)mode {
    Screen *screen = [self makeScreen:title mode:mode];
    [self.navigationController pushViewController:screen animated:YES];
    return screen;
}

- (void)openCatalog:(NSDictionary *)row {
    Screen *screen = [self openScreen:row[@"name"] mode:@"catalog"];
    GetJSON(Resource(HTTPS(row[@"manifestURL"]), @"catalog", @"movie", row[@"id"]), ^(NSDictionary *json) {
        NSMutableArray *rows = [NSMutableArray array];
        for (id film in List(json[@"metas"])) {
            if (![film isKindOfClass:NSDictionary.class] ||
                !Text(film[@"id"]).length || !Text(film[@"name"]).length) continue;
            [rows addObject:@{@"name": film[@"name"], @"id": film[@"id"], @"action": @"streams"}];
        }
        [screen updateRows:rows status:json ? @"Aucun film dans ce catalogue." :
            @"Impossible de charger le catalogue."];
    });
}

- (void)openStreams:(NSDictionary *)row {
    if (!SameSourceSession(self, self.settings)) {
        [self notice:@"Le profil a changé. Ouvre à nouveau la fiche du titre."];
        return;
    }
    Screen *screen = [self makeScreen:@"Sources" mode:@"streams"];
    UINavigationController *navigation = self.navigationController;
    NSMutableArray<UIViewController *> *pages = [navigation.viewControllers mutableCopy];
    if ([self.mode isEqual:@"subtitles"] && pages.count > 1) [pages removeLastObject];
    UIViewController *previous = pages.lastObject;
    if ([previous isKindOfClass:Screen.class] && [((Screen *)previous).mode isEqual:@"streams"]) {
        [pages replaceObjectAtIndex:pages.count - 1 withObject:screen];
        [navigation setViewControllers:pages animated:YES];
    } else {
        [navigation pushViewController:screen animated:YES];
    }
    screen.media = self.media;
    screen.videoID = row[@"id"];
    screen.resourceType = row[@"type"] ?: @"movie";
    screen.resumeSeconds = [row[@"resumeSeconds"] doubleValue];
    screen.seasonNumber = [row[@"season"] isKindOfClass:NSNumber.class] ? row[@"season"] : nil;
    screen.episodeNumber = [row[@"episode"] isKindOfClass:NSNumber.class] ? row[@"episode"] : nil;
    if (screen.seasonNumber && screen.episodeNumber) {
        screen.title = [NSString stringWithFormat:@"Sources · S%@ E%@", screen.seasonNumber, screen.episodeNumber];
    }
    screen.addonSourceStatus = @"Recherche des extensions…";
    if (screen.settings.enabledPluginURLs.count) [screen loadPluginSources];
    else [screen renderSources];
    dispatch_group_t group = dispatch_group_create();
    NSMutableArray *rows = [NSMutableArray array];
    NSMutableSet *seen = [NSMutableSet set];
    __block NSUInteger failures = 0;
    for (NSDictionary *addon in self.addons) {
        if (!ProvidesResource(addon[@"manifest"], @"stream", row[@"type"] ?: @"movie", row[@"id"])) continue;
        dispatch_group_enter(group);
        GetJSON(Resource(HTTPS(addon[@"url"]), @"stream", row[@"type"] ?: @"movie", row[@"id"]), ^(NSDictionary *json) {
            if (!json) failures++;
            for (id stream in List(json[@"streams"])) {
                if (![stream isKindOfClass:NSDictionary.class]) continue;
                NSURL *url = HTTPS(Text(stream[@"url"]));
                NSDictionary *hints = [stream[@"behaviorHints"] isKindOfClass:NSDictionary.class]
                    ? stream[@"behaviorHints"] : @{};
                if (!url || hints[@"proxyHeaders"] || [seen containsObject:url.absoluteString]) continue;
                [seen addObject:url.absoluteString];
                NSString *name = Text(stream[@"name"]);
                NSString *detail = Text(stream[@"description"] ?: stream[@"title"]);
                [rows addObject:@{@"name": name.length ? name : addon[@"name"],
                    @"detail": detail.length ? detail : addon[@"name"], @"url": url.absoluteString, @"action": @"play",
                    @"hints":hints, @"subtitles":List(stream[@"subtitles"])}];
            }
            if (rows.count != screen.addonSourceRows.count) {
                screen.addonSourceRows = rows;
                [screen renderSources];
            }
            dispatch_group_leave(group);
        });
    }
    dispatch_group_notify(group, dispatch_get_main_queue(), ^{
        screen.addonSourceRows = rows;
        screen.addonSourceStatus = rows.count ? nil : (failures ? @"Certaines extensions sont injoignables." :
            @"Les extensions n’ont pas renvoyé de lien vidéo direct.");
        [screen renderSources];
    });
}

- (NSInteger)tableView:(UITableView *)table numberOfRowsInSection:(NSInteger)section {
    return self.rows.count + (self.status.length && (!self.rows.count ||
        [self.mode isEqualToString:@"home"] || [self.mode isEqualToString:@"streams"]) ? 1 : 0);
}

- (UITableViewCell *)tableView:(UITableView *)table cellForRowAtIndexPath:(NSIndexPath *)index {
    UITableViewCell *cell = [table dequeueReusableCellWithIdentifier:@"row"];
    if (!cell) cell = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleSubtitle reuseIdentifier:@"row"];
    NSDictionary *row = index.row < self.rows.count ? self.rows[index.row] : nil;
    cell.backgroundColor = UIColor.blackColor;
    cell.textLabel.textColor = UIColor.whiteColor;
    cell.detailTextLabel.textColor = UIColor.lightGrayColor;
    cell.textLabel.text = row ? row[@"name"] : self.status;
    cell.textLabel.numberOfLines = row[@"action"] ? 2 : 0;
    cell.detailTextLabel.text = row[@"detail"];
    BOOL playable = [row[@"action"] isEqual:@"play"];
    cell.accessibilityHint = playable ? @"Ouvre cette source dans le lecteur intégré." : nil;
    BOOL hasOptions = playable && (CanDownload(HTTPS(Text(row[@"url"]))) || [self sourceHasSubtitles:row]);
    cell.accessoryType = [row[@"id"] isEqual:self.playingEpisodeID] ? UITableViewCellAccessoryCheckmark :
        hasOptions ? UITableViewCellAccessoryDetailButton :
        (row[@"action"] && !playable ? UITableViewCellAccessoryDisclosureIndicator : UITableViewCellAccessoryNone);
    cell.selectionStyle = row ? UITableViewCellSelectionStyleDefault : UITableViewCellSelectionStyleNone;
    return cell;
}

- (void)tableView:(UITableView *)table accessoryButtonTappedForRowWithIndexPath:(NSIndexPath *)index {
    if (index.row >= self.rows.count) return;
    NSDictionary *row = self.rows[index.row];
    if ([row[@"action"] isEqual:@"play"]) [self choosePlayback:row];
}

- (void)tableView:(UITableView *)table didSelectRowAtIndexPath:(NSIndexPath *)index {
    [table deselectRowAtIndexPath:index animated:YES];
    if (index.row >= self.rows.count) return;
    if ([@[@"streams", @"subtitles"] containsObject:self.mode ?: @""] && !SameSourceSession(self, self.settings)) {
        [self notice:@"Le profil a changé. Ouvre à nouveau la fiche du titre."];
        return;
    }
    NSDictionary *row = self.rows[index.row];
    NSString *action = row[@"action"];
    if ([action isEqualToString:@"account"]) {
        [self configureNuvio];
    } else if ([action isEqualToString:@"cloudBookmark"]) {
        [self toggleCloudLibraryItem:row[@"item"]];
    } else if ([action isEqualToString:@"bookmark"]) {
        if (!SameSourceSession(self, self.settings)) {
            [self notice:@"Le profil a changé. Ouvre à nouveau la fiche du titre."];
            return;
        }
        NSDictionary *item = row[@"item"];
        NSUserDefaults *defaults = NSUserDefaults.standardUserDefaults;
        NSString *storageKey = ProfileStorageKey(SavedTitles, self.settings.profileStorageScope);
        NSMutableArray *items = [List([defaults objectForKey:storageKey]) mutableCopy];
        NSUInteger found = [items indexOfObjectPassingTest:^BOOL(NSDictionary *saved, NSUInteger idx, BOOL *stop) {
            return [saved[@"id"] isEqual:item[@"id"]] && [saved[@"type"] isEqual:item[@"type"]];
        }];
        if (found == NSNotFound) [items insertObject:item atIndex:0];
        else [items removeObjectAtIndex:found];
        [defaults setObject:items forKey:storageKey];
        [self notice:found == NSNotFound ? @"Titre enregistré sur cet iPad." : @"Titre retiré de cet iPad."];
    } else if ([action isEqualToString:@"toggleWatched"]) {
        if (!SameSourceSession(self, self.settings)) {
            [self notice:@"Le profil a changé. Ouvre à nouveau la fiche du titre."];
            return;
        }
        if (self.cloudSelection.length) {
            [self toggleCloudWatched:row[@"item"]];
            return;
        }
        NSUserDefaults *defaults = NSUserDefaults.standardUserDefaults;
        NSMutableDictionary *saved = [[defaults dictionaryForKey:WatchedTitlesKey] mutableCopy] ?: [NSMutableDictionary dictionary];
        NSString *key = WatchKey(row[@"item"]);
        BOOL watched = ![saved[key] boolValue];
        if (watched) saved[key] = @YES;
        else [saved removeObjectForKey:key];
        [defaults setObject:saved forKey:WatchedTitlesKey];
        NSMutableArray *rows = [self.rows mutableCopy];
        NSMutableDictionary *updated = [row mutableCopy];
        updated[@"name"] = watched ? @"Déjà vu · Retirer le marquage" : @"Marquer comme déjà vu";
        rows[index.row] = updated;
        [self updateRows:rows status:self.status];
    } else if ([action isEqualToString:@"trailer"]) {
        NSURL *url = HTTPS(row[@"trailerURL"]);
        if (url) [UIApplication.sharedApplication openURL:url options:@{} completionHandler:^(BOOL success) {
            if (!success) [self notice:@"Impossible d’ouvrir la bande-annonce."];
        }];
    } else if ([action isEqualToString:@"titleReviews"]) {
        [self showTitleReviews];
    } else if ([action isEqualToString:@"nextReviewPage"]) {
        [self loadReviewsForID:row[@"tmdbId"] language:row[@"language"] page:[row[@"page"] unsignedIntegerValue]];
    } else if ([action isEqualToString:@"readReview"]) {
        Screen *review = [self openScreen:row[@"name"] mode:@"review"];
        [review updateRows:@[@{@"name":row[@"content"], @"detail":@"The Movie Database"}] status:nil];
    } else if ([action isEqualToString:@"trakt"]) {
        [self configureTrakt];
    } else if ([action isEqualToString:@"resumeProvider"]) {
        [self chooseResumeProvider];
    } else if ([action isEqualToString:@"cloudProviders"]) {
        [self showSourcesSettings];
    } else if ([action isEqualToString:@"refreshCloudSources"]) {
        if (SameSourceSession(self, self.settings) && self.settings.refreshCloudSources) self.settings.refreshCloudSources();
    } else if ([action isEqualToString:@"recommendedSources"]) {
        [self showRecommendedSources];
    } else if ([action isEqualToString:@"scanSourceLanguages"]) {
        [self scanSourceLanguages];
    } else if ([action isEqualToString:@"sourceLanguage"]) {
        [self selectLanguageForSources:YES];
    } else if ([action isEqualToString:@"playSample"]) {
        [self play:HTTPS(AppleSampleStream)];
    } else if ([action isEqualToString:@"addAddon"]) {
        [self addAddon];
    } else if ([action isEqualToString:@"addPlugin"]) {
        [self addPlugin];
    } else if ([action isEqualToString:@"setup"]) {
        Screen *setup = [self setupScreen];
        [self.navigationController pushViewController:setup animated:YES];
        [setup reloadSetup];
    } else if ([action isEqualToString:@"setupAccount"]) {
        [self configureNuvio];
    } else if ([action isEqualToString:@"setupSubtitles"]) {
        [self installAddon:HTTPS(OpenSubtitlesManifest)];
    } else if ([action isEqualToString:@"subtitleLanguage"]) {
        [self selectLanguageForSources:NO];
    } else if ([action isEqualToString:@"setupTMDB"]) {
        [self configureTMDB];
    } else if ([action isEqualToString:@"traktApplications"]) {
        [UIApplication.sharedApplication openURL:HTTPS(@"https://trakt.tv/oauth/applications") options:@{} completionHandler:^(BOOL success) {
            if (!success) [self notice:@"Impossible d’ouvrir la page des applications Trakt."];
        }];
    } else if ([action isEqualToString:@"finishSetup"]) {
        if (self.finishSetup) self.finishSetup();
    } else if ([action isEqualToString:@"authorizePlugin"]) {
        [self authorizePlugin:row[@"plugin"] local:[row[@"local"] boolValue]];
    } else if ([action isEqualToString:@"authorizePluginHost"]) {
        [self authorizePluginHost:row];
    } else if ([action isEqualToString:@"pluginSources"]) {
        [self loadPluginSources];
    } else if ([action isEqualToString:@"downloads"]) {
        Screen *downloads = [self openScreen:@"Téléchargements" mode:@"downloads"];
        [downloads reloadDownloads];
    } else if ([action isEqualToString:@"video"]) {
        [self askURL:row[@"name"] placeholder:@"https://…" addon:NO submit:^(NSURL *url) {
            [self playSource:@{@"name":url.lastPathComponent ?: @"Vidéo", @"url":url.absoluteString}];
        }];
    } else if ([action isEqualToString:@"catalog"]) {
        [self openCatalog:row];
    } else if ([action isEqualToString:@"season"]) {
        Screen *season = [self openScreen:row[@"name"] mode:@"season"];
        season.media = self.media;
        season.selectPlayerEpisode = self.selectPlayerEpisode;
        season.playingEpisodeID = self.playingEpisodeID;
        [season updateRows:row[@"episodes"] status:nil];
    } else if ([action isEqualToString:@"streams"]) {
        if (self.selectPlayerEpisode) self.selectPlayerEpisode(row);
        else [self openStreams:row];
    } else if ([action isEqualToString:@"play"]) {
        [self playSource:row];
    } else if ([action isEqualToString:@"playerTrack"]) {
        if (self.selectPlayerTrack) self.selectPlayerTrack(row);
    } else if ([action isEqualToString:@"playSubtitle"]) {
        [self playWithSubtitle:HTTPS(row[@"url"])];
    } else if ([action isEqualToString:@"playWithoutSubtitle"]) {
        [self play:HTTPS(self.subtitleSource[@"url"])];
    } else if ([action isEqualToString:@"offline"]) {
        self.media = row[@"media"];
        self.videoID = row[@"videoID"];
        [self play:OfflineFile(row[@"file"], NO)];
    } else if ([action isEqualToString:@"addon"]) {
        Screen *settings = self.settings;
        if (!SameSourceSession(self, settings)) return;
        NSString *url = row[@"manifestURL"];
        BOOL disabled = [settings.disabledAddonURLs containsObject:url];
        UIAlertController *alert = [UIAlertController alertControllerWithTitle:row[@"name"]
            message:@"Le réglage s’applique à cet iPad." preferredStyle:UIAlertControllerStyleAlert];
        [alert addAction:[UIAlertAction actionWithTitle:@"Fermer" style:UIAlertActionStyleCancel handler:nil]];
        [alert addAction:[UIAlertAction actionWithTitle:disabled ? @"Activer" : @"Désactiver" style:UIAlertActionStyleDefault
            handler:^(UIAlertAction *item) {
                if (!SameSourceSession(self, settings)) return;
                if (disabled) [settings.disabledAddonURLs removeObject:url];
                else [settings.disabledAddonURLs addObject:url];
                [NSUserDefaults.standardUserDefaults setObject:settings.disabledAddonURLs.allObjects forKey:DisabledAddonsKey];
                [self reloadSourcesSettings];
            }]];
        if ([row[@"local"] boolValue]) {
            [alert addAction:[UIAlertAction actionWithTitle:@"Retirer de cet iPad" style:UIAlertActionStyleDestructive
                handler:^(UIAlertAction *item) {
                    if (!SameSourceSession(self, settings)) return;
                    NSMutableArray *addons = [NSMutableArray array];
                    for (NSDictionary *addon in settings.addons) {
                        if (![addon[@"url"] isEqual:url]) [addons addObject:addon];
                    }
                    settings.addons = addons;
                    [settings saveAddons];
                    [self reloadSourcesSettings];
                }]];
        }
        [self presentViewController:alert animated:YES completion:nil];
    }
}
@end

#import "Browse.inc"

@interface AppDelegate : UIResponder <UIApplicationDelegate>
@property (strong, nonatomic) UIWindow *window;
@end

@implementation AppDelegate
- (BOOL)application:(UIApplication *)application openURL:(NSURL *)url
            options:(NSDictionary<UIApplicationOpenURLOptionsKey, id> *)options {
    return HandleTraktBrowserURL(url);
}
- (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)options {
    Screen *home = [[Screen alloc] initWithStyle:UITableViewStylePlain];
    home.title = @"Paramètres";
    home.mode = @"home";
    NSMutableArray *addons = [NSMutableArray array];
    for (NSDictionary *saved in List([NSUserDefaults.standardUserDefaults objectForKey:@"NuvioLegacyAddons"])) {
        if (![saved isKindOfClass:NSDictionary.class] ||
            !HTTPS(Text(saved[@"url"])) || !Text(saved[@"name"]).length ||
            ![saved[@"data"] isKindOfClass:NSData.class]) continue;
        id manifest = [NSJSONSerialization JSONObjectWithData:saved[@"data"] options:0 error:NULL];
        if (![manifest isKindOfClass:NSDictionary.class]) continue;
        NSMutableDictionary *addon = [saved mutableCopy];
        addon[@"manifest"] = manifest;
        [addons addObject:addon];
    }
    home.addons = addons;
    NSUserDefaults *defaults = NSUserDefaults.standardUserDefaults;
    home.disabledAddonURLs = [NSMutableSet set];
    for (id value in List([defaults objectForKey:DisabledAddonsKey])) {
        if (HTTPS(Text(value))) [home.disabledAddonURLs addObject:value];
    }
    NSMutableArray *plugins = [NSMutableArray array];
    for (id entry in List([defaults objectForKey:LocalPluginsKey])) {
        if (![entry isKindOfClass:NSDictionary.class] || !HTTPS(Text(entry[@"url"])) || !Text(entry[@"name"]).length) continue;
        [plugins addObject:entry];
    }
    home.localPlugins = plugins;
    [home restorePluginPermissions];
    self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    self.window.rootViewController = MakeNavigation(home);
    [self.window makeKeyAndVisible];
    return YES;
}
@end

int main(int argc, char *argv[]) {
    @autoreleasepool {
        return UIApplicationMain(argc, argv, nil, NSStringFromClass(AppDelegate.class));
    }
}
