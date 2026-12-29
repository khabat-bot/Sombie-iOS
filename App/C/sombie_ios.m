#import <UIKit/UIKit.h>
#import <QuartzCore/QuartzCore.h>
#include "sombie.h"
#include <TargetConditionals.h>

@interface SombieMetalView : UIView
@end

@implementation SombieMetalView

+ (Class)layerClass {
    return [CAMetalLayer class];
}

- (instancetype)initWithFrame:(CGRect)frame {
    self = [super initWithFrame:frame];
    if (self) {
        self.userInteractionEnabled = NO;
        self.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
        self.backgroundColor = [UIColor blackColor];
        CAMetalLayer *layer = (CAMetalLayer *)self.layer;
        layer.contentsScale = [UIScreen mainScreen].scale;
        layer.framebufferOnly = YES;
        layer.drawableSize = CGSizeMake(frame.size.width * layer.contentsScale,
                                        frame.size.height * layer.contentsScale);
    }
    return self;
}

- (void)layoutSubviews {
    [super layoutSubviews];
    CAMetalLayer *layer = (CAMetalLayer *)self.layer;
    CGFloat scale = [UIScreen mainScreen].scale;
    if (scale <= 0) scale = 1;
    layer.contentsScale = scale;
    layer.frame = self.bounds;
    layer.drawableSize = CGSizeMake(self.bounds.size.width * scale, self.bounds.size.height * scale);
}

@end

static UIWindow *sombie_find_key_window(void) {
    UIWindow *key = nil;
    for (UIScene *scene in [UIApplication sharedApplication].connectedScenes) {
        if (scene.activationState == UISceneActivationStateForegroundActive && [scene isKindOfClass:[UIWindowScene class]]) {
            for (UIWindow *w in ((UIWindowScene *)scene).windows) {
                if (w.isKeyWindow) { key = w; break; }
            }
        }
    }
    if (!key) {
        for (UIScene *scene in [UIApplication sharedApplication].connectedScenes) {
            if ([scene isKindOfClass:[UIWindowScene class]]) {
                key = ((UIWindowScene *)scene).windows.firstObject;
                if (key) break;
            }
        }
    }
    if (!key) key = [UIApplication sharedApplication].keyWindow;
    return key;
}

void *sombie_ios_make_metal_layer(void *uiwindow_handle) {
    UIWindow *win = (__bridge UIWindow *)uiwindow_handle;
    if (!win) win = sombie_find_key_window();
    if (!win) {
        NSLog(@"[sombie-ios] no UIWindow for Metal layer");
        return NULL;
    }
    UIViewController *vc = win.rootViewController;
    UIView *root = vc ? vc.view : nil;
    if (!root) root = win;
    if (!root) {
        NSLog(@"[sombie-ios] UIWindow has no root view");
        return NULL;
    }
    __block SombieMetalView *mv = nil;
    void (^make)(void) = ^{ MU_SOMBIE_MAKE:;
        mv = [[SombieMetalView alloc] initWithFrame:root.bounds];
        for (UIView *sub in root.subviews) {
            if ([sub isKindOfClass:[SombieMetalView class]]) { [sub removeFromSuperview]; break; }
        }
        [root addSubview:mv];
        [root bringSubviewToFront:mv];
    };
    if ([NSThread isMainThread]) make();
    else dispatch_sync(dispatch_get_main_queue(), make);
    if (!mv) return NULL;
    return (__bridge void *)mv.layer;
}

void sombie_ios_set_layer_size(void *layer_handle, int width, int height) {
    if (!layer_handle || width <= 0 || height <= 0) return;
    void (^set)(void) = ^{
        CAMetalLayer *layer = (__bridge CAMetalLayer *)layer_handle;
        layer.drawableSize = CGSizeMake(width, height);
    };
    if ([NSThread isMainThread]) set();
    else dispatch_async(dispatch_get_main_queue(), set);
}

void sombie_ios_open_url(const char *url) {
    if (!url) return;
    NSString *s = [NSString stringWithUTF8String:url];
    NSURL *u = s ? [NSURL URLWithString:s] : nil;
    if (!u) return;
    dispatch_async(dispatch_get_main_queue(), ^{
        [[UIApplication sharedApplication] openURL:u options:@{} completionHandler:nil];
    });
}

void sombie_ios_os_log(const char *message) {
    if (!message) return;
    NSLog(@"[sombie] %s", message);
}

int sombie_ios_is_device(void) {
#if TARGET_OS_SIMULATOR
    return 0;
#else
    return 1;
#endif
}
