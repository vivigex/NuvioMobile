// SPDX-License-Identifier: GPL-3.0-only
static NSString *const OfflineVideos = @"NuvioOfflineVideos";

static NSURL *OfflineDirectory(BOOL create) {
    NSFileManager *files = NSFileManager.defaultManager;
    NSURL *base = [files URLForDirectory:NSApplicationSupportDirectory inDomain:NSUserDomainMask
                       appropriateForURL:nil create:create error:NULL];
    NSURL *directory = [base URLByAppendingPathComponent:@"OfflineVideos" isDirectory:YES];
    if (create && (![files createDirectoryAtURL:directory withIntermediateDirectories:YES attributes:nil error:NULL] ||
        ![directory setResourceValue:@YES forKey:NSURLIsExcludedFromBackupKey error:NULL])) return nil;
    return directory;
}

static NSURL *OfflineFile(NSString *identifier, BOOL create) {
    NSUUID *uuid = [[NSUUID alloc] initWithUUIDString:identifier];
    if (!uuid) return nil;
    return [OfflineDirectory(create) URLByAppendingPathComponent:
        [uuid.UUIDString stringByAppendingPathExtension:@"mp4"] isDirectory:NO];
}

static BOOL CanDownload(NSURL *url) {
    return [url.pathExtension.lowercaseString isEqual:@"mp4"];
}

@interface OfflineDownload : NSObject <NSURLSessionDownloadDelegate>
@property (strong) NSURLSession *session;
@property (strong) NSURLSessionDownloadTask *task;
@property (copy) NSString *identifier;
@property (copy) void (^progress)(double);
@property (copy) void (^finished)(BOOL);
@property BOOL stored;
@end
@implementation OfflineDownload
- (void)start:(NSURL *)url {
    self.identifier = NSUUID.UUID.UUIDString;
    NSURLSessionConfiguration *configuration = NSURLSessionConfiguration.ephemeralSessionConfiguration;
    configuration.timeoutIntervalForResource = 3600;
    self.session = [NSURLSession sessionWithConfiguration:configuration delegate:self delegateQueue:nil];
    self.task = [self.session downloadTaskWithURL:url];
    [self.task resume];
}
- (void)URLSession:(NSURLSession *)session downloadTask:(NSURLSessionDownloadTask *)task
    didWriteData:(int64_t)written totalBytesWritten:(int64_t)total totalBytesExpectedToWrite:(int64_t)expected {
    if (expected <= 0) return;
    double fraction = (double)total / (double)expected;
    dispatch_async(dispatch_get_main_queue(), ^{ if (self.progress) self.progress(fraction); });
}
- (void)URLSession:(NSURLSession *)session downloadTask:(NSURLSessionDownloadTask *)task
    didFinishDownloadingToURL:(NSURL *)temporary {
    NSHTTPURLResponse *http = (NSHTTPURLResponse *)task.response;
    if (http.statusCode != 200 || !HTTPS(http.URL.absoluteString)) return;
    NSString *mime = http.MIMEType.lowercaseString;
    if (![@[@"video/mp4", @"application/mp4", @"application/octet-stream"] containsObject:mime ?: @""]) return;
    NSURL *destination = OfflineFile(self.identifier, YES);
    NSFileManager *files = NSFileManager.defaultManager;
    if (!destination || ![files moveItemAtURL:temporary toURL:destination error:NULL]) return;
    AVURLAsset *asset = [AVURLAsset URLAssetWithURL:destination options:nil];
    self.stored = asset.playable;
    if (!self.stored) [files removeItemAtURL:destination error:NULL];
}
- (void)URLSession:(NSURLSession *)session task:(NSURLSessionTask *)task didCompleteWithError:(NSError *)error {
    BOOL success = self.stored && !error;
    if (self.stored && !success) {
        NSURL *file = OfflineFile(self.identifier, NO);
        if (file) [NSFileManager.defaultManager removeItemAtURL:file error:NULL];
    }
    [session finishTasksAndInvalidate];
    dispatch_async(dispatch_get_main_queue(), ^{ if (self.finished) self.finished(success); });
}
@end
