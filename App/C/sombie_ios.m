#import <UIKit/UIKit.h>
#import <QuartzCore/QuartzCore.h>
#import <dispatch/dispatch.h>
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

@interface SombieOverlayWindow : UIWindow
@end

@implementation SombieOverlayWindow

- (UIView *)hitTest:(CGPoint)point withEvent:(UIEvent *)event {
    (void)point;
    (void)event;
    return nil;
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

// ---- iPhone keyboard input -------------------------------------------------
// The game uses SDL's text input API (SDL_StartTextInput and
// SDL_StartTextInputWithProperties). SDL3 on iOS puts a hidden text field in
// the SDL window; this controller adds a tiny visible text field in a small
// key window of its own, makes it first responder so the iPhone keyboard
// opens, and forwards typed text, backspace and return into SDL's event queue.

static const NSInteger kSombieTextFieldTag = 0x53424B42;

@interface SombieTextInput : NSObject <UITextFieldDelegate>
- (BOOL)isActive;
- (void)setSdlWindow:(UIWindow *)window;
- (UIWindow *)sdlWindow;
- (BOOL)activateWithSdlWindow:(UIWindow *)sdlWindow;
- (void)assertActive;
- (void)deactivate;
@end

@implementation SombieTextInput {
    UIWindow *_overlayWindow;
    UITextField *_field;
    NSString *_committed;
    NSString *_obligate;
    UIWindow *_sdlWindow;
    BOOL _active;
}

+ (instancetype)shared {
    static SombieTextInput *shared = nil;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        shared = [[SombieTextInput alloc] init];
    });
    return shared;
}

- (instancetype)init {
    self = [super init];
    if (self) {
        _obligate = [@"" stringByPaddingToLength:64 withString:@" " startingAtIndex:0];
        _committed = _obligate;
        NSNotificationCenter *center = [NSNotificationCenter defaultCenter];
        [center addObserver:self selector:@selector(keyboardWillShow:) name:UIKeyboardWillShowNotification object:nil];
        [center addObserver:self selector:@selector(keyboardWillHide:) name:UIKeyboardWillHideNotification object:nil];
        [center addObserver:self selector:@selector(fieldChanged:) name:UITextFieldTextDidChangeNotification object:nil];
    }
    return self;
}

- (BOOL)isActive { return _active; }
- (UIWindow *)sdlWindow { return _sdlWindow; }
- (void)setSdlWindow:(UIWindow *)window { _sdlWindow = window; }

- (void)keyboardWillShow:(NSNotification *)note {
    NSValue *value = note.userInfo[UIKeyboardFrameEndUserInfoKey];
    CGRect r = value ? [value CGRectValue] : CGRectZero;
    sombie_log("[kbd] keyboard will show (height %.0f) appState=%ld", (double)r.size.height, (long)[UIApplication sharedApplication].applicationState);
}

- (void)keyboardWillHide:(NSNotification *)note {
    (void)note;
    sombie_log("[kbd] keyboard will hide appState=%ld", (long)[UIApplication sharedApplication].applicationState);
}

- (void)createOverlayIfNeeded {
    if (_overlayWindow) return;
    SombieOverlayWindow *w = nil;
    if (@available(iOS 13.0, *)) {
        UIWindowScene *scene = _sdlWindow.windowScene;
        if (!scene) {
            for (UIScene *s in [UIApplication sharedApplication].connectedScenes) {
                if ([s isKindOfClass:[UIWindowScene class]]) {
                    scene = (UIWindowScene *)s;
                    if (s.activationState == UISceneActivationStateForegroundActive) break;
                }
            }
        }
        if (scene) {
            w = [[SombieOverlayWindow alloc] initWithWindowScene:scene];
            w.frame = scene.coordinateSpace.bounds;
        }
    }
    if (!w) w = [[SombieOverlayWindow alloc] initWithFrame:[UIScreen mainScreen].bounds];
    w.windowLevel = UIWindowLevelAlert + 1;
    w.backgroundColor = [UIColor clearColor];
    w.opaque = NO;
    UIViewController *vc = [[UIViewController alloc] initWithNibName:nil bundle:nil];
    vc.view.frame = w.bounds;
    vc.view.backgroundColor = [UIColor clearColor];
    w.rootViewController = vc;
    _field = [[UITextField alloc] initWithFrame:CGRectMake(100, 100, 2, 2)];
    _field.tag = kSombieTextFieldTag;
    _field.delegate = self;
    _field.hidden = NO;
    _field.alpha = 1.0f;
    _field.backgroundColor = [UIColor clearColor];
    _field.textColor = [UIColor clearColor];
    _field.tintColor = [UIColor clearColor];
    _field.autocorrectionType = UITextAutocorrectionTypeNo;
    _field.autocapitalizationType = UITextAutocapitalizationTypeNone;
    _field.spellCheckingType = UITextSpellCheckingTypeNo;
    _field.keyboardType = UIKeyboardTypeDefault;
    _field.secureTextEntry = NO;
    _field.enablesReturnKeyAutomatically = NO;
    _field.textContentType = nil;
    _field.text = _obligate;
    _committed = _obligate;
    [vc.view addSubview:_field];
    _overlayWindow = w;
}

- (void)resetState {
    _field.text = _obligate;
    _committed = _obligate;
}

- (BOOL)activateWithSdlWindow:(UIWindow *)sdlWindow {
    if (sdlWindow) _sdlWindow = sdlWindow;
    [self createOverlayIfNeeded];
    [_overlayWindow makeKeyAndVisible];
    BOOL ok = [_field becomeFirstResponder];
    _active = ok;
    sombie_log("[kbd] overlay field firstResponder=%d keyWindow=%d fieldWindow=%d fieldScene=%p isFirst=%d appState=%ld",
               ok ? 1 : 0, _overlayWindow.isKeyWindow ? 1 : 0, _field.window ? 1 : 0,
               _field.window ? (__bridge void *)(_field.window.windowScene) : NULL,
               _field.isFirstResponder ? 1 : 0, (long)[UIApplication sharedApplication].applicationState);
    return ok;
}

- (void)assertActive {
    if (!_active) return;
    [self createOverlayIfNeeded];
    if (!_overlayWindow.isKeyWindow) [_overlayWindow makeKeyAndVisible];
    if (!_field.isFirstResponder) {
        BOOL ok = [_field becomeFirstResponder];
        sombie_log("[kbd] re-focus overlay field=%d", ok ? 1 : 0);
    }
}

- (void)deactivate {
    if (_field) {
        if (_field.isFirstResponder) [_field resignFirstResponder];
        [self resetState];
    }
    if (_overlayWindow) _overlayWindow.hidden = YES;
    if (_sdlWindow) [_sdlWindow makeKeyAndVisible];
    _active = NO;
}

- (void)textFieldDidBeginEditing:(UITextField *)textField {
    (void)textField;
    sombie_log("[kbd] field did begin editing");
}

- (void)textFieldDidEndEditing:(UITextField *)textField {
    (void)textField;
    sombie_log("[kbd] field did end editing");
}

- (BOOL)textField:(UITextField *)textField shouldChangeCharactersInRange:(NSRange)range replacementString:(NSString *)string {
    (void)range;
    if (textField.markedTextRange == nil && string.length == 0 && textField.text.length < 16) {
        [self resetState];
    }
    return YES;
}

- (BOOL)textFieldShouldReturn:(UITextField *)textField {
    (void)textField;
    sombie_sdl_input_return();
    return YES;
}

- (void)fieldChanged:(NSNotification *)note {
    if (!_field || note.object != _field) return;
    if (_field.markedTextRange != nil) return;
    NSString *text = _field.text ?: @"";
    NSUInteger compareLength = MIN(text.length, _committed.length);
    NSUInteger matchLength = 0;
    while (matchLength < compareLength &&
           [_committed characterAtIndex:matchLength] == [text characterAtIndex:matchLength]) {
        matchLength++;
    }
    if (matchLength < _committed.length) {
        const char *removed = [[_committed substringFromIndex:matchLength] UTF8String];
        size_t deleteLength = 0;
        for (const unsigned char *p = (const unsigned char *)removed; p && *p; p++) {
            if ((*p & 0xC0) != 0x80) deleteLength++;
        }
        while (deleteLength > 0) {
            sombie_sdl_input_backspace();
            deleteLength--;
        }
    }
    if (matchLength < text.length) {
        NSString *pending = [text substringFromIndex:matchLength];
        sombie_sdl_input_text([pending UTF8String]);
    }
    _committed = text;
}

@end

static UITextField *sombie_find_sdl_field(UIView *view) {
    if ([view isKindOfClass:[UITextField class]] && view.tag != kSombieTextFieldTag) {
        return (UITextField *)view;
    }
    for (UIView *sub in view.subviews) {
        UITextField *f = sombie_find_sdl_field(sub);
        if (f) return f;
    }
    return nil;
}

static void sombie_prepare_sdl_text_field(UIWindow *sdl) {
    UITextField *field = sdl ? sombie_find_sdl_field(sdl) : nil;
    if (!field) return;
    field.hidden = NO;
    field.alpha = 1.0f;
    field.backgroundColor = [UIColor clearColor];
    field.textColor = [UIColor clearColor];
    field.tintColor = [UIColor clearColor];
    CGRect frame = field.frame;
    if (frame.size.width < 1 || frame.size.height < 1) {
        field.frame = CGRectMake(4, 4, 2, 2);
    }
    sombie_log("[kbd] prepared SDL text field %p hidden=%d alpha=%.2f frame=%d,%d %dx%d",
               (__bridge void *)field, field.hidden ? 1 : 0, (double)field.alpha,
               (int)field.frame.origin.x, (int)field.frame.origin.y,
               (int)field.frame.size.width, (int)field.frame.size.height);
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

void sombie_ios_keyboard_before_start(void *uiwindow_handle) {
    sombie_on_main(^{
        SombieTextInput *ti = [SombieTextInput shared];
        UIWindow *sdl = (__bridge UIWindow *)uiwindow_handle;
        if (!sdl) sdl = [ti sdlWindow];
        if (sdl) [ti setSdlWindow:sdl];
        UIWindow *key = nil;
        NSArray<UIWindow *> *wins = sombie_all_windows();
        for (UIWindow *w in wins) {
            if (w.isKeyWindow) { key = w; break; }
        }
        long sceneState = -1;
        for (UIScene *sc in [UIApplication sharedApplication].connectedScenes) {
            sceneState = (long)sc.activationState;
            break;
        }
        sombie_log("[kbd] start: scenes=%lu sceneState=%ld appState=%ld windows=%lu key=%p sdl=%p sdlScene=%p sdlKey=%d sdlHidden=%d active=%d",
                   (unsigned long)[UIApplication sharedApplication].connectedScenes.count,
                   sceneState, (long)[UIApplication sharedApplication].applicationState,
                   (unsigned long)wins.count, (__bridge void *)key, (__bridge void *)sdl,
                   sdl ? (__bridge void *)(sdl.windowScene) : NULL,
                   sdl ? (sdl.isKeyWindow ? 1 : 0) : -1, sdl ? (sdl.hidden ? 1 : 0) : -1,
                   [ti isActive] ? 1 : 0);
        if (![ti isActive] && sdl && !sdl.isKeyWindow) {
            [sdl makeKeyAndVisible];
            sombie_log("[kbd] sdl window made key: key=%d hidden=%d",
                       sdl.isKeyWindow ? 1 : 0, sdl.hidden ? 1 : 0);
        }
        if (![ti isActive]) sombie_prepare_sdl_text_field(sdl);
    });
}

void sombie_ios_keyboard_after_start(void *uiwindow_handle) {
    sombie_on_main(^{
        SombieTextInput *ti = [SombieTextInput shared];
        UIWindow *sdl = (__bridge UIWindow *)uiwindow_handle;
        if (!sdl) sdl = [ti sdlWindow];
        if (sdl) [ti setSdlWindow:sdl];
        if ([ti isActive]) {
            [ti assertActive];
            return;
        }
        UITextField *sdlField = sdl ? sombie_find_sdl_field(sdl) : nil;
        sombie_log("[kbd] after start: sdlField=%p firstResponder=%d hidden=%d window=%d",
                   (__bridge void *)sdlField,
                   sdlField ? (sdlField.isFirstResponder ? 1 : 0) : -1,
                   sdlField ? (sdlField.hidden ? 1 : 0) : -1,
                   sdlField && sdlField.window ? 1 : 0);
        if (sdlField) {
            if (!sdlField.isFirstResponder) {
                if (sdl && !sdl.isKeyWindow) [sdl makeKeyAndVisible];
                BOOL ok = [sdlField becomeFirstResponder];
                sombie_log("[kbd] SDL field becomeFirstResponder=%d key=%d",
                           ok ? 1 : 0, sdl ? (sdl.isKeyWindow ? 1 : 0) : -1);
            }
        }
        [ti activateWithSdlWindow:sdl];
    });
}

void sombie_ios_keyboard_stop(void *uiwindow_handle) {
    sombie_on_main(^{
        SombieTextInput *ti = [SombieTextInput shared];
        UIWindow *sdl = (__bridge UIWindow *)uiwindow_handle;
        if (!sdl) sdl = [ti sdlWindow];
        if (sdl) [ti setSdlWindow:sdl];
        sombie_log("[kbd] stop: active=%d", [ti isActive] ? 1 : 0);
        [ti deactivate];
    });
}
