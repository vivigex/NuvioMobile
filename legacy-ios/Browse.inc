// SPDX-License-Identifier: GPL-3.0-only
// Included after Screen to reuse the existing add-on browser and native player.
static NSString *const RecentSearches = @"NuvioRecentSearches";
static NSString *const CloudProgressDidUpdate = @"NuvioCloudProgressDidUpdate";

static NSString *CloudSourcesCacheScope(NSString *accountLink, NSString *profileScope, NSDictionary *profile) {
    if (!accountLink.length || !profileScope.length) return nil;
    return [NSString stringWithFormat:@"%@/%@/%@/%@", accountLink, profileScope,
        [profile[@"uses_primary_addons"] isEqual:@YES] ? @"primary" : @"own",
        [profile[@"uses_primary_plugins"] isEqual:@YES] ? @"primary" : @"own"];
}

static NSArray *CloudCachedSources(id sources, BOOL addons) {
    NSMutableArray *valid = [NSMutableArray array];
    for (id source in List(sources)) {
        if (![source isKindOfClass:NSDictionary.class] || !HTTPS(Text(source[@"url"])) ||
            !Text(source[@"name"]).length || (addons && ![source[@"manifest"] isKindOfClass:NSDictionary.class])) continue;
        [valid addObject:source];
    }
    return valid;
}

static NSDictionary *CloudSourcesSnapshot(NSArray *addons, NSArray *plugins) {
    NSMutableArray *definitions = [NSMutableArray array];
    for (NSDictionary *addon in addons) {
        [definitions addObject:@{@"url":addon[@"url"], @"name":addon[@"name"], @"manifest":addon[@"manifest"]}];
    }
    return @{@"addons":definitions, @"plugins":plugins ?: @[]};
}

static UILabel *Caption(CGFloat size, BOOL bold) {
    UILabel *label = [UILabel new];
    label.textColor = UIColor.whiteColor;
    label.font = bold ? [UIFont boldSystemFontOfSize:size] : [UIFont systemFontOfSize:size];
    return label;
}

@interface Artwork : UIImageView
@property (strong) NSURLSessionDataTask *download;
@property (strong) UILabel *placeholder;
@property NSUInteger generation;
@end

static void AddArtworkURLs(NSMutableOrderedSet<NSURL *> *urls, id value) {
    NSURL *url = HTTPS(Text(value));
    if (!url) return;
    NSURLComponents *parts = [NSURLComponents componentsWithURL:url resolvingAgainstBaseURL:NO];
    // MetaHub's extensionless image endpoint can serve WebP even with a JPEG Accept header.
    if ([parts.host.lowercaseString isEqualToString:@"images.metahub.space"] &&
        [parts.percentEncodedPath hasSuffix:@"/img"]) {
        parts.percentEncodedPath = [parts.percentEncodedPath stringByAppendingString:@".jpg"];
        if (parts.URL) [urls addObject:parts.URL];
    }
    [urls addObject:url];
}

@implementation Artwork
- (void)show:(id)value fallback:(id)fallback title:(NSString *)title {
    [self.download cancel];
    self.download = nil;
    self.image = nil;
    self.generation++;
    self.backgroundColor = [UIColor colorWithWhite:0.1 alpha:1];
    self.contentMode = UIViewContentModeScaleAspectFill;
    self.clipsToBounds = YES;
    if (!self.placeholder) {
        self.placeholder = Caption(16, YES);
        self.placeholder.textAlignment = NSTextAlignmentCenter;
        self.placeholder.numberOfLines = 4;
        self.placeholder.isAccessibilityElement = NO;
        [self addSubview:self.placeholder];
    }
    self.placeholder.text = title;
    self.placeholder.hidden = NO;
    NSMutableOrderedSet<NSURL *> *urls = [NSMutableOrderedSet orderedSet];
    AddArtworkURLs(urls, value);
    AddArtworkURLs(urls, fallback);
    [self load:urls.array atIndex:0 generation:self.generation];
}
- (void)layoutSubviews {
    [super layoutSubviews];
    self.placeholder.frame = CGRectInset(self.bounds, 10, 8);
}
- (void)load:(NSArray<NSURL *> *)urls atIndex:(NSUInteger)index generation:(NSUInteger)generation {
    if (index >= urls.count) return;
    NSURL *url = urls[index];
    NSMutableURLRequest *request = [NSMutableURLRequest requestWithURL:url];
    request.timeoutInterval = 10;
    __weak Artwork *weakSelf = self;
    self.download = [NSURLSession.sharedSession dataTaskWithRequest:request completionHandler:^(NSData *data, NSURLResponse *response, NSError *error) {
        NSInteger status = [(NSHTTPURLResponse *)response statusCode];
        UIImage *image = !error && status >= 200 && status < 300 && data.length
            ? [UIImage imageWithData:data] : nil;
        dispatch_async(dispatch_get_main_queue(), ^{
            Artwork *art = weakSelf;
            if (!art || art.generation != generation) return;
            art.download = nil;
            if (image) {
                art.image = image;
                art.placeholder.hidden = YES;
            } else {
                [art load:urls atIndex:index + 1 generation:generation];
            }
        });
    }];
    [self.download resume];
}
- (void)dealloc { [_download cancel]; }
@end

@interface Poster : UICollectionViewCell
@property (strong) Artwork *art;
@property (strong) UILabel *caption;
@end

@interface PosterGridPager : UIButton
@property (weak) UICollectionView *grid;
@property (copy) NSArray *items;
@property NSInteger offset;
@end
@implementation PosterGridPager
@end
@implementation Poster
- (instancetype)initWithFrame:(CGRect)frame {
    if ((self = [super initWithFrame:frame])) {
        _art = [Artwork new];
        _art.layer.cornerRadius = 9;
        _caption = Caption(15, YES);
        [self.contentView addSubview:_art];
        [self.contentView addSubview:_caption];
        self.isAccessibilityElement = YES;
        self.accessibilityTraits = UIAccessibilityTraitButton;
    }
    return self;
}
- (void)layoutSubviews {
    [super layoutSubviews];
    CGRect bounds = self.contentView.bounds;
    CGFloat captionHeight = self.caption.numberOfLines == 2 ? 40 : 30;
    self.art.frame = CGRectMake(0, 0, bounds.size.width, bounds.size.height - captionHeight);
    self.caption.frame = CGRectMake(0, bounds.size.height - captionHeight + 1, bounds.size.width, captionHeight - 2);
}
@end

static NSArray *Titles(id entries, NSString *type) {
    NSMutableArray *titles = [NSMutableArray array];
    for (id entry in List(entries)) {
        if (![entry isKindOfClass:NSDictionary.class] || !Text(entry[@"id"]).length || !Text(entry[@"name"]).length) continue;
        NSMutableDictionary *item = [NSMutableDictionary dictionaryWithObject:type forKey:@"type"];
        for (NSString *key in @[@"name", @"id", @"poster", @"background", @"description", @"releaseInfo"]) {
            item[key] = Text(entry[key]);
        }
        id tmdb = entry[@"moviedb_id"] ?: entry[@"tmdb_id"];
        if ([tmdb isKindOfClass:NSNumber.class]) item[@"tmdbId"] = [tmdb stringValue];
        else if (Text(tmdb).length) item[@"tmdbId"] = tmdb;
        [titles addObject:item];
    }
    return titles;
}

@interface Browse : UIViewController <UICollectionViewDataSource, UICollectionViewDelegate, UISearchBarDelegate>
@property (strong) Screen *settings;
@property (strong) UIStackView *stack;
@property (strong) UIScrollView *scroll;
@property (strong) UISearchBar *search;
@property (strong) NSMapTable<UICollectionView *, NSArray *> *shelves;
@property NSUInteger generation;
@property NSInteger page;
@property (strong) UIView *resumeHeading;
@property (strong) UIView *resumeShelf;
@property (strong) NSMutableDictionary<NSURL *, NSDictionary *> *resumeMetadata;
@property (strong) NSMutableSet<NSURL *> *resumeMetadataRequests;
@property (strong) UIButton *cloudButton;
@property (strong) NSMapTable<UICollectionView *, NSLayoutConstraint *> *gridHeights;
@property (copy) NSArray *loadedAddons;
@property BOOL attemptedRememberedProfile;
@property (copy) void (^finishStartupProfile)(void);
@property BOOL loadingCloudProfile;
@property (copy) NSString *traktResumeRequest;
@property (copy) NSString *searchStorageScope;
@property (strong) UIView *resumeStatus;
@property NSInteger libraryType;
@property BOOL alphabeticalLibrary;
@end

@implementation Browse
- (void)viewDidLoad {
    [super viewDidLoad];
    self.view.backgroundColor = UIColor.blackColor;
    self.shelves = [NSMapTable weakToStrongObjectsMapTable];
    self.gridHeights = [NSMapTable weakToWeakObjectsMapTable];
    self.scroll = [[UIScrollView alloc] initWithFrame:self.view.bounds];
    self.scroll.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    self.scroll.keyboardDismissMode = UIScrollViewKeyboardDismissModeOnDrag;
    if (self.page == 0) {
        self.scroll.alwaysBounceVertical = YES;
        UIRefreshControl *refresh = [UIRefreshControl new];
        refresh.tintColor = UIColor.whiteColor;
        [refresh addTarget:self action:@selector(refreshCatalogs) forControlEvents:UIControlEventValueChanged];
        self.scroll.refreshControl = refresh;
    }
    [self.view addSubview:self.scroll];
    self.stack = [UIStackView new];
    self.stack.axis = UILayoutConstraintAxisVertical;
    self.stack.spacing = 12;
    self.stack.translatesAutoresizingMaskIntoConstraints = NO;
    [self.scroll addSubview:self.stack];
    [NSLayoutConstraint activateConstraints:@[
        [self.stack.leadingAnchor constraintEqualToAnchor:self.scroll.contentLayoutGuide.leadingAnchor constant:20],
        [self.stack.trailingAnchor constraintEqualToAnchor:self.scroll.contentLayoutGuide.trailingAnchor constant:-20],
        [self.stack.topAnchor constraintEqualToAnchor:self.scroll.contentLayoutGuide.topAnchor constant:12],
        [self.stack.bottomAnchor constraintEqualToAnchor:self.scroll.contentLayoutGuide.bottomAnchor constant:-20],
        [self.stack.widthAnchor constraintEqualToAnchor:self.scroll.frameLayoutGuide.widthAnchor constant:-40]
    ]];
    if (self.page == 1) {
        self.search = [UISearchBar new];
        self.searchStorageScope = self.settings.profileStorageScope;
        self.search.barStyle = UIBarStyleBlack;
        self.search.placeholder = @"Rechercher des films, séries…";
        self.search.delegate = self;
        [self.stack addArrangedSubview:self.search];
        [self showRecentSearches];
    }
    if (self.page == 0) {
        [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(cloudBrowseDidUpdate:)
            name:CloudBrowseDidUpdate object:self.settings];
        [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(cloudProgressDidUpdate:)
            name:CloudProgressDidUpdate object:self.settings];
        [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(resumeProviderChanged:)
            name:ResumeProviderDidChange object:self.settings];
        [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(refreshPendingProgress:)
            name:UIApplicationDidBecomeActiveNotification object:nil];
        [self loadCatalogs:@""];
    }
    if (self.page == 2) {
        [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(cloudProgressDidUpdate:)
            name:CloudProgressDidUpdate object:self.settings];
        UIRefreshControl *refresh = [UIRefreshControl new];
        [refresh addTarget:self action:@selector(refreshCloudLibrary) forControlEvents:UIControlEventValueChanged];
        self.scroll.refreshControl = refresh;
        self.scroll.alwaysBounceVertical = YES;
    }
    if (self.page == 3) [self readTraktWatchlist:1 items:[NSMutableArray array]];
}
- (void)refreshCatalogs {
    [self loadCatalogs:@""];
    [self refreshSelectedProgress];
}
- (void)refreshSelectedProgress {
    if (UsesTraktResume()) [self readTraktResume];
    else [self readCloudProgress];
}
- (void)refreshPendingProgress:(NSNotification *)notification {
    [self.settings flushPendingProgress];
}
- (void)cloudProgressDidUpdate:(NSNotification *)notification {
    if (self.page == 0) [self refreshProgress];
    else if (!self.loadingCloudProfile) [self displayCloudLibrary];
}
- (void)cloudBrowseDidUpdate:(NSNotification *)notification {
    if (![self.loadedAddons isEqualToArray:[self.settings playbackAddons]]) [self loadCatalogs:@""];
    [self refreshProgress];
}
- (void)resumeProviderChanged:(NSNotification *)notification {
    self.traktResumeRequest = nil;
    [self refreshSelectedProgress];
    [self refreshProgress];
}
- (void)viewDidAppear:(BOOL)animated {
    [super viewDidAppear:animated];
    if (self.finishStartupProfile && !self.attemptedRememberedProfile) {
        self.attemptedRememberedProfile = YES;
        [self chooseProfile:self.cloudButton];
    }
}
- (void)viewDidLayoutSubviews {
    [super viewDidLayoutSubviews];
    CGFloat width = self.stack.bounds.size.width;
    if (width <= 0) return;
    NSInteger columns = MAX(1, (NSInteger)((width + 10) / 138));
    for (UICollectionView *grid in self.gridHeights.keyEnumerator) {
        NSInteger count = [self.shelves objectForKey:grid].count;
        NSInteger rows = (count + columns - 1) / columns;
        [self.gridHeights objectForKey:grid].constant = rows * 232 - 10;
    }
}
- (void)viewWillAppear:(BOOL)animated {
    [super viewWillAppear:animated];
    if (self.page == 1 && self.searchStorageScope != self.settings.profileStorageScope &&
        ![self.searchStorageScope isEqual:self.settings.profileStorageScope]) {
        self.searchStorageScope = self.settings.profileStorageScope;
        self.search.text = @"";
        self.generation++;
        [self clearResults];
        [self showRecentSearches];
    }
    if (self.page == 0) {
        for (NSURL *url in self.resumeMetadata.allKeys) {
            if (!self.resumeMetadata[url].count) [self.resumeMetadata removeObjectForKey:url];
        }
        NSArray *addons = [self.settings playbackAddons];
        if (![self.loadedAddons isEqualToArray:addons]) [self loadCatalogs:@""];
        [self refreshProgress];
        [self refreshSelectedProgress];
    }
    if (self.page == 2) {
        if (self.loadingCloudProfile && self.settings.cloudProfile) return;
        self.loadingCloudProfile = NO;
        self.generation++;
        [self.cloudButton removeFromSuperview];
        self.cloudButton = nil;
        [self clearResults];
        if (AccountConnected()) {
            self.cloudButton = [UIButton buttonWithType:UIButtonTypeSystem];
            [self.cloudButton setTitle:@"Choisir un profil Nuvio Cloud" forState:UIControlStateNormal];
            [self.cloudButton addTarget:self action:@selector(chooseProfile:) forControlEvents:UIControlEventTouchUpInside];
            [self.stack addArrangedSubview:self.cloudButton];
        }
        if (self.settings.cloudProfile) {
            [self displayCloudLibrary];
            [self refreshCloudLibrary];
            return;
        }
        [self displayCloudLibrary];
        if (AccountConnected() && !self.finishStartupProfile && !self.attemptedRememberedProfile) [self restoreProfile];
    }
}
- (void)restoreProfile {
    self.attemptedRememberedProfile = YES;
    id saved = [NSUserDefaults.standardUserDefaults objectForKey:@"NuvioRememberedProfile"];
    if (![saved isKindOfClass:NSNumber.class]) return;
    NSUInteger generation = self.generation;
    ProfileRequest(@"sync_pull_profiles", @{}, ^(id result) {
        if (generation != self.generation || !self.view.window) return;
        for (id profile in List(result)) {
            if ([profile isKindOfClass:NSDictionary.class] && [profile[@"profile_index"] isEqual:saved] &&
                [profile[@"pin_enabled"] isEqual:@NO]) {
                [self loadProfile:profile generation:generation];
                return;
            }
        }
    });
}
- (void)chooseProfile:(UIButton *)button {
    NSUInteger generation = self.generation;
    button.enabled = NO;
    ProfileRequest(@"sync_pull_profiles", @{}, ^(id result) {
        button.enabled = YES;
        if (generation != self.generation || !self.view.window) return;
        UIAlertController *picker = [UIAlertController alertControllerWithTitle:@"Choisir un profil"
            message:List(result).count ? nil : @"Impossible de charger les profils." preferredStyle:UIAlertControllerStyleAlert];
        for (id profile in List(result)) {
            if (![profile isKindOfClass:NSDictionary.class] || ![profile[@"profile_index"] isKindOfClass:NSNumber.class]) continue;
            [picker addAction:[UIAlertAction actionWithTitle:Text(profile[@"name"]) style:UIAlertActionStyleDefault handler:^(UIAlertAction *a) {
                if (generation != self.generation || !AccountConnected()) return;
                if ([profile[@"pin_enabled"] isEqual:@NO]) {
                    [self loadProfile:profile generation:++self.generation];
                    return;
                }
                UIAlertController *pin = [UIAlertController alertControllerWithTitle:@"Code du profil" message:nil preferredStyle:UIAlertControllerStyleAlert];
                [pin addTextFieldWithConfigurationHandler:^(UITextField *field) {
                    field.secureTextEntry = YES;
                    field.keyboardType = UIKeyboardTypeNumberPad;
                }];
                __weak UIAlertController *weakPin = pin;
                [pin addAction:[UIAlertAction actionWithTitle:@"Annuler" style:UIAlertActionStyleCancel handler:nil]];
                [pin addAction:[UIAlertAction actionWithTitle:@"Valider" style:UIAlertActionStyleDefault handler:^(UIAlertAction *ok) {
                    ProfileRequest(@"verify_profile_pin", @{@"p_profile_id":profile[@"profile_index"], @"p_pin":weakPin.textFields.firstObject.text ?: @""}, ^(id answer) {
                        if (generation != self.generation || !self.view.window) return;
                        id row = [answer isKindOfClass:NSDictionary.class] ? answer : List(answer).firstObject;
                        if ([row isKindOfClass:NSDictionary.class] && [row[@"unlocked"] isEqual:@YES]) {
                            [self loadProfile:profile generation:++self.generation];
                        } else [self message:@"Le profil est verrouillé."];
                    });
                }]];
                [self presentViewController:pin animated:YES completion:nil];
            }]];
        }
        NSString *cancel = self.finishStartupProfile ? @"Continuer sans profil" : @"Annuler";
        [picker addAction:[UIAlertAction actionWithTitle:cancel style:UIAlertActionStyleCancel handler:^(UIAlertAction *action) {
            [self completeStartupProfile];
        }]];
        [self presentViewController:picker animated:YES completion:nil];
    });
}
- (void)completeStartupProfile {
    if (!self.finishStartupProfile) return;
    void (^completion)(void) = self.finishStartupProfile;
    self.finishStartupProfile = nil;
    completion();
}
- (void)loadProfile:(NSDictionary *)profile generation:(NSUInteger)generation {
    self.loadingCloudProfile = YES;
    self.settings.cloudProgress = nil;
    self.settings.cloudProgressRequest = nil;
    self.settings.cloudAddons = nil;
    self.settings.cloudPlugins = nil;
    self.settings.cloudSourcesRefreshing = NO;
    self.settings.cloudSourcesStatus = nil;
    self.settings.cloudLibrary = nil;
    self.settings.pendingCloudLibraryKeys = nil;
    self.settings.cloudLibraryRevision++;
    [self.settings resetCloudWatched];
    self.settings.cloudProfile = profile[@"profile_index"];
    [self.settings restorePluginPermissions];
    self.settings.cloudSelection = NSUUID.UUID.UUIDString;
    NSUserDefaults *defaults = NSUserDefaults.standardUserDefaults;
    NSString *accountLink = [defaults stringForKey:AccountLinkKey];
    if (!accountLink.length) {
        accountLink = NSUUID.UUID.UUIDString;
        [defaults setObject:accountLink forKey:AccountLinkKey];
    }
    self.settings.profileStorageScope = ProfileStorageScope(profile, accountLink);
    NSString *sourceScope = CloudSourcesCacheScope(accountLink, self.settings.profileStorageScope, profile);
    self.settings.cloudSourcesCacheScope = sourceScope;
    if (sourceScope.length) {
        id snapshot = ReadAccountJSON(CloudSourcesCacheAccount)[sourceScope];
        if ([snapshot isKindOfClass:NSDictionary.class]) {
            self.settings.cloudAddons = CloudCachedSources(snapshot[@"addons"], YES);
            self.settings.cloudPlugins = CloudCachedSources(snapshot[@"plugins"], NO);
        }
    }
    if ([profile[@"pin_enabled"] isEqual:@NO]) [defaults setObject:profile[@"profile_index"] forKey:@"NuvioRememberedProfile"];
    else [defaults removeObjectForKey:@"NuvioRememberedProfile"];
    [self clearResults];
    [self message:@"Chargement du profil…"];
    NSString *selection = self.settings.cloudSelection;
    [self readLibrary:profile offset:0 items:[NSMutableArray array]
        generation:generation revision:self.settings.cloudLibraryRevision];
    __weak Browse *weakSelf = self;
    self.settings.refreshCloudSources = ^{
        [weakSelf readCloudSources:profile selection:selection];
    };
    self.settings.refreshCloudSources();
    [self completeStartupProfile];
}
- (void)refreshCloudLibrary {
    NSNumber *profile = self.settings.cloudProfile;
    if (!profile || !AccountConnected()) {
        [self.scroll.refreshControl endRefreshing];
        return;
    }
    if (self.loadingCloudProfile) return;
    self.loadingCloudProfile = YES;
    [self readCloudProgress];
    [self readLibrary:@{@"profile_index":profile} offset:0 items:[NSMutableArray array]
        generation:self.generation revision:self.settings.cloudLibraryRevision];
}
- (void)readLibrary:(NSDictionary *)profile offset:(NSUInteger)offset items:(NSMutableArray *)items
    generation:(NSUInteger)generation revision:(NSUInteger)revision {
    NSString *selection = self.settings.cloudSelection;
    ProfileRequest(@"sync_pull_library", @{@"p_profile_id":profile[@"profile_index"], @"p_offset":@(offset), @"p_limit":@100}, ^(id result) {
        if (generation != self.generation || ![selection isEqual:self.settings.cloudSelection]) return;
        if (revision != self.settings.cloudLibraryRevision) {
            self.loadingCloudProfile = NO;
            [self refreshCloudLibrary];
            return;
        }
        if (![result isKindOfClass:NSArray.class]) {
            self.loadingCloudProfile = NO;
            [self.scroll.refreshControl endRefreshing];
            [self displayCloudLibrary];
            [self message:@"Impossible d’actualiser la bibliothèque Nuvio."];
            if (self.view.window) [self readCloudProgress];
            return;
        }
        for (id entry in result) {
            if (![entry isKindOfClass:NSDictionary.class]) continue;
            NSString *type = Text(entry[@"content_type"]);
            if (![@[@"movie", @"series"] containsObject:type]) continue;
            NSMutableDictionary *meta = [entry mutableCopy];
            meta[@"id"] = Text(entry[@"content_id"]);
            meta[@"releaseInfo"] = Text(entry[@"release_info"]);
            [items addObjectsFromArray:Titles(@[meta], type)];
        }
        if ([result count] == 100) {
            [self readLibrary:profile offset:offset + 100 items:items generation:generation revision:revision];
        } else {
            self.loadingCloudProfile = NO;
            [self.scroll.refreshControl endRefreshing];
            self.settings.cloudLibrary = items;
            [self displayCloudLibrary];
            [NSNotificationCenter.defaultCenter postNotificationName:CloudLibraryDidUpdate object:self.settings];
            if (self.view.window && !self.settings.cloudProgress) [self readCloudProgress];
        }
    });
}
- (void)displayCloudLibrary {
    [self clearResults];
    if (ReadTraktSession()) {
        UIButton *trakt = [UIButton buttonWithType:UIButtonTypeSystem];
        [trakt setTitle:@"Liste de suivi Trakt" forState:UIControlStateNormal];
        [trakt addTarget:self action:@selector(openTraktWatchlist) forControlEvents:UIControlEventTouchUpInside];
        [self.stack addArrangedSubview:trakt];
    }
    if (self.settings.cloudProfile) {
        UIButton *history = [UIButton buttonWithType:UIButtonTypeSystem];
        [history setTitle:@"Historique Nuvio Cloud" forState:UIControlStateNormal];
        [history addTarget:self action:@selector(openWatchHistory) forControlEvents:UIControlEventTouchUpInside];
        [self.stack addArrangedSubview:history];
    }
    NSString *savedKey = ProfileStorageKey(SavedTitles, self.settings.profileStorageScope);
    NSArray *local = List([NSUserDefaults.standardUserDefaults objectForKey:savedKey]);
    NSArray *cloud = self.settings.cloudProfile ? self.settings.cloudLibrary : @[];
    if (local.count || cloud.count) {
        UISegmentedControl *types = [[UISegmentedControl alloc] initWithItems:@[@"Tout", @"Films", @"Séries"]];
        types.selectedSegmentIndex = self.libraryType;
        types.accessibilityLabel = @"Type de titre";
        [types addTarget:self action:@selector(filterLibrary:) forControlEvents:UIControlEventValueChanged];
        [self.stack addArrangedSubview:types];
        UIButton *sort = [UIButton buttonWithType:UIButtonTypeSystem];
        [sort setTitle:self.alphabeticalLibrary ? @"Trier par ordre d’ajout" : @"Trier par titre" forState:UIControlStateNormal];
        sort.contentHorizontalAlignment = UIControlContentHorizontalAlignmentLeft;
        [sort addTarget:self action:@selector(sortLibrary) forControlEvents:UIControlEventTouchUpInside];
        [self.stack addArrangedSubview:sort];
        NSArray *localResults = [self filterTitles:local];
        NSArray *cloudResults = [self filterTitles:cloud];
        if (localResults.count) [self shelf:@"Enregistrés sur cet iPad" items:localResults];
        if (cloudResults.count) [self shelf:@"Bibliothèque Nuvio Cloud" items:cloudResults];
        if (!localResults.count && !cloudResults.count) [self message:@"Aucun titre de ce type."];
    } else {
        if (!self.settings.cloudProfile) [self message:@"Enregistre un titre depuis sa fiche pour le retrouver ici."];
        else if (self.settings.cloudLibrary) [self message:@"La bibliothèque de ce profil est vide."];
    }
    NSArray *cloudProgress = VisibleResumeItems(LatestResumeItems(nil, self.settings.cloudProgress));
    if (!UsesTraktResume() && self.settings.cloudProfile && cloudProgress.count) {
        [self shelf:@"Continuer à regarder · Cloud" items:cloudProgress];
    }
}
- (void)openTraktWatchlist {
    Browse *watchlist = [Browse new];
    watchlist.settings = self.settings;
    watchlist.page = 3;
    watchlist.title = @"Liste de suivi Trakt";
    [self.navigationController pushViewController:watchlist animated:YES];
}
- (void)readTraktWatchlist:(NSUInteger)page items:(NSMutableArray *)items {
    NSString *path = [NSString stringWithFormat:@"/users/me/watchlist?limit=100&page=%lu", (unsigned long)page];
    if (page == 1) [self message:@"Chargement de la liste de suivi…"];
    TraktFetch(path, ^(NSInteger status, id result, NSHTTPURLResponse *http) {
        if (![self.navigationController.viewControllers containsObject:self]) return;
        if (status != 200 || ![result isKindOfClass:NSArray.class]) {
            [self clearResults];
            [self message:status == 401 ? @"Reconnecte ton compte Trakt dans Paramètres." : @"Liste de suivi Trakt indisponible."];
            if (items.count) [self shelf:@"Titres déjà chargés" items:items];
            return;
        }
        for (id row in result) {
            if (![row isKindOfClass:NSDictionary.class]) continue;
            NSString *kind = Text(row[@"type"]);
            if (![@[@"movie", @"show"] containsObject:kind] || ![row[kind] isKindOfClass:NSDictionary.class]) continue;
            NSDictionary *media = row[kind];
            NSDictionary *ids = [media[@"ids"] isKindOfClass:NSDictionary.class] ? media[@"ids"] : @{};
            NSString *identifier = Text(ids[@"imdb"]);
            if (!identifier.length && [ids[@"tmdb"] isKindOfClass:NSNumber.class]) {
                identifier = [@"tmdb:" stringByAppendingString:[ids[@"tmdb"] stringValue]];
            }
            NSString *title = Text(media[@"title"]);
            if (!identifier.length || !title.length) continue;
            NSMutableDictionary *item = [@{@"id":identifier, @"name":title,
                @"type":[kind isEqual:@"movie"] ? @"movie" : @"series"} mutableCopy];
            if ([identifier rangeOfString:@"^tt[0-9]+$" options:NSRegularExpressionSearch].location != NSNotFound) {
                item[@"poster"] = [NSString stringWithFormat:@"https://images.metahub.space/poster/small/%@/img", identifier];
                item[@"background"] = [NSString stringWithFormat:@"https://images.metahub.space/background/medium/%@/img", identifier];
            }
            [items addObject:item];
        }
        NSUInteger lastPage = 0;
        for (id field in http.allHeaderFields) {
            if ([Text(field).lowercaseString isEqual:@"x-pagination-page-count"]) {
                id value = http.allHeaderFields[field];
                if ([value respondsToSelector:@selector(integerValue)]) lastPage = MAX(0, [value integerValue]);
            }
        }
        if (page < lastPage) {
            [self readTraktWatchlist:page + 1 items:items];
            return;
        }
        [self clearResults];
        if (items.count) [self shelf:@"Liste de suivi" items:items];
        else [self message:@"Aucun film ou série dans cette liste Trakt."];
    });
}
- (NSArray *)filterTitles:(NSArray *)titles {
    NSArray *filtered = titles ?: @[];
    if (self.libraryType != 0) {
        NSString *type = self.libraryType == 1 ? @"movie" : @"series";
        filtered = [filtered filteredArrayUsingPredicate:[NSPredicate predicateWithFormat:@"type == %@", type]];
    }
    if (!self.alphabeticalLibrary) return filtered;
    return [filtered sortedArrayUsingComparator:^NSComparisonResult(NSDictionary *a, NSDictionary *b) {
        return [Text(a[@"name"]) localizedCaseInsensitiveCompare:Text(b[@"name"])];
    }];
}
- (void)filterLibrary:(UISegmentedControl *)sender {
    self.libraryType = sender.selectedSegmentIndex;
    [self displayCloudLibrary];
}
- (void)sortLibrary {
    self.alphabeticalLibrary = !self.alphabeticalLibrary;
    [self displayCloudLibrary];
}
- (void)openWatchHistory {
    NSNumber *profile = self.settings.cloudProfile;
    if (!profile || !AccountConnected()) return;
    NSString *selection = self.settings.cloudSelection;
    Screen *history = [[Screen alloc] initWithStyle:UITableViewStylePlain];
    history.title = @"Historique";
    history.mode = @"history";
    history.status = @"Chargement…";
    [self.navigationController pushViewController:history animated:YES];
    ProfileRequest(@"sync_pull_watched_items", @{@"p_profile_id":profile, @"p_page":@1, @"p_page_size":@100}, ^(id result) {
        if (![selection isEqual:self.settings.cloudSelection]) {
            [history updateRows:@[] status:@"Le profil a changé."];
            return;
        }
        NSMutableArray *rows = [NSMutableArray array];
        NSDateFormatter *formatter = [NSDateFormatter new];
        formatter.dateStyle = NSDateFormatterMediumStyle;
        formatter.timeStyle = NSDateFormatterNoStyle;
        for (id item in List(result)) {
            if (![item isKindOfClass:NSDictionary.class]) continue;
            NSString *title = Text(item[@"title"]);
            if (!title.length) title = Text(item[@"content_id"]);
            if (!title.length) continue;
            if ([item[@"season"] isKindOfClass:NSNumber.class] && [item[@"episode"] isKindOfClass:NSNumber.class]) {
                title = [NSString stringWithFormat:@"%@ · S%@ E%@", title, item[@"season"], item[@"episode"]];
            }
            NSNumber *epoch = [item[@"watched_at"] isKindOfClass:NSNumber.class] ? item[@"watched_at"] : nil;
            NSString *date = epoch ? [formatter stringFromDate:[NSDate dateWithTimeIntervalSince1970:epoch.doubleValue / 1000.0]] : @"";
            [rows addObject:@{@"name":title, @"detail":date}];
        }
        [history updateRows:rows status:[result isKindOfClass:NSArray.class] ? @"Aucun titre dans l’historique." : @"Historique indisponible."];
    });
}
- (void)readCloudProgress {
    Screen *settings = self.settings;
    [settings flushPendingProgress];
    NSString *selection = settings.cloudSelection;
    NSNumber *profile = settings.cloudProfile;
    if (!profile || !selection.length || !AccountConnected() || settings.cloudProgressRequest.length) return;
    NSString *request = NSUUID.UUID.UUIDString;
    settings.cloudProgressRequest = request;
    ProfileRequest(@"sync_pull_watch_progress", @{@"p_profile_id":profile, @"p_limit":@24}, ^(id result) {
        if (![selection isEqual:settings.cloudSelection] || ![request isEqual:settings.cloudProgressRequest]) return;
        if (![result isKindOfClass:NSArray.class]) {
            settings.cloudProgressRequest = nil;
            return;
        }
        NSMutableDictionary *saved = [NSMutableDictionary dictionary];
        for (NSDictionary *item in settings.cloudLibrary) saved[item[@"id"]] = item;
        NSMutableArray *progress = [NSMutableArray array];
        for (id entry in List(result)) {
            if (![entry isKindOfClass:NSDictionary.class]) continue;
            NSString *identifier = Text(entry[@"content_id"]);
            NSString *type = Text(entry[@"content_type"]);
            if (!identifier.length || ![@[@"movie", @"series"] containsObject:type]) continue;
            NSNumber *position = [entry[@"position"] isKindOfClass:NSNumber.class] ? entry[@"position"] : @0;
            NSNumber *duration = [entry[@"duration"] isKindOfClass:NSNumber.class] ? entry[@"duration"] : @0;
            NSString *video = Text(entry[@"video_id"]);
            if (!video.length && [type isEqual:@"movie"]) video = identifier;
            if (!video.length) continue;
            NSDictionary *item = saved[identifier] ?: @{@"name":identifier, @"id":identifier, @"type":type};
            NSMutableDictionary *resume = [item mutableCopy];
            resume[@"resumeID"] = video;
            BOOL finished = duration.doubleValue > 0 && position.doubleValue >= duration.doubleValue - 2000;
            resume[@"resumeSeconds"] = finished ? @0 : @(position.doubleValue / 1000.0);
            resume[@"resumeCompleted"] = @(finished);
            if ([entry[@"last_watched"] isKindOfClass:NSNumber.class]) {
                resume[@"resumeDate"] = [NSDate dateWithTimeIntervalSince1970:[entry[@"last_watched"] doubleValue] / 1000.0];
            }
            if ([entry[@"season"] isKindOfClass:NSNumber.class]) resume[@"season"] = entry[@"season"];
            if ([entry[@"episode"] isKindOfClass:NSNumber.class]) resume[@"episode"] = entry[@"episode"];
            [progress addObject:resume];
        }
        [self enrichProgress:progress selection:selection request:request];
    });
}
- (void)enrichProgress:(NSArray<NSMutableDictionary *> *)progress selection:(NSString *)selection request:(NSString *)request {
    Screen *settings = self.settings;
    dispatch_group_t group = dispatch_group_create();
    NSURL *manifest = HTTPS([CatalogHost stringByAppendingString:@"/manifest.json"]);
    for (NSMutableDictionary *item in progress) {
        if ([item[@"resumeSeconds"] doubleValue] < 3 || ![item[@"name"] isEqual:item[@"id"]] || ![item[@"id"] hasPrefix:@"tt"]) continue;
        dispatch_group_enter(group);
        GetJSON(Resource(manifest, @"meta", item[@"type"], item[@"id"]), ^(NSDictionary *response) {
            NSDictionary *meta = [response[@"meta"] isKindOfClass:NSDictionary.class] ? response[@"meta"] : @{};
            for (NSString *key in @[@"name", @"poster", @"background"]) {
                if (Text(meta[key]).length) item[key] = meta[key];
            }
            dispatch_group_leave(group);
        });
    }
    dispatch_group_notify(group, dispatch_get_main_queue(), ^{
        if (![selection isEqual:settings.cloudSelection] || ![request isEqual:settings.cloudProgressRequest]) return;
        settings.cloudProgressRequest = nil;
        settings.cloudProgress = progress;
        [NSNotificationCenter.defaultCenter postNotificationName:CloudProgressDidUpdate object:settings];
    });
}
- (void)readCloudSources:(NSDictionary *)profile selection:(NSString *)selection {
    Screen *settings = self.settings;
    if (![selection isEqual:settings.cloudSelection] || settings.cloudSourcesRefreshing) return;
    settings.cloudSourcesRefreshing = YES;
    [NSNotificationCenter.defaultCenter postNotificationName:CloudSourcesDidUpdate object:settings];
    NSMutableArray *issues = [NSMutableArray array];
    dispatch_group_t group = dispatch_group_create();
    void (^done)(NSString *) = ^(NSString *issue) {
        if (issue.length) [issues addObject:issue];
        dispatch_group_leave(group);
    };
    dispatch_group_enter(group);
    dispatch_group_enter(group);
    [self readCloudAddons:profile selection:selection done:done];
    [self readCloudPlugins:profile selection:selection done:done];
    dispatch_group_notify(group, dispatch_get_main_queue(), ^{
        if (![selection isEqual:settings.cloudSelection]) return;
        settings.cloudSourcesRefreshing = NO;
        settings.cloudSourcesStatus = issues.count ? [issues componentsJoinedByString:@" "] : @"Sources Cloud à jour.";
        NSString *scope = settings.cloudSourcesCacheScope;
        if (scope.length && (settings.cloudAddons || settings.cloudPlugins)) {
            NSMutableDictionary *cache = ReadAccountJSON(CloudSourcesCacheAccount);
            NSDictionary *snapshot = CloudSourcesSnapshot(settings.cloudAddons, settings.cloudPlugins);
            if (![cache[scope] isEqual:snapshot]) {
                cache[scope] = snapshot;
                WriteAccountJSON(CloudSourcesCacheAccount, cache);
            }
        }
        [settings reloadHome];
        [NSNotificationCenter.defaultCenter postNotificationName:CloudBrowseDidUpdate object:settings];
        [NSNotificationCenter.defaultCenter postNotificationName:CloudSourcesDidUpdate object:settings];
    });
}
- (void)readCloudAddons:(NSDictionary *)profile selection:(NSString *)selection done:(void (^)(NSString *))done {
    NSNumber *profileID = [profile[@"uses_primary_addons"] isEqual:@YES] ? @1 : profile[@"profile_index"];
    NSString *path = [NSString stringWithFormat:@"/rest/v1/addons?profile_id=eq.%ld&order=sort_order.asc&select=url,enabled",
        (long)profileID.integerValue];
    SignedAccountRequest(path, nil, ^(id result) {
        if (![selection isEqual:self.settings.cloudSelection]) { done(nil); return; }
        if (![result isKindOfClass:NSArray.class]) {
            done(@"Extensions Cloud indisponibles.");
            return;
        }
        NSDictionary *previous = [NSDictionary dictionaryWithObjects:self.settings.cloudAddons ?: @[]
            forKeys:[self.settings.cloudAddons valueForKey:@"url"] ?: @[]];
        NSMutableOrderedSet<NSURL *> *urls = [NSMutableOrderedSet orderedSet];
        for (id entry in result) {
            if (![entry isKindOfClass:NSDictionary.class] || [entry[@"enabled"] isEqual:@NO]) continue;
            NSURL *url = AddonManifestURL(Text(entry[@"url"]));
            if (url) [urls addObject:url];
        }
        NSMutableDictionary *loaded = [NSMutableDictionary dictionary];
        dispatch_group_t group = dispatch_group_create();
        for (NSURL *url in urls) {
            dispatch_group_enter(group);
            GetJSON(url, ^(NSDictionary *manifest) {
                NSDictionary *addon = AddonFromManifest(url, manifest);
                if (addon) loaded[url] = addon;
                dispatch_group_leave(group);
            });
        }
        dispatch_group_notify(group, dispatch_get_main_queue(), ^{
            if (![selection isEqual:self.settings.cloudSelection]) { done(nil); return; }
            NSMutableArray *addons = [NSMutableArray array];
            for (NSURL *url in urls) {
                NSDictionary *addon = loaded[url] ?: previous[url.absoluteString];
                if (addon) [addons addObject:addon];
            }
            self.settings.cloudAddons = addons;
            done(urls.count != loaded.count ? @"Certains manifestes d’extensions sont injoignables." : nil);
        });
    });
}
- (void)readCloudPlugins:(NSDictionary *)profile selection:(NSString *)selection done:(void (^)(NSString *))done {
    NSNumber *profileID = [profile[@"uses_primary_plugins"] isEqual:@YES] ? @1 : profile[@"profile_index"];
    NSString *path = [NSString stringWithFormat:@"/rest/v1/plugins?profile_id=eq.%ld&order=sort_order.asc&select=url,name,enabled",
        (long)profileID.integerValue];
    SignedAccountRequest(path, nil, ^(id result) {
        if (![selection isEqual:self.settings.cloudSelection]) { done(nil); return; }
        if (![result isKindOfClass:NSArray.class]) {
            done(@"Plugins Cloud indisponibles.");
            return;
        }
        NSMutableArray *plugins = [NSMutableArray array];
        for (id row in List(result)) {
            if (![row isKindOfClass:NSDictionary.class] || [row[@"enabled"] isEqual:@NO]) continue;
            NSURL *url = AddonManifestURL(Text(row[@"url"]));
            if (!url) continue;
            NSString *name = Text(row[@"name"]);
            if (!name.length) name = url.host;
            if (name.length) [plugins addObject:@{@"name":name, @"url":url.absoluteString}];
        }
        self.settings.cloudPlugins = plugins;
        done(nil);
    });
}
- (void)readTraktResume {
    if (self.traktResumeRequest || !ReadTraktSession() || !UsesTraktResume()) return;
    NSString *request = NSUUID.UUID.UUIDString;
    self.traktResumeRequest = request;
    NSMutableArray *items = [NSMutableArray array];
    dispatch_group_t group = dispatch_group_create();
    dispatch_group_enter(group);
    TraktFetch(@"/sync/playback?extended=full&limit=24", ^(NSInteger status, id result, NSHTTPURLResponse *http) {
        NSURL *manifest = HTTPS([CatalogHost stringByAppendingString:@"/manifest.json"]);
        for (id row in status == 200 ? List(result) : @[]) {
            if (![row isKindOfClass:NSDictionary.class]) continue;
            NSMutableDictionary *item = [TraktResumeItem(row) mutableCopy];
            if (!item) continue;
            [items addObject:item];
            dispatch_group_enter(group);
            GetJSON(Resource(manifest, @"meta", item[@"type"], item[@"id"]), ^(NSDictionary *response) {
                NSDictionary *meta = [response[@"meta"] isKindOfClass:NSDictionary.class] ? response[@"meta"] : @{};
                for (NSString *key in @[@"poster", @"background", @"description"]) {
                    if (Text(meta[key]).length) item[key] = meta[key];
                }
                dispatch_group_leave(group);
            });
        }
        if (status != 200 || ![result isKindOfClass:NSArray.class]) {
            for (NSDictionary *item in self.settings.traktProgress) {
                if (![item[@"resumeCompleted"] boolValue]) [items addObject:item];
            }
        }
        if (![self.traktResumeRequest isEqual:request] || !UsesTraktResume()) {
            dispatch_group_leave(group);
            return;
        }
        TraktFetch(@"/users/me/history/episodes?limit=24", ^(NSInteger historyStatus, id history, NSHTTPURLResponse *historyHTTP) {
            if (historyStatus == 200 && [history isKindOfClass:NSArray.class]) {
                for (id entry in List(history)) {
                    if (![entry isKindOfClass:NSDictionary.class]) continue;
                    NSDictionary *item = TraktWatchedEpisode(entry);
                    if (item) [items addObject:item];
                }
            } else {
                for (NSDictionary *item in self.settings.traktProgress) {
                    if ([item[@"resumeCompleted"] boolValue]) [items addObject:item];
                }
            }
            dispatch_group_leave(group);
        });
    });
    dispatch_group_notify(group, dispatch_get_main_queue(), ^{
        if (![self.traktResumeRequest isEqual:request] || !UsesTraktResume()) return;
        self.traktResumeRequest = nil;
        self.settings.traktProgress = items;
        [self refreshProgress];
    });
}
- (NSArray<NSDictionary *> *)homeResumeItems:(NSDictionary *)latest {
    NSMutableDictionary *candidates = [latest mutableCopy];
    for (NSString *key in latest) {
        if ([latest[key][@"type"] isEqual:@"series"]) [candidates removeObjectForKey:key];
    }

    if (!self.resumeMetadata) self.resumeMetadata = [NSMutableDictionary dictionary];
    if (!self.resumeMetadataRequests) self.resumeMetadataRequests = [NSMutableSet set];
    NSArray *addons = [self.settings playbackAddons];
    dispatch_group_t requests = dispatch_group_create();
    NSUInteger completedCount = 0;
    BOOL fetching = NO;
    for (NSDictionary *series in LatestSeriesActivity(latest)) {
        NSString *resumeID = series[@"resumeID"];
        if (![series[@"resumeCompleted"] boolValue]) {
            candidates[resumeID] = series;
            continue;
        }
        if (completedCount++ >= 12) continue;
        NSURL *url = TitleMetadataURL(series, addons);
        if (!url) continue;
        NSDictionary *metadata = self.resumeMetadata[url];
        if (!metadata) {
            if ([self.resumeMetadataRequests containsObject:url]) continue;
            [self.resumeMetadataRequests addObject:url];
            fetching = YES;
            dispatch_group_enter(requests);
            GetJSON(url, ^(NSDictionary *response) {
                id meta = response[@"meta"];
                self.resumeMetadata[url] = [meta isKindOfClass:NSDictionary.class] ? meta : @{};
                [self.resumeMetadataRequests removeObject:url];
                dispatch_group_leave(requests);
            });
            continue;
        }
        NSDictionary *next = NextResumeEpisode(series, SeasonRows(metadata));
        if (!next) continue;
        NSMutableDictionary *item = [series mutableCopy];
        for (NSString *key in @[@"name", @"poster", @"background"]) {
            if (Text(metadata[key]).length) item[key] = metadata[key];
        }
        item[@"resumeID"] = next[@"id"];
        item[@"season"] = next[@"season"];
        item[@"episode"] = next[@"episode"];
        item[@"resumeNextEpisode"] = @YES;
        candidates[next[@"id"]] = item;
    }
    if (fetching) dispatch_group_notify(requests, dispatch_get_main_queue(), ^{ [self refreshProgress]; });
    return VisibleResumeItems(candidates);
}
- (void)refreshProgress {
    [self.resumeHeading removeFromSuperview];
    [self.resumeShelf removeFromSuperview];
    [self.resumeStatus removeFromSuperview];
    BOOL trakt = UsesTraktResume();
    if (trakt && !ReadTraktSession()) {
        UILabel *status = Caption(16, NO);
        status.numberOfLines = 0;
        status.text = @"Associe Trakt dans Paramètres pour retrouver ta progression.";
        self.resumeStatus = status;
        [self.stack insertArrangedSubview:status atIndex:0];
    }
    NSString *progressKey = trakt ? TraktProgressKey : ProfileStorageKey(ProgressKey, self.settings.profileStorageScope);
    NSDictionary *progress = [NSUserDefaults.standardUserDefaults dictionaryForKey:progressKey];
    NSArray *remote = trakt ? self.settings.traktProgress : self.settings.cloudProgress;
    NSArray *items = [self homeResumeItems:LatestResumeItems(progress, remote)];
    if (!items.count) return;
    [self shelf:@"Continuer à regarder" items:items];
    NSArray *views = self.stack.arrangedSubviews;
    self.resumeHeading = views[views.count - 2];
    self.resumeShelf = views.lastObject;
    [self.stack insertArrangedSubview:self.resumeHeading atIndex:0];
    [self.stack insertArrangedSubview:self.resumeShelf atIndex:1];
}
- (void)clearResults {
    for (UIView *view in self.stack.arrangedSubviews.copy) {
        if (view != self.search && view != self.cloudButton) [view removeFromSuperview];
    }
}
- (void)message:(NSString *)text {
    UILabel *label = Caption(17, NO);
    label.numberOfLines = 0;
    label.text = text;
    [self.stack addArrangedSubview:label];
}
- (void)searchBarSearchButtonClicked:(UISearchBar *)bar {
    [bar resignFirstResponder];
    NSString *term = [bar.text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if (!term.length) return;
    NSUserDefaults *defaults = NSUserDefaults.standardUserDefaults;
    NSString *storageKey = ProfileStorageKey(RecentSearches, self.settings.profileStorageScope);
    NSMutableArray *recents = [List([defaults objectForKey:storageKey]) mutableCopy];
    [recents removeObject:term];
    [recents insertObject:term atIndex:0];
    if (recents.count > 10) [recents removeLastObject];
    [defaults setObject:recents forKey:storageKey];
    [self loadCatalogs:term];
}
- (void)searchBar:(UISearchBar *)bar textDidChange:(NSString *)text {
    self.generation++;
    [self clearResults];
    if (!text.length) [self showRecentSearches];
}
- (void)showRecentSearches {
    NSString *storageKey = ProfileStorageKey(RecentSearches, self.settings.profileStorageScope);
    NSArray *recents = List([NSUserDefaults.standardUserDefaults objectForKey:storageKey]);
    if (!recents.count) return;
    [self message:@"Recherches récentes"];
    for (NSString *term in recents) {
        UIStackView *row = [UIStackView new];
        UIButton *search = [UIButton buttonWithType:UIButtonTypeSystem];
        search.contentHorizontalAlignment = UIControlContentHorizontalAlignmentLeft;
        [search setTitle:term forState:UIControlStateNormal];
        [search addTarget:self action:@selector(searchRecent:) forControlEvents:UIControlEventTouchUpInside];
        UIButton *remove = [UIButton buttonWithType:UIButtonTypeSystem];
        [remove setTitle:@"×" forState:UIControlStateNormal];
        remove.accessibilityLabel = [NSString stringWithFormat:@"Supprimer la recherche %@", term];
        remove.accessibilityIdentifier = term;
        [remove addTarget:self action:@selector(removeRecent:) forControlEvents:UIControlEventTouchUpInside];
        [remove.widthAnchor constraintEqualToConstant:44].active = YES;
        [row.heightAnchor constraintGreaterThanOrEqualToConstant:44].active = YES;
        [row addArrangedSubview:search];
        [row addArrangedSubview:remove];
        [self.stack addArrangedSubview:row];
    }
}
- (void)searchRecent:(UIButton *)button {
    self.search.text = [button titleForState:UIControlStateNormal];
    [self searchBarSearchButtonClicked:self.search];
}
- (void)removeRecent:(UIButton *)button {
    NSUserDefaults *defaults = NSUserDefaults.standardUserDefaults;
    NSString *storageKey = ProfileStorageKey(RecentSearches, self.settings.profileStorageScope);
    NSMutableArray *recents = [List([defaults objectForKey:storageKey]) mutableCopy];
    [recents removeObject:button.accessibilityIdentifier];
    [defaults setObject:recents forKey:storageKey];
    [self clearResults];
    [self showRecentSearches];
}
- (void)loadCatalogs:(NSString *)term {
    NSUInteger generation = ++self.generation;
    self.loadedAddons = [self.settings playbackAddons];
    [self clearResults];
    [self message:@"Chargement…"];
    if (self.page == 0) [self refreshProgress];
    NSString *query = [term stringByAddingPercentEncodingWithAllowedCharacters:NSCharacterSet.alphanumericCharacterSet];
    NSMutableDictionary *sections = [NSMutableDictionary dictionary];
    dispatch_group_t group = dispatch_group_create();
    __block BOOL failed = NO;
    for (NSString *type in @[@"movie", @"series"]) {
        NSString *suffix = term.length ? [@"/search=" stringByAppendingString:query] : @"";
        NSURL *url = HTTPS([NSString stringWithFormat:@"%@/catalog/%@/top%@.json", CatalogHost, type, suffix]);
        dispatch_group_enter(group);
        GetJSON(url, ^(NSDictionary *json) {
            if (!json) failed = YES;
            sections[type] = Titles(json[@"metas"], type);
            dispatch_group_leave(group);
        });
    }
    dispatch_group_notify(group, dispatch_get_main_queue(), ^{
        if (generation != self.generation) return;
        [self.scroll.refreshControl endRefreshing];
        [self clearResults];
        if (!term.length && [sections[@"movie"] count]) [self hero:[sections[@"movie"] firstObject]];
        for (NSString *type in @[@"movie", @"series"]) {
            NSArray *items = sections[type];
            NSString *heading = [type isEqual:@"movie"] ? @"Films du moment" : @"Séries du moment";
            if (term.length) heading = [type isEqual:@"movie"] ? @"Films" : @"Séries";
            if (items.count) [self shelf:heading items:items];
        }
        if (self.page == 0) {
            NSMutableArray *featured = [NSMutableArray array];
            for (NSString *type in @[@"movie", @"series"]) {
                NSArray *items = sections[type];
                if (items.count) [featured addObjectsFromArray:[items subarrayWithRange:NSMakeRange(0, MIN(4, items.count))]];
            }
            if (featured.count) [self shelf:@"En vedette" items:featured];
        }
        if (failed) [self message:@"Impossible de charger un catalogue. Vérifie la connexion."];
        BOOL empty = !failed && ![sections[@"movie"] count] && ![sections[@"series"] count];
        if (self.page == 0) [self refreshProgress];
        [self loadAddonCatalogs:term generation:generation defaultEmpty:empty];
    });
}
- (void)loadAddonCatalogs:(NSString *)term generation:(NSUInteger)generation defaultEmpty:(BOOL)defaultEmpty {
    NSMutableArray *catalogs = [NSMutableArray array];
    NSUInteger limit = term.length ? 6 : 12;
    for (NSDictionary *addon in self.loadedAddons) {
        for (id catalog in List(addon[@"manifest"][@"catalogs"])) {
            if (![catalog isKindOfClass:NSDictionary.class] ||
                ![@[@"movie", @"series"] containsObject:Text(catalog[@"type"])]) continue;
            BOOL supported = [List(catalog[@"extraSupported"]) containsObject:@"search"];
            NSMutableSet *required = [NSMutableSet setWithArray:List(catalog[@"extraRequired"])];
            for (id extra in List(catalog[@"extra"])) {
                if (![extra isKindOfClass:NSDictionary.class]) continue;
                NSString *name = Text(extra[@"name"]);
                if ([name isEqual:@"search"]) supported = YES;
                if ([extra[@"isRequired"] respondsToSelector:@selector(boolValue)] && [extra[@"isRequired"] boolValue]) {
                    [required addObject:name];
                }
            }
            if (term.length && supported) [required removeObject:@"search"];
            if (required.count || (term.length && !supported)) continue;
            NSURL *url = Resource(HTTPS(addon[@"url"]), @"catalog", catalog[@"type"], Text(catalog[@"id"]));
            if (!url) continue;
            if (term.length) {
                NSURLComponents *parts = [NSURLComponents componentsWithURL:url resolvingAgainstBaseURL:NO];
                NSString *query = [term stringByAddingPercentEncodingWithAllowedCharacters:NSCharacterSet.alphanumericCharacterSet];
                parts.percentEncodedPath = [NSString stringWithFormat:@"%@/search=%@.json", parts.percentEncodedPath.stringByDeletingPathExtension, query];
                url = parts.URL;
                if (!url) continue;
            }
            [catalogs addObject:@{@"url":url, @"type":catalog[@"type"], @"title":
                [NSString stringWithFormat:@"%@ · %@", addon[@"name"], Text(catalog[@"name"]).length ? catalog[@"name"] : catalog[@"id"]]}];
            if (catalogs.count == limit) break;
        }
        if (catalogs.count == limit) break;
    }
    dispatch_group_t group = dispatch_group_create();
    NSMutableDictionary *results = [NSMutableDictionary dictionary];
    for (NSDictionary *catalog in catalogs) {
        dispatch_group_enter(group);
        GetJSON(catalog[@"url"], ^(NSDictionary *response) {
            results[catalog[@"url"]] = Titles(response[@"metas"], catalog[@"type"]);
            dispatch_group_leave(group);
        });
    }
    dispatch_group_notify(group, dispatch_get_main_queue(), ^{
        if (generation != self.generation) return;
        BOOL found = NO;
        for (NSDictionary *catalog in catalogs) {
            NSArray *items = results[catalog[@"url"]];
            if (!items.count) continue;
            found = YES;
            [self shelf:catalog[@"title"] items:items];
        }
        if (defaultEmpty && !found) [self message:@"Aucun résultat."];
    });
}
- (void)hero:(NSDictionary *)item {
    Artwork *art = [Artwork new];
    [art show:item[@"background"] fallback:item[@"poster"] title:item[@"name"]];
    [art.heightAnchor constraintEqualToConstant:250].active = YES;
    [self.stack addArrangedSubview:art];
    UIButton *details = [UIButton buttonWithType:UIButtonTypeSystem];
    details.contentHorizontalAlignment = UIControlContentHorizontalAlignmentLeft;
    details.titleLabel.font = [UIFont boldSystemFontOfSize:22];
    [details setTitle:[NSString stringWithFormat:@"%@  ›", item[@"name"]] forState:UIControlStateNormal];
    [details addTarget:self action:@selector(openHero) forControlEvents:UIControlEventTouchUpInside];
    [self.stack addArrangedSubview:details];
}
- (void)openHero {
    for (UIView *view in self.stack.arrangedSubviews) {
        if (view != self.resumeShelf && [view isKindOfClass:UICollectionView.class]) {
            NSDictionary *item = [[self.shelves objectForKey:(UICollectionView *)view] firstObject];
            if (item) [self details:item];
            return;
        }
    }
}
- (void)shelf:(NSString *)name items:(NSArray *)items {
    UILabel *heading = Caption(22, YES);
    heading.text = name;
    [self.stack addArrangedSubview:heading];
    UICollectionViewFlowLayout *layout = [UICollectionViewFlowLayout new];
    BOOL grid = self.page != 0;
    layout.scrollDirection = grid ? UICollectionViewScrollDirectionVertical : UICollectionViewScrollDirectionHorizontal;
    layout.itemSize = CGSizeMake(128, 222);
    layout.minimumLineSpacing = 10;
    layout.minimumInteritemSpacing = 10;
    UICollectionView *collection = [[UICollectionView alloc] initWithFrame:CGRectZero collectionViewLayout:layout];
    collection.backgroundColor = UIColor.blackColor;
    [collection registerClass:Poster.class forCellWithReuseIdentifier:@"poster"];
    NSUInteger pageSize = 24;
    NSArray *visibleItems = grid && items.count > pageSize
        ? [items subarrayWithRange:NSMakeRange(0, pageSize)] : items;
    [self.shelves setObject:visibleItems forKey:collection];
    collection.dataSource = self;
    collection.delegate = self;
    NSLayoutConstraint *height = [collection.heightAnchor constraintEqualToConstant:224];
    height.active = YES;
    if (grid) {
        collection.scrollEnabled = NO;
        [self.gridHeights setObject:height forKey:collection];
    }
    [self.stack addArrangedSubview:collection];
    if (visibleItems.count < items.count) {
        UIStackView *navigation = [UIStackView new];
        navigation.distribution = UIStackViewDistributionFillEqually;
        [navigation.heightAnchor constraintGreaterThanOrEqualToConstant:44].active = YES;
        for (NSInteger offset = -1; offset <= 1; offset += 2) {
            PosterGridPager *pager = [PosterGridPager new];
            pager.grid = collection;
            pager.items = items;
            pager.offset = offset * (NSInteger)pageSize;
            [pager setTitle:offset < 0 ? @"Page précédente" : @"Page suivante" forState:UIControlStateNormal];
            [pager setTitleColor:UIColor.whiteColor forState:UIControlStateNormal];
            [pager setTitleColor:UIColor.darkGrayColor forState:UIControlStateDisabled];
            [pager addTarget:self action:@selector(changeGridPage:) forControlEvents:UIControlEventTouchUpInside];
            pager.enabled = offset > 0;
            [navigation addArrangedSubview:pager];
        }
        [self.stack addArrangedSubview:navigation];
    }
    [self.view setNeedsLayout];
}
- (void)changeGridPage:(PosterGridPager *)pager {
    UICollectionView *grid = pager.grid;
    if (!grid) return;
    NSInteger pageSize = labs(pager.offset);
    NSInteger start = grid.tag + pager.offset;
    if (start < 0 || start >= (NSInteger)pager.items.count) return;
    grid.tag = start;
    NSUInteger count = MIN((NSUInteger)pageSize, pager.items.count - (NSUInteger)start);
    [self.shelves setObject:[pager.items subarrayWithRange:NSMakeRange(start, count)] forKey:grid];
    [grid reloadData];
    for (PosterGridPager *control in [(UIStackView *)pager.superview arrangedSubviews]) {
        NSInteger next = start + control.offset;
        control.enabled = next >= 0 && next < (NSInteger)pager.items.count;
    }
    [self.view setNeedsLayout];
    [self.view layoutIfNeeded];
    [self.scroll scrollRectToVisible:[grid convertRect:grid.bounds toView:self.scroll] animated:YES];
}
- (NSInteger)collectionView:(UICollectionView *)collection numberOfItemsInSection:(NSInteger)section {
    return [self.shelves objectForKey:collection].count;
}
- (UICollectionViewCell *)collectionView:(UICollectionView *)collection cellForItemAtIndexPath:(NSIndexPath *)index {
    Poster *cell = [collection dequeueReusableCellWithReuseIdentifier:@"poster" forIndexPath:index];
    NSDictionary *item = [self.shelves objectForKey:collection][index.item];
    BOOL nextEpisode = [item[@"resumeNextEpisode"] boolValue];
    cell.caption.numberOfLines = nextEpisode ? 2 : 1;
    cell.caption.text = nextEpisode ?
        [NSString stringWithFormat:@"À suivre · S%@ E%@\n%@", item[@"season"], item[@"episode"], item[@"name"]] : item[@"name"];
    cell.accessibilityLabel = nextEpisode ?
        [NSString stringWithFormat:@"%@. Épisode suivant, saison %@, épisode %@.", item[@"name"], item[@"season"], item[@"episode"]] : item[@"name"];
    [cell setNeedsLayout];
    [cell.art show:item[@"poster"] fallback:item[@"background"] title:item[@"name"]];
    return cell;
}
- (void)collectionView:(UICollectionView *)collection didSelectItemAtIndexPath:(NSIndexPath *)index {
    [self details:[self.shelves objectForKey:collection][index.item]];
}
- (void)details:(NSDictionary *)item {
    Screen *screen = [[Screen alloc] initWithStyle:UITableViewStylePlain];
    screen.title = item[@"name"];
    screen.addons = [self.settings playbackAddons];
    screen.settings = self.settings;
    screen.cloudSelection = self.settings.cloudSelection;
    screen.mode = @"details";
    NSMutableDictionary *media = [item mutableCopy];
    [media removeObjectsForKeys:@[@"resumeID", @"resumeSeconds", @"resumePercent", @"resumeDate", @"resumeCompleted",
        @"resumeNextEpisode", @"season", @"episode"]];
    screen.media = media;
    screen.status = @"Chargement…";
    [self.navigationController pushViewController:screen animated:YES];
    NSArray *resumeRows = item[@"resumeID"] ?
        @[@{@"name":[item[@"resumeNextEpisode"] boolValue] ?
            [NSString stringWithFormat:@"Épisode suivant · S%@ E%@", item[@"season"], item[@"episode"]] : @"Reprendre la lecture",
            @"action":@"streams",
            @"id":item[@"resumeID"], @"type":item[@"type"], @"resumeSeconds":item[@"resumeSeconds"] ?: @0,
            @"season":item[@"season"] ?: NSNull.null, @"episode":item[@"episode"] ?: NSNull.null}] : @[];
    if (resumeRows.count) [screen updateRows:resumeRows status:nil];
    GetJSON(TitleMetadataURL(item, screen.addons), ^(NSDictionary *json) {
        NSDictionary *meta = [json[@"meta"] isKindOfClass:NSDictionary.class] ? json[@"meta"] : @{};
        id tmdb = meta[@"moviedb_id"] ?: meta[@"tmdb_id"];
        if (!Text(media[@"tmdbId"]).length && [tmdb isKindOfClass:NSNumber.class]) media[@"tmdbId"] = [tmdb stringValue];
        else if (!Text(media[@"tmdbId"]).length && Text(tmdb).length) media[@"tmdbId"] = tmdb;
        screen.media = media;
        NSMutableArray *rows = [resumeRows mutableCopy];
        NSUInteger playPosition = rows.count;
        NSString *rating = Text(meta[@"imdbRating"]);
        NSString *year = Text(meta[@"releaseInfo"]);
        NSMutableArray *facts = [NSMutableArray array];
        if (year.length) [facts addObject:year];
        if (rating.length) [facts addObject:[NSString stringWithFormat:@"IMDb %@ / 10", rating]];
        if (facts.count) [rows addObject:@{@"name":[facts componentsJoinedByString:@"  ·  "]}];
        NSString *summary = Text(meta[@"description"]);
        if (summary.length) [rows addObject:@{@"name":summary}];
        [rows addObject:@{@"name":@"Enregistrer ou retirer de la bibliothèque", @"action":@"bookmark", @"item":item}];
        BOOL watched = !screen.cloudSelection.length && [[[NSUserDefaults.standardUserDefaults dictionaryForKey:WatchedTitlesKey]
            objectForKey:WatchKey(item)] boolValue];
        [rows addObject:@{@"name":watched ? @"Déjà vu · Retirer le marquage" : @"Marquer comme déjà vu",
            @"action":@"toggleWatched", @"item":item}];
        if (screen.cloudSelection.length) {
            [rows addObject:@{@"name":@"Enregistrer dans Nuvio Cloud", @"action":@"cloudBookmark", @"item":item}];
        }
        if ([item[@"type"] isEqual:@"movie"]) {
            [rows insertObject:@{@"name":@"Regarder", @"action":@"streams", @"id":item[@"id"], @"type":@"movie"}
                atIndex:playPosition];
        } else {
            screen.seasons = SeasonRows(meta);
            [rows addObjectsFromArray:screen.seasons];
            NSDictionary *firstSeason = screen.seasons.firstObject;
            for (NSDictionary *season in screen.seasons) {
                if ([season[@"season"] integerValue] <= 0) continue;
                firstSeason = season;
                break;
            }
            NSMutableDictionary *firstEpisode = [List(firstSeason[@"episodes"]).firstObject mutableCopy];
            if (firstEpisode) {
                firstEpisode[@"detail"] = firstEpisode[@"name"];
                firstEpisode[@"name"] = @"Regarder";
                [rows insertObject:firstEpisode atIndex:playPosition];
            }
            if (!screen.seasons.count) [rows addObject:@{@"name":@"Aucun épisode disponible."}];
        }
        NSMutableArray *cast = [NSMutableArray array];
        for (id person in List(meta[@"cast"])) {
            if (Text(person).length) [cast addObject:person];
            if (cast.count == 12) break;
        }
        if (cast.count) [rows addObject:@{@"name":@"Distribution", @"detail":[cast componentsJoinedByString:@", "]}];
        NSMutableOrderedSet *trailers = [NSMutableOrderedSet orderedSet];
        for (id trailer in List(meta[@"trailers"])) {
            if (![trailer isKindOfClass:NSDictionary.class] || ![Text(trailer[@"type"]) isEqual:@"Trailer"]) continue;
            NSString *identifier = Text(trailer[@"source"]);
            if ([identifier rangeOfString:@"^[A-Za-z0-9_-]{11}$" options:NSRegularExpressionSearch].location != NSNotFound) {
                [trailers addObject:identifier];
            }
        }
        for (NSString *identifier in trailers) {
            [rows addObject:@{@"name":@"Bande-annonce sur YouTube", @"action":@"trailer",
                @"trailerURL":[@"https://www.youtube.com/watch?v=" stringByAppendingString:identifier]}];
        }
        [rows addObject:@{@"name":@"Avis du public", @"detail":@"The Movie Database", @"action":@"titleReviews"}];
        [screen updateRows:rows status:nil];
        [screen updateCloudLibraryButton];
        [screen.settings refreshCloudWatched];
        [screen updateCloudWatchedButton];
    });
}
@end

@interface BrowseTabs : UITabBarController
- (void)showPage:(NSUInteger)page;
@end
@implementation BrowseTabs
- (void)switchPage:(UISegmentedControl *)sender {
    [self showPage:sender.selectedSegmentIndex];
}
- (void)showPage:(NSUInteger)page {
    self.selectedIndex = page;
    for (UINavigationController *nav in self.viewControllers) {
        UISegmentedControl *tabs = (UISegmentedControl *)nav.viewControllers.firstObject.navigationItem.titleView;
        tabs.selectedSegmentIndex = page;
    }
}
- (void)showStartupProfilePicker {
    UINavigationController *library = self.viewControllers[2];
    Browse *browse = (Browse *)library.viewControllers.firstObject;
    browse.attemptedRememberedProfile = NO;
    __weak BrowseTabs *weakSelf = self;
    browse.finishStartupProfile = ^{ [weakSelf showPage:0]; };
    [self showPage:2];
}
@end

static UIViewController *MakeNavigation(Screen *settings) {
    NSArray *names = @[@"Accueil", @"Rechercher", @"Bibliothèque", @"Paramètres"];
    BrowseTabs *root = [BrowseTabs new];
    NSMutableArray *pages = [NSMutableArray array];
    for (NSInteger i = 0; i < 4; i++) {
        UIViewController *page = settings;
        if (i < 3) {
            Browse *browse = [Browse new];
            browse.settings = settings;
            browse.page = i;
            page = browse;
        }
        page.title = names[i];
        UISegmentedControl *tabs = [[UISegmentedControl alloc] initWithItems:names];
        tabs.selectedSegmentIndex = 0;
        tabs.tintColor = UIColor.whiteColor;
        [tabs addTarget:root action:@selector(switchPage:) forControlEvents:UIControlEventValueChanged];
        page.navigationItem.titleView = tabs;
        UINavigationController *navigation = [[UINavigationController alloc] initWithRootViewController:page];
        navigation.navigationBar.barStyle = UIBarStyleBlack;
        navigation.navigationBar.tintColor = UIColor.whiteColor;
        [pages addObject:navigation];
    }
    root.viewControllers = pages;
    root.tabBar.hidden = YES;
    root.tabBar.barStyle = UIBarStyleBlack;
    root.tabBar.tintColor = UIColor.whiteColor;
    root.view.tintColor = UIColor.whiteColor;
    if (AccountConnected()) {
        [root showStartupProfilePicker];
    } else if (![NSUserDefaults.standardUserDefaults boolForKey:SetupSeenKey] &&
               !settings.addons.count && !settings.localPlugins.count) {
        UINavigationController *navigation = pages[3];
        Screen *setup = [settings setupScreen];
        __weak BrowseTabs *weakRoot = root;
        __weak UINavigationController *weakNavigation = navigation;
        __weak Screen *weakSettings = settings;
        setup.finishSetup = ^{
            [NSUserDefaults.standardUserDefaults setBool:YES forKey:SetupSeenKey];
            [weakNavigation popToRootViewControllerAnimated:NO];
            if (AccountConnected() && !weakSettings.cloudProfile) [weakRoot showStartupProfilePicker];
            else [weakRoot showPage:0];
        };
        [setup reloadSetup];
        [navigation pushViewController:setup animated:NO];
        [root showPage:3];
    }
    return root;
}
