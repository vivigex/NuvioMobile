// SPDX-License-Identifier: GPL-3.0-only
#import <Foundation/Foundation.h>
#include "quickjs.h"
#include <string.h>

static BOOL PluginSameOrigin(NSURL *url, NSURL *origin) {
    return url.host.length && !url.user && !url.password && [url.scheme.lowercaseString isEqual:@"https"] &&
        [origin.scheme.lowercaseString isEqual:@"https"] && [url.host.lowercaseString isEqual:origin.host.lowercaseString] &&
        (url.port ?: @443).integerValue == (origin.port ?: @443).integerValue;
}

static BOOL PluginMayRequestURL(NSURL *url, NSURL *origin, NSSet<NSString *> *allowedHosts,
    NSMutableOrderedSet<NSString *> *requestedHosts) {
    if (PluginSameOrigin(url, origin)) return YES;
    if (![url.scheme.lowercaseString isEqual:@"https"] || url.user || url.password ||
        (url.port && url.port.integerValue != 443)) return NO;
    NSString *host = url.host.lowercaseString;
    if (!host.length || host.length > 253 ||
        [host rangeOfString:@"^([a-z0-9][a-z0-9-]{0,62}\\.)+[a-z][a-z0-9-]{1,62}$" options:NSRegularExpressionSearch].location == NSNotFound ||
        [host hasSuffix:@".local"] || [host hasSuffix:@".localhost"] ||
        [host hasSuffix:@".internal"] || [host hasSuffix:@".home.arpa"]) return NO;
    if ([allowedHosts containsObject:host]) return YES;
    if (requestedHosts.count < 12) [requestedHosts addObject:host];
    return NO;
}

@interface PluginRequestDelegate : NSObject <NSURLSessionTaskDelegate>
@end
@implementation PluginRequestDelegate
- (void)URLSession:(NSURLSession *)session task:(NSURLSessionTask *)task
    willPerformHTTPRedirection:(NSHTTPURLResponse *)response newRequest:(NSURLRequest *)request
    completionHandler:(void (^)(NSURLRequest *))completionHandler {
    completionHandler(nil);
}
@end

static NSDictionary *PluginReadURL(NSURL *url, NSURL *origin, NSTimeInterval timeout) {
    if (!PluginSameOrigin(url, origin) || timeout <= 0) return nil;
    NSURLSessionConfiguration *configuration = NSURLSessionConfiguration.ephemeralSessionConfiguration;
    configuration.HTTPCookieStorage = nil;
    configuration.URLCredentialStorage = nil;
    configuration.timeoutIntervalForResource = timeout;
    NSURLSession *session = [NSURLSession sessionWithConfiguration:configuration
        delegate:[PluginRequestDelegate new] delegateQueue:nil];
    NSMutableURLRequest *request = [NSMutableURLRequest requestWithURL:url];
    request.timeoutInterval = timeout;
    [request setValue:@"NuvioLegacy-iPad" forHTTPHeaderField:@"User-Agent"];
    dispatch_semaphore_t finished = dispatch_semaphore_create(0);
    __block NSDictionary *responseData = nil;
    NSURLSessionDownloadTask *task = [session downloadTaskWithRequest:request completionHandler:^(NSURL *file, NSURLResponse *response, NSError *error) {
        NSNumber *size = nil;
        if (!error && file && PluginSameOrigin(response.URL, origin) &&
            [file getResourceValue:&size forKey:NSURLFileSizeKey error:NULL] && size.unsignedLongLongValue <= 1024 * 1024) {
            NSString *body = [NSString stringWithContentsOfURL:file encoding:NSUTF8StringEncoding error:NULL];
            if (body) responseData = @{@"body":body, @"status":@([(NSHTTPURLResponse *)response statusCode])};
        }
        dispatch_semaphore_signal(finished);
    }];
    [task resume];
    [session finishTasksAndInvalidate];
    if (dispatch_semaphore_wait(finished, dispatch_time(DISPATCH_TIME_NOW, (int64_t)(timeout * NSEC_PER_SEC)))) {
        [session invalidateAndCancel];
        return nil;
    }
    return responseData;
}

@interface PluginInvocation : NSObject
@property (strong) NSURL *origin;
@property NSTimeInterval deadline;
@property NSUInteger networkRequests;
@property BOOL blockedOrigin;
@property (copy) NSSet<NSString *> *allowedHosts;
@property (strong) NSMutableOrderedSet<NSString *> *requestedHosts;
@end
@implementation PluginInvocation
@end

static int PluginInterrupted(JSRuntime *runtime, void *opaque) {
    PluginInvocation *call = (__bridge PluginInvocation *)opaque;
    return NSProcessInfo.processInfo.systemUptime >= call.deadline;
}

static JSValue PluginFetch(JSContext *ctx, JSValueConst selfValue, int argc, JSValueConst *argv) {
    PluginInvocation *call = (__bridge PluginInvocation *)JS_GetContextOpaque(ctx);
    if (!call.origin || argc != 1 || ++call.networkRequests > 5) return JS_ThrowTypeError(ctx, "Plugin request not available");
    const char *input = JS_ToCString(ctx, argv[0]);
    if (!input) return JS_EXCEPTION;
    NSString *address = [NSString stringWithUTF8String:input];
    JS_FreeCString(ctx, input);
    NSURL *url = [NSURL URLWithString:address ?: @"" relativeToURL:call.origin].absoluteURL;
    if (!PluginMayRequestURL(url, call.origin, call.allowedHosts, call.requestedHosts)) {
        call.blockedOrigin = YES;
        return JS_ThrowTypeError(ctx, "Plugin request outside repository origin");
    }
    NSDictionary *response = PluginReadURL(url, url, MIN(5, call.deadline - NSProcessInfo.processInfo.systemUptime));
    if (!response) return JS_ThrowTypeError(ctx, "Plugin HTTPS request failed");
    JSValue result = JS_NewObject(ctx);
    if (JS_IsException(result)) return result;
    JS_SetPropertyStr(ctx, result, "status", JS_NewInt32(ctx, [response[@"status"] intValue]));
    NSData *body = [response[@"body"] dataUsingEncoding:NSUTF8StringEncoding];
    JS_SetPropertyStr(ctx, result, "body", JS_NewStringLen(ctx, body.bytes ?: "", body.length));
    return result;
}

static NSArray *RunPluginScript(NSString *script, NSArray *args, NSString *scraperID, NSURL *origin,
    NSTimeInterval limit, NSSet<NSString *> *allowedHosts, NSMutableOrderedSet<NSString *> *requestedHosts, BOOL *blockedOrigin) {
    NSUInteger codeLength = [script lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
    if (!codeLength || codeLength > 1024 * 1024) return nil;
    NSData *argsJSON = [NSJSONSerialization dataWithJSONObject:args options:0 error:NULL];
    if (!argsJSON) return nil;
    NSString *arguments = [[NSString alloc] initWithData:argsJSON encoding:NSUTF8StringEncoding];
    if (!arguments) return nil;
    JSRuntime *runtime = JS_NewRuntime();
    if (!runtime) return nil;
    JS_SetMemoryLimit(runtime, 24 * 1024 * 1024);
    JS_SetMaxStackSize(runtime, 384 * 1024);
    __attribute__((objc_precise_lifetime)) PluginInvocation *call = [PluginInvocation new];
    call.origin = origin;
    call.allowedHosts = allowedHosts;
    call.requestedHosts = requestedHosts;
    call.deadline = NSProcessInfo.processInfo.systemUptime + limit;
    JS_SetInterruptHandler(runtime, PluginInterrupted, (__bridge void *)call);
    JSContext *ctx = JS_NewContext(runtime);
    if (!ctx) { JS_FreeRuntime(runtime); return nil; }
    JS_SetContextOpaque(ctx, (__bridge void *)call);
    JSValue global = JS_GetGlobalObject(ctx);
    JS_SetPropertyStr(ctx, global, "__nuvioFetch", JS_NewCFunction(ctx, PluginFetch, "pluginFetch", 1));
    JS_SetPropertyStr(ctx, global, "__nuvioArguments", JS_ParseJSON(ctx, arguments.UTF8String, argsJSON.length, "arguments"));
    JS_SetPropertyStr(ctx, global, "SCRAPER_ID", JS_NewString(ctx, scraperID.UTF8String ?: ""));
    JS_FreeValue(ctx, global);

    static const char *bootstrap =
        "globalThis.module={exports:{}};globalThis.exports=module.exports;"
        "globalThis.global=globalThis;globalThis.window=globalThis;globalThis.self=globalThis;"
        "globalThis.SCRAPER_SETTINGS={};"
        "globalThis.console={log(){},warn(){},error(){},debug(){},info(){}};"
        "globalThis.fetch=async function(url,options){"
        "if(options && (options.body || options.headers || (options.method && options.method.toUpperCase()!=='GET')))"
        "throw new Error('Unsupported request');"
        "const r=__nuvioFetch(String(url));"
        "return {status:r.status,ok:r.status>=200&&r.status<300,text:async()=>r.body,json:async()=>JSON.parse(r.body)};"
        "};";
    static const char *invoke =
        "(async function(){"
        "const f=module.exports.getStreams||globalThis.getStreams;"
        "if(typeof f!=='function')return [];"
        "const a=__nuvioArguments;"
        "return await f(a[0],a[1],a[2]??undefined,a[3]??undefined);"
        "})()";

    NSArray *output = nil;
    JSValue initialized = JS_Eval(ctx, bootstrap, strlen(bootstrap), "bootstrap.js", JS_EVAL_TYPE_GLOBAL);
    if (!JS_IsException(initialized)) {
        JSValue loaded = JS_Eval(ctx, script.UTF8String, codeLength, "plugin.js", JS_EVAL_TYPE_GLOBAL);
        if (!JS_IsException(loaded)) {
            JSValue promise = JS_Eval(ctx, invoke, strlen(invoke), "invoke.js", JS_EVAL_TYPE_GLOBAL);
            if (!JS_IsException(promise)) {
                JSContext *jobContext = NULL;
                for (NSUInteger i = 0; i < 2048 && !PluginInterrupted(runtime, (__bridge void *)call) &&
                    JS_PromiseState(ctx, promise) == JS_PROMISE_PENDING; i++) {
                    if (JS_ExecutePendingJob(runtime, &jobContext) <= 0) break;
                }
                if (JS_PromiseState(ctx, promise) == JS_PROMISE_FULFILLED) {
                    JSValue result = JS_PromiseResult(ctx, promise);
                    JSValue json = JS_JSONStringify(ctx, result, JS_UNDEFINED, JS_UNDEFINED);
                    if (!JS_IsException(json) && !JS_IsUndefined(json)) {
                        size_t length = 0;
                        const char *bytes = JS_ToCStringLen(ctx, &length, json);
                        if (bytes && length <= 512 * 1024) {
                            NSData *data = [NSData dataWithBytes:bytes length:length];
                            id response = [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL];
                            if ([response isKindOfClass:NSArray.class]) output = response;
                        }
                        if (bytes) JS_FreeCString(ctx, bytes);
                    }
                    JS_FreeValue(ctx, json);
                    JS_FreeValue(ctx, result);
                }
            }
            JS_FreeValue(ctx, promise);
        }
        JS_FreeValue(ctx, loaded);
    }
    JS_FreeValue(ctx, initialized);
    JS_FreeContext(ctx);
    JS_FreeRuntime(runtime);
    if (blockedOrigin) *blockedOrigin = call.blockedOrigin;
    return output;
}
