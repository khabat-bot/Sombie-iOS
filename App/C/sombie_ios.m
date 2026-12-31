#import <UIKit/UIKit.h>
#import <AVFoundation/AVFoundation.h>
#import <QuartzCore/QuartzCore.h>
#import <dispatch/dispatch.h>
#import <objc/runtime.h>
#include "sombie_internal.h"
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
    void (^make)(void) = ^{
        mv = [[SombieMetalView alloc] initWithFrame:root.bounds];
        for (UIView *sub in root.subviews) {
            if ([sub isKindOfClass:[SombieMetalView class]]) { [sub removeFromSuperview]; break; }
        }
        [root addSubview:mv];
        [root bringSubviewToFront:mv];
        UIWindowScene *scene = win.windowScene;
        if (scene) {
            for (UIWindow *other in scene.windows) {
                if (other != win && other.windowLevel == UIWindowLevelNormal) {
                    other.hidden = YES;
                }
            }
        }
        if (!win.isKeyWindow) [win makeKeyAndVisible];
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

const char *sombie_ios_app_version(void) {
    static char buf[64];
    NSString *v = [[NSBundle mainBundle] objectForInfoDictionaryKey:@"CFBundleShortVersionString"];
    const char *s = v ? [v UTF8String] : NULL;
    snprintf(buf, sizeof(buf), "%s", s ? s : "?");
    return buf;
}

static int g_audio_session_active = 0;

void sombie_ios_audio_session_activate(void) {
    if (g_audio_session_active) return;
    NSError *error = nil;
    AVAudioSession *session = [AVAudioSession sharedInstance];
    if (![session setCategory:AVAudioSessionCategoryPlayback mode:AVAudioSessionModeDefault options:0 error:&error]) {
        sombie_log("[audio] AVAudioSession setCategory failed: %s",
                   error ? [[error localizedDescription] UTF8String] : "?");
    }
    error = nil;
    if (![session setActive:YES error:&error]) {
        sombie_log("[audio] AVAudioSession setActive failed: %s",
                   error ? [[error localizedDescription] UTF8String] : "?");
        return;
    }
    g_audio_session_active = 1;
    sombie_log("[audio] AVAudioSession playback active (rate=%.0f ch=%lu)",
               (double)session.sampleRate, (unsigned long)session.outputNumberOfChannels);
}

// ---- iPhone keyboard input -------------------------------------------------
// The game uses SDL's text input API (SDL_StartTextInput and
// SDL_StartTextInputWithProperties). SDL3 on iOS owns a UITextField in the
// SDL window and focuses it to open the iPhone keyboard. We make that field
// visible with clear colours in the SDL window and focus it again if it is not
// first responder, so SDL keeps handling text, backspace, return and keyboard
// properties itself. Keeping everything in the SDL window avoids a second
// window covering the keyboard or blocking touches.

static UIWindow *g_sombie_sdl_window = nil;

static UITextField *sombie_find_sdl_field(UIView *view) {
    if ([view isKindOfClass:[UITextField class]]) {
        return (UITextField *)view;
    }
    for (UIView *sub in view.subviews) {
        UITextField *f = sombie_find_sdl_field(sub);
        if (f) return f;
    }
    return nil;
}

static NSArray<UIWindow *> *sombie_all_windows(void) {
    NSMutableArray<UIWindow *> *arr = [NSMutableArray array];
    for (UIScene *scene in [UIApplication sharedApplication].connectedScenes) {
        if ([scene isKindOfClass:[UIWindowScene class]]) {
            [arr addObjectsFromArray:((UIWindowScene *)scene).windows];
        }
    }
    if (arr.count == 0) {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        [arr addObjectsFromArray:[UIApplication sharedApplication].windows];
#pragma clang diagnostic pop
    }
    return arr;
}

static void sombie_on_main(dispatch_block_t block) {
    if ([NSThread isMainThread]) block();
    else dispatch_sync(dispatch_get_main_queue(), block);
}

static void sombie_log_keyboard_notifications(void) {
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSNotificationCenter *center = [NSNotificationCenter defaultCenter];
        [center addObserverForName:UIKeyboardWillShowNotification object:nil queue:nil usingBlock:^(NSNotification *note) {
            CGRect r = [note.userInfo[UIKeyboardFrameEndUserInfoKey] CGRectValue];
            sombie_log("[kbd] keyboard will show height=%.0f appState=%ld",
                       (double)r.size.height, (long)[UIApplication sharedApplication].applicationState);
        }];
        [center addObserverForName:UIKeyboardWillHideNotification object:nil queue:nil usingBlock:^(NSNotification *note) {
            (void)note;
            sombie_log("[kbd] keyboard will hide appState=%ld", (long)[UIApplication sharedApplication].applicationState);
        }];
        [center addObserverForName:UIKeyboardDidShowNotification object:nil queue:nil usingBlock:^(NSNotification *note) {
            CGRect r = [note.userInfo[UIKeyboardFrameEndUserInfoKey] CGRectValue];
            sombie_log("[kbd] keyboard did show height=%.0f", (double)r.size.height);
        }];
        [center addObserverForName:UIKeyboardDidHideNotification object:nil queue:nil usingBlock:^(NSNotification *note) {
            (void)note;
            sombie_log("[kbd] keyboard did hide");
        }];
    });
}

static UITextField *sombie_prepare_sdl_text_field(UIWindow *sdl) {
    UITextField *field = sdl ? sombie_find_sdl_field(sdl) : nil;
    if (!field) return nil;
    field.hidden = NO;
    field.alpha = 1.0f;
    field.backgroundColor = [UIColor clearColor];
    field.textColor = [UIColor clearColor];
    field.tintColor = [UIColor clearColor];
    CGRect frame = field.frame;
    if (frame.size.width < 1 || frame.size.height < 1) {
        field.frame = CGRectMake(4, 4, 2, 2);
    }
    if (field.superview) [field.superview bringSubviewToFront:field];
    return field;
}

void sombie_ios_keyboard_before_start(void *uiwindow_handle) {
    sombie_on_main(^{
        sombie_log_keyboard_notifications();
        UIWindow *sdl = (__bridge UIWindow *)uiwindow_handle;
        if (sdl) g_sombie_sdl_window = sdl;
        else sdl = g_sombie_sdl_window;
        UIWindow *key = nil;
        NSArray<UIWindow *> *wins = sombie_all_windows();
        for (UIWindow *w in wins) {
            if (w.isKeyWindow) key = w;
            sombie_log("[kbd] window %p %s level=%.0f hidden=%d alpha=%.2f key=%d frame=%d,%d %dx%d",
                       (__bridge void *)w, object_getClassName(w), (double)w.windowLevel,
                       w.hidden ? 1 : 0, (double)w.alpha, w.isKeyWindow ? 1 : 0,
                       (int)w.frame.origin.x, (int)w.frame.origin.y,
                       (int)w.frame.size.width, (int)w.frame.size.height);
        }
        long sceneState = -1;
        for (UIScene *sc in [UIApplication sharedApplication].connectedScenes) {
            sceneState = (long)sc.activationState;
            break;
        }
        sombie_log("[kbd] start: scenes=%lu sceneState=%ld appState=%ld windows=%lu key=%p sdl=%p sdlScene=%p sdlKey=%d sdlHidden=%d",
                   (unsigned long)[UIApplication sharedApplication].connectedScenes.count,
                   sceneState, (long)[UIApplication sharedApplication].applicationState,
                   (unsigned long)wins.count, (__bridge void *)key, (__bridge void *)sdl,
                   sdl ? (__bridge void *)(sdl.windowScene) : NULL,
                   sdl ? (sdl.isKeyWindow ? 1 : 0) : -1, sdl ? (sdl.hidden ? 1 : 0) : -1);
        if (sdl && !sdl.isKeyWindow) {
            [sdl makeKeyAndVisible];
            sombie_log("[kbd] sdl window made key: key=%d hidden=%d",
                       sdl.isKeyWindow ? 1 : 0, sdl.hidden ? 1 : 0);
        }
        UITextField *field = sombie_prepare_sdl_text_field(sdl);
        if (field) {
            sombie_log("[kbd] prepared SDL text field %p hidden=%d alpha=%.2f frame=%d,%d %dx%d",
                       (__bridge void *)field, field.hidden ? 1 : 0, (double)field.alpha,
                       (int)field.frame.origin.x, (int)field.frame.origin.y,
                       (int)field.frame.size.width, (int)field.frame.size.height);
        } else {
            sombie_log("[kbd] prepared SDL text field (none)");
        }
    });
}

void sombie_ios_keyboard_after_start(void *uiwindow_handle) {
    sombie_on_main(^{
        UIWindow *sdl = (__bridge UIWindow *)uiwindow_handle;
        if (sdl) g_sombie_sdl_window = sdl;
        else sdl = g_sombie_sdl_window;
        UITextField *field = sdl ? sombie_find_sdl_field(sdl) : nil;
        sombie_log("[kbd] after start: sdlKey=%d field=%p firstResponder=%d hidden=%d window=%d",
                   sdl ? (sdl.isKeyWindow ? 1 : 0) : -1, (__bridge void *)field,
                   field ? (field.isFirstResponder ? 1 : 0) : -1,
                   field ? (field.hidden ? 1 : 0) : -1,
                   field && field.window ? 1 : 0);
        if (field && !field.isFirstResponder) {
            if (sdl && !sdl.isKeyWindow) [sdl makeKeyAndVisible];
            BOOL ok = [field becomeFirstResponder];
            sombie_log("[kbd] SDL field becomeFirstResponder=%d", ok ? 1 : 0);
        }
        if (field && field.isFirstResponder) {
            // Let UIKit and the keyboard service process the focus change before
            // returning to the game loop.
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.05, false);
        }
    });
}

void sombie_ios_keyboard_stop(void *uiwindow_handle) {
    sombie_on_main(^{
        UIWindow *sdl = (__bridge UIWindow *)uiwindow_handle;
        if (sdl) g_sombie_sdl_window = sdl;
        else sdl = g_sombie_sdl_window;
        UITextField *field = sdl ? sombie_find_sdl_field(sdl) : nil;
        sombie_log("[kbd] stop: sdlKey=%d fieldFirstResponder=%d",
                   sdl ? (sdl.isKeyWindow ? 1 : 0) : -1,
                   field ? (field.isFirstResponder ? 1 : 0) : -1);
        if (field && field.isFirstResponder) [field resignFirstResponder];
    });
}
