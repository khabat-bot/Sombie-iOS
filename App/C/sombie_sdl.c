#define _GNU_SOURCE
#include "sombie_internal.h"
#include <SDL3/SDL.h>
#include <unistd.h>

extern const char *SDL_CreateTemporaryString(const char *string);

// ---- ANativeWindow stand-in -------------------------------------------------

typedef struct {
    int refcount;
    void *sdl_window;
    void *metal_layer;
    int width;
    int height;
} sombie_anative_window;

static sombie_anative_window g_anative = { 1, NULL, NULL, 0, 0 };
static void *g_sdl_window;

void *sombie_anative_get_layer(void *window) {
    sombie_anative_window *w = window ? (sombie_anative_window *)window : &g_anative;
    return w->metal_layer;
}

void sombie_anative_acquire(void *window) {
    sombie_anative_window *w = window ? (sombie_anative_window *)window : &g_anative;
    w->refcount++;
}

void sombie_anative_release(void *window) {
    sombie_anative_window *w = window ? (sombie_anative_window *)window : &g_anative;
    if (w->refcount > 0) w->refcount--;
}

void sombie_anative_set_buffers_geometry(void *window, int width, int height, int format) {
    (void)format;
    sombie_anative_window *w = window ? (sombie_anative_window *)window : &g_anative;
    w->width = width;
    w->height = height;
    sombie_log("[anw] setBuffersGeometry(%d x %d)", width, height);
    if (w->metal_layer) sombie_ios_set_layer_size(w->metal_layer, width, height);
}

int sombie_android_native_window_width(void) { return g_anative.width; }
int sombie_android_native_window_height(void) { return g_anative.height; }
void sombie_android_native_window_set_layer(void *layer_handle, int width, int height) {
    g_anative.metal_layer = layer_handle;
    g_anative.width = width;
    g_anative.height = height;
}

// ---- SDL wrappers -----------------------------------------------------------

static bool sombie_SDL_Init(SDL_InitFlags flags) {
    sombie_log("[sdl] SDL_Init(0x%x)", (unsigned)flags);
    bool ok = SDL_Init(flags);
    if (!ok) {
        sombie_log("[sdl] SDL_Init failed: %s", SDL_GetError());
        return false;
    }
    const char *game = sombie_bionic_game_dir();
    if (game && *game) chdir(game);
    sombie_log("[sdl] video driver=%s, cwd now %s", SDL_GetCurrentVideoDriver(), game ? game : "?");
    return true;
}

static float g_sombie_render_scale = 0.75f;
static int g_sombie_monitor_hz = 0;

void sombie_set_render_scale(float scale) {
    if (!(scale > 0.25f)) scale = 1.0f;
    if (scale > 1.0f) scale = 1.0f;
    g_sombie_render_scale = scale;
}

void sombie_set_monitor_hz(int hz) {
    g_sombie_monitor_hz = hz > 0 ? hz : 0;
}

static void sombie_scaled_window_pixels(SDL_Window *window, int *w, int *h) {
    int pw = 0, ph = 0;
    if (window) SDL_GetWindowSizeInPixels(window, &pw, &ph);
    float scale = g_sombie_render_scale;
    if (!(scale > 0.25f)) scale = 1.0f;
    if (scale > 1.0f) scale = 1.0f;
    pw = (int)((float)pw * scale);
    ph = (int)((float)ph * scale);
    if (pw > 0) pw = (pw / 5) * 5;
    if (ph > 0) ph = (ph / 5) * 5;
    if (w) *w = pw;
    if (h) *h = ph;
}

static SDL_Window *sombie_SDL_CreateWindow(const char *title, int w, int h, SDL_WindowFlags flags) {
    flags |= SDL_WINDOW_HIGH_PIXEL_DENSITY;
    sombie_log("[sdl] SDL_CreateWindow(\"%s\", %d, %d, 0x%llx)", title ? title : "", w, h, (unsigned long long)flags);
    SDL_Window *win = SDL_CreateWindow(title, w, h, flags);
    if (!win) {
        sombie_log("[sdl] SDL_CreateWindow failed: %s", SDL_GetError());
        return NULL;
    }
    g_sdl_window = win;
    g_anative.sdl_window = win;
    SDL_PropertiesID props = SDL_GetWindowProperties(win);
    void *uiwindow = SDL_GetPointerProperty(props, "SDL.window.uikit.window", NULL);
    int pw = w, ph = h;
    sombie_scaled_window_pixels(win, &pw, &ph);
    if (pw < 1 || ph < 1) {
        SDL_GetWindowSizeInPixels(win, &pw, &ph);
    }
    sombie_log("[sdl] window created: uiwindow=%p size=%dx%d scale=%.2f",
               uiwindow, pw, ph, (double)g_sombie_render_scale);
    void *layer = sombie_ios_make_metal_layer(uiwindow);
    if (layer) {
        g_anative.metal_layer = layer;
        g_anative.width = pw;
        g_anative.height = ph;
        sombie_ios_set_layer_size(layer, pw, ph);
        sombie_log("[sdl] Metal layer attached (%p)", layer);
    } else {
        sombie_log("[sdl] WARNING: no UIWindow to attach Metal layer to");
    }
    return win;
}

static SDL_IOStream *sombie_SDL_IOFromFile(const char *file, const char *mode) {
    char pb[PATH_MAX];
    const char *mapped = sombie_remap_game_path(file, pb, sizeof(pb));
    SDL_IOStream *s = SDL_IOFromFile(mapped, mode);
    if (!s) sombie_log("[sdl] SDL_IOFromFile failed: %s", file ? file : "");
    return s;
}

static void *sombie_SDL_GetPointerProperty(SDL_PropertiesID props, const char *name, void *default_value) {
    if (name && strcmp(name, "SDL.window.android.window") == 0) {
        if (g_anative.metal_layer) return &g_anative;
        sombie_log("[sdl] SDL_GetPointerProperty(android.window) before Metal layer exists");
        return default_value;
    }
    if (name && strncmp(name, "SDL.window.android.", 19) == 0) {
        sombie_log("[sdl] unhandled Android window property %s", name);
        return default_value;
    }
    return SDL_GetPointerProperty(props, name, default_value);
}

// ---- Android-only SDL3 compat calls ----------------------------------------

void *sombie_compat_SDL_GetAndroidJNIEnv(void) { return sombie_jni_env(); }
void *sombie_compat_SDL_GetAndroidActivity(void) { return sombie_jni_activity(); }
const char *sombie_compat_SDL_GetAndroidInternalStoragePath(void) {
    const char *p = sombie_bionic_game_dir();
    if (!p || !*p) p = "/data/data/sombie.app/files";
    return p;
}
int sombie_compat_SDL_GetAndroidSDKVersion(void) { return 33; }
int sombie_compat_SDL_RequestAndroidPermission(const char *permission) {
    sombie_log("[sdl] Android permission request (not available on iOS): %s", permission ? permission : "?");
    return 0; // false
}

static void *sombie_sdl_uiwindow(SDL_Window *window) {
    if (!window) window = (SDL_Window *)g_sdl_window;
    if (!window) return NULL;
    SDL_PropertiesID props = SDL_GetWindowProperties(window);
    return SDL_GetPointerProperty(props, "SDL.window.uikit.window", NULL);
}

// The game was written for Android SDL, where window coordinates and mouse
// coordinates are in pixels. On iOS SDL reports points and only
// SDL_GetWindowSizeInPixels returns pixels, so we present the pixel size as the
// window coordinate space and scale mouse/safe-area/text-input coordinates to
// match.
static void sombie_window_pixel_scale(SDL_Window *window, float *sx, float *sy) {
    int lw = 0, lh = 0, pw = 0, ph = 0;
    SDL_Window *win = window ? window : (SDL_Window *)g_sdl_window;
    if (win) {
        SDL_GetWindowSize(win, &lw, &lh);
        sombie_scaled_window_pixels(win, &pw, &ph);
    }
    if (sx) *sx = (lw > 0 && pw > 0) ? (float)pw / (float)lw : 1.0f;
    if (sy) *sy = (lh > 0 && ph > 0) ? (float)ph / (float)lh : 1.0f;
}

static bool sombie_SDL_GetWindowSizeInPixels(SDL_Window *window, int *w, int *h) {
    int native_w = 0, native_h = 0;
    bool ok = SDL_GetWindowSizeInPixels(window, &native_w, &native_h);
    if (ok) {
        sombie_scaled_window_pixels(window, w, h);
    } else {
        if (w) *w = 0;
        if (h) *h = 0;
    }
    return ok;
}

static const SDL_DisplayMode *sombie_SDL_GetCurrentDisplayMode(SDL_DisplayID display) {
    const SDL_DisplayMode *mode = SDL_GetCurrentDisplayMode(display);
    if (!mode || g_sombie_monitor_hz <= 0) return mode;
    static SDL_DisplayMode copy;
    copy = *mode;
    copy.refresh_rate = (float)g_sombie_monitor_hz;
    copy.refresh_rate_numerator = g_sombie_monitor_hz;
    copy.refresh_rate_denominator = 1;
    return &copy;
}

static float sombie_SDL_GetWindowDisplayScale(SDL_Window *window) {
    float scale = SDL_GetWindowDisplayScale(window);
    float rs = g_sombie_render_scale;
    if (!(rs > 0.25f)) rs = 1.0f;
    if (rs > 1.0f) rs = 1.0f;
    return scale * rs;
}

static bool sombie_SDL_GetWindowSize(SDL_Window *window, int *w, int *h) {
    return sombie_SDL_GetWindowSizeInPixels(window, w, h);
}

static bool sombie_SDL_GetWindowPosition(SDL_Window *window, int *x, int *y) {
    int px = 0, py = 0;
    bool ok = SDL_GetWindowPosition(window, &px, &py);
    float sx = 1.0f, sy = 1.0f;
    sombie_window_pixel_scale(window, &sx, &sy);
    if (x) *x = (int)((float)px * sx);
    if (y) *y = (int)((float)py * sy);
    return ok;
}

static bool sombie_SDL_GetWindowSafeArea(SDL_Window *window, SDL_Rect *rect) {
    SDL_Rect r;
    memset(&r, 0, sizeof(r));
    bool ok = SDL_GetWindowSafeArea(window, &r);
    float sx = 1.0f, sy = 1.0f;
    sombie_window_pixel_scale(window, &sx, &sy);
    r.x = (int)((float)r.x * sx + 0.5f);
    r.y = (int)((float)r.y * sy + 0.5f);
    r.w = (int)((float)r.w * sx + 0.5f);
    r.h = (int)((float)r.h * sy + 0.5f);
    if (rect) *rect = r;
    return ok;
}

static SDL_MouseButtonFlags sombie_SDL_GetMouseState(float *x, float *y) {
    float mx = 0.0f, my = 0.0f;
    SDL_MouseButtonFlags buttons = SDL_GetMouseState(&mx, &my);
    float sx = 1.0f, sy = 1.0f;
    sombie_window_pixel_scale(NULL, &sx, &sy);
    if (x) *x = mx * sx;
    if (y) *y = my * sy;
    return buttons;
}

static SDL_MouseButtonFlags sombie_SDL_GetGlobalMouseState(float *x, float *y) {
    float mx = 0.0f, my = 0.0f;
    SDL_MouseButtonFlags buttons = SDL_GetGlobalMouseState(&mx, &my);
    float sx = 1.0f, sy = 1.0f;
    sombie_window_pixel_scale(NULL, &sx, &sy);
    if (x) *x = mx * sx;
    if (y) *y = my * sy;
    return buttons;
}

static SDL_MouseButtonFlags sombie_SDL_GetRelativeMouseState(float *x, float *y) {
    float mx = 0.0f, my = 0.0f;
    SDL_MouseButtonFlags buttons = SDL_GetRelativeMouseState(&mx, &my);
    float sx = 1.0f, sy = 1.0f;
    sombie_window_pixel_scale(NULL, &sx, &sy);
    if (x) *x = mx * sx;
    if (y) *y = my * sy;
    return buttons;
}

static void sombie_SDL_WarpMouseInWindow(SDL_Window *window, float x, float y) {
    float sx = 1.0f, sy = 1.0f;
    sombie_window_pixel_scale(window, &sx, &sy);
    SDL_WarpMouseInWindow(window, x / sx, y / sy);
}

static bool sombie_SDL_PollEvent(SDL_Event *event) {
    bool ok = SDL_PollEvent(event);
    if (ok && event) {
        float sx = 1.0f, sy = 1.0f;
        sombie_window_pixel_scale(NULL, &sx, &sy);
        switch (event->type) {
            case SDL_EVENT_MOUSE_MOTION:
                event->motion.x *= sx;
                event->motion.y *= sy;
                event->motion.xrel *= sx;
                event->motion.yrel *= sy;
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
            case SDL_EVENT_MOUSE_BUTTON_UP:
                event->button.x *= sx;
                event->button.y *= sy;
                break;
            case SDL_EVENT_MOUSE_WHEEL:
                event->wheel.mouse_x *= sx;
                event->wheel.mouse_y *= sy;
                break;
            default:
                break;
        }
    }
    return ok;
}

static bool sombie_SDL_StartTextInput(SDL_Window *window) {
    void *uiwin = sombie_sdl_uiwindow(window);
    sombie_log("[sdl] SDL_StartTextInput(window=%p uiwindow=%p)", (void *)window, uiwin);
    sombie_ios_keyboard_before_start(uiwin);
    bool ok = SDL_StartTextInput(window);
    sombie_log("[sdl] SDL_StartTextInput -> %d active=%d", ok ? 1 : 0, window ? (int)SDL_TextInputActive(window) : -1);
    sombie_ios_keyboard_after_start(uiwin);
    return ok;
}

static bool sombie_SDL_StartTextInputWithProperties(SDL_Window *window, SDL_PropertiesID props) {
    void *uiwin = sombie_sdl_uiwindow(window);
    sombie_log("[sdl] SDL_StartTextInputWithProperties(window=%p uiwindow=%p props=0x%x)", (void *)window, uiwin, (unsigned)props);
    sombie_ios_keyboard_before_start(uiwin);
    bool ok = SDL_StartTextInputWithProperties(window, props);
    sombie_log("[sdl] SDL_StartTextInputWithProperties -> %d active=%d", ok ? 1 : 0, window ? (int)SDL_TextInputActive(window) : -1);
    sombie_ios_keyboard_after_start(uiwin);
    return ok;
}

static bool sombie_SDL_StopTextInput(SDL_Window *window) {
    void *uiwin = sombie_sdl_uiwindow(window);
    sombie_log("[sdl] SDL_StopTextInput(window=%p)", (void *)window);
    bool ok = SDL_StopTextInput(window);
    sombie_ios_keyboard_stop(uiwin);
    return ok;
}

static bool sombie_SDL_SetTextInputArea(SDL_Window *window, const SDL_Rect *rect, int cursor) {
    static int have_last = 0;
    static int last_x = 0, last_y = 0, last_w = 0, last_h = 0, last_c = 0;
    int x = rect ? rect->x : 0, y = rect ? rect->y : 0, w = rect ? rect->w : 0, h = rect ? rect->h : 0;
    if (!have_last || x != last_x || y != last_y || w != last_w || h != last_h || cursor != last_c) {
        have_last = 1;
        last_x = x; last_y = y; last_w = w; last_h = h; last_c = cursor;
        sombie_log("[sdl] SDL_SetTextInputArea(%d,%d %dx%d cursor=%d)", x, y, w, h, cursor);
    }
    SDL_Rect scaled;
    const SDL_Rect *use = rect;
    if (rect && window) {
        int lw = 0, lh = 0, pw = 0, ph = 0;
        SDL_GetWindowSize(window, &lw, &lh);
        sombie_scaled_window_pixels(window, &pw, &ph);
        int rw = (int)((float)pw * 0.8f + 0.5f);
        int rh = (int)((float)ph * 0.8f + 0.5f);
        if (rw > 0 && rh > 0 && lw > 0 && lh > 0) {
            float fx = (float)lw / (float)rw;
            float fy = (float)lh / (float)rh;
            scaled.x = (int)((float)rect->x * fx);
            scaled.y = (int)((float)rect->y * fy);
            scaled.w = (int)((float)rect->w * fx + 0.5f);
            scaled.h = (int)((float)rect->h * fy + 0.5f);
            if (scaled.w < 1) scaled.w = 1;
            if (scaled.h < 1) scaled.h = 1;
            use = &scaled;
        }
    }
    return SDL_SetTextInputArea(window, use, cursor);
}

// ---- SDL symbol table -------------------------------------------------------

#define SFN(ext, impl) { ext, (void *)(impl), 0 }
#define SREAL(fn) { #fn, (void *)(fn), 0 }
#define SCOMPAT(ext, impl) { ext, (void *)(impl), 0 }

typedef struct { const char *name; void *ptr; int is_weak; } sdl_sym;

static const sdl_sym g_sdl_syms[] = {
    SREAL(SDL_AddEventWatch),
    SREAL(SDL_CaptureMouse),
    SREAL(SDL_CloseGamepad),
    SREAL(SDL_CloseHaptic),
    SREAL(SDL_CloseIO),
    SREAL(SDL_CreateColorCursor),
    SREAL(SDL_CreateProperties),
    SREAL(SDL_CreateSurfaceFrom),
    SREAL(SDL_CreateSystemCursor),
    SFN("SDL_CreateWindow", sombie_SDL_CreateWindow),
    SREAL(SDL_Delay),
    SREAL(SDL_DelayNS),
    SREAL(SDL_DelayPrecise),
    SREAL(SDL_DestroyCursor),
    SREAL(SDL_DestroyProperties),
    SREAL(SDL_DestroySurface),
    SREAL(SDL_DestroyWindow),
    SCOMPAT("SDL_GetAndroidActivity", sombie_compat_SDL_GetAndroidActivity),
    SCOMPAT("SDL_GetAndroidInternalStoragePath", sombie_compat_SDL_GetAndroidInternalStoragePath),
    SCOMPAT("SDL_GetAndroidJNIEnv", sombie_compat_SDL_GetAndroidJNIEnv),
    SCOMPAT("SDL_GetAndroidSDKVersion", sombie_compat_SDL_GetAndroidSDKVersion),
    SREAL(SDL_GetClipboardText),
    SFN("SDL_GetCurrentDisplayMode", sombie_SDL_GetCurrentDisplayMode),
    SREAL(SDL_GetCurrentVideoDriver),
    SREAL(SDL_GetDefaultCursor),
    SREAL(SDL_GetDisplayForWindow),
    SREAL(SDL_GetError),
    SREAL(SDL_GetGamepadAxis),
    SREAL(SDL_GetGamepadButton),
    SREAL(SDL_GetGamepadButtonLabel),
    SREAL(SDL_GetGamepadID),
    SREAL(SDL_GetGamepadName),
    SREAL(SDL_GetGamepadStringForButton),
    SREAL(SDL_GetGamepadType),
    SREAL(SDL_GetGamepads),
    SFN("SDL_GetGlobalMouseState", sombie_SDL_GetGlobalMouseState),
    SREAL(SDL_GetHaptics),
    SREAL(SDL_GetIOSize),
    SREAL(SDL_GetKeyFromScancode),
    SREAL(SDL_GetKeyboardFocus),
    SREAL(SDL_GetKeyboardState),
    SREAL(SDL_GetMouseFocus),
    SFN("SDL_GetMouseState", sombie_SDL_GetMouseState),
    SREAL(SDL_GetPerformanceCounter),
    SREAL(SDL_GetPerformanceFrequency),
    SFN("SDL_GetPointerProperty", sombie_SDL_GetPointerProperty),
    SREAL(SDL_GetPrimaryDisplay),
    SFN("SDL_GetRelativeMouseState", sombie_SDL_GetRelativeMouseState),
    SREAL(SDL_GetScancodeFromName),
    SREAL(SDL_GetScancodeName),
    SREAL(SDL_GetTicks),
    SREAL(SDL_GetTicksNS),
    SREAL(SDL_GetUserFolder),
    SREAL(SDL_GetVersion),
    SFN("SDL_GetWindowDisplayScale", sombie_SDL_GetWindowDisplayScale),
    SREAL(SDL_GetWindowFlags),
    SREAL(SDL_GetWindowID),
    SFN("SDL_GetWindowPosition", sombie_SDL_GetWindowPosition),
    SREAL(SDL_GetWindowProperties),
    SREAL(SDL_GetWindowRelativeMouseMode),
    SFN("SDL_GetWindowSafeArea", sombie_SDL_GetWindowSafeArea),
    SFN("SDL_GetWindowSize", sombie_SDL_GetWindowSize),
    SFN("SDL_GetWindowSizeInPixels", sombie_SDL_GetWindowSizeInPixels),
    SREAL(SDL_GetWindows),
    SREAL(SDL_HasClipboardText),
    SREAL(SDL_HasKeyboard),
    SREAL(SDL_HideCursor),
    SFN("SDL_IOFromFile", sombie_SDL_IOFromFile),
    SFN("SDL_Init", sombie_SDL_Init),
    SREAL(SDL_InitHapticRumble),
    SREAL(SDL_InitSubSystem),
    SREAL(SDL_LockProperties),
#if defined(__APPLE__) && defined(__aarch64__)
    SFN("SDL_Log", sombie_va_SDL_Log),
#else
    SREAL(SDL_Log),
#endif
    SREAL(SDL_OpenGamepad),
    SREAL(SDL_OpenHaptic),
    SREAL(SDL_OpenURL),
    SREAL(SDL_PeepEvents),
    SREAL(SDL_PlayHapticRumble),
    SFN("SDL_PollEvent", sombie_SDL_PollEvent),
    SREAL(SDL_PumpEvents),
    SREAL(SDL_PushEvent),
    SREAL(SDL_Quit),
    SREAL(SDL_ReadIO),
    SCOMPAT("SDL_RequestAndroidPermission", sombie_compat_SDL_RequestAndroidPermission),
    SREAL(SDL_RumbleGamepad),
    SREAL(SDL_ScreenKeyboardShown),
    SREAL(SDL_SetBooleanProperty),
    SREAL(SDL_SetClipboardText),
    SREAL(SDL_SetCursor),
    SREAL(SDL_SetHint),
    SREAL(SDL_SetNumberProperty),
    SFN("SDL_SetTextInputArea", sombie_SDL_SetTextInputArea),
    SREAL(SDL_SetWindowFullscreen),
    SREAL(SDL_SetWindowRelativeMouseMode),
    SREAL(SDL_SetWindowSize),
    SREAL(SDL_ShowCursor),
    SFN("SDL_StartTextInput", sombie_SDL_StartTextInput),
    SFN("SDL_StartTextInputWithProperties", sombie_SDL_StartTextInputWithProperties),
    SFN("SDL_StopTextInput", sombie_SDL_StopTextInput),
    SREAL(SDL_TextInputActive),
    SREAL(SDL_UnlockProperties),
    SFN("SDL_WarpMouseInWindow", sombie_SDL_WarpMouseInWindow),
    SREAL(SDL_atan2f),
    SREAL(SDL_free),
    SREAL(SDL_getenv),
    SREAL(SDL_lroundf),
    SREAL(SDL_powf),
};

static Uint32 sombie_sdl_input_window_id(void) {
    SDL_Window *win = SDL_GetKeyboardFocus();
    if (!win) win = (SDL_Window *)g_sdl_window;
    if (!win) {
        int count = 0;
        SDL_Window **wins = SDL_GetWindows(&count);
        if (wins) {
            if (count > 0) win = wins[0];
            SDL_free(wins);
        }
    }
    return win ? SDL_GetWindowID(win) : 0;
}

void sombie_sdl_input_text(const char *utf8) {
    if (!utf8 || !*utf8) return;
    sombie_log("[kbd] text \"%s\"", utf8);
    SDL_Event ev;
    SDL_zero(ev);
    ev.type = SDL_EVENT_TEXT_INPUT;
    ev.text.windowID = sombie_sdl_input_window_id();
    ev.text.text = SDL_CreateTemporaryString(utf8);
    if (ev.text.text) SDL_PushEvent(&ev);
}

static void sombie_sdl_push_key(SDL_Scancode sc, SDL_Keycode key, bool down) {
    SDL_Event ev;
    SDL_zero(ev);
    ev.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    ev.key.windowID = sombie_sdl_input_window_id();
    ev.key.which = 0;
    ev.key.scancode = sc;
    ev.key.key = key;
    ev.key.mod = SDL_KMOD_NONE;
    ev.key.down = down;
    ev.key.repeat = false;
    SDL_PushEvent(&ev);
}

void sombie_sdl_input_backspace(void) {
    sombie_log("[kbd] backspace");
    sombie_sdl_push_key(SDL_SCANCODE_BACKSPACE, SDLK_BACKSPACE, true);
    sombie_sdl_push_key(SDL_SCANCODE_BACKSPACE, SDLK_BACKSPACE, false);
}

void sombie_sdl_input_return(void) {
    sombie_log("[kbd] return");
    sombie_sdl_push_key(SDL_SCANCODE_RETURN, SDLK_RETURN, true);
    sombie_sdl_push_key(SDL_SCANCODE_RETURN, SDLK_RETURN, false);
}

void sombie_sdl_prepare(void) {
    sombie_log("[sdl] %zu SDL symbols in table", SOMBIE_ARRAY_LEN(g_sdl_syms));
}

void *sombie_sdl_lookup(const char *name, int *is_weak) {
    if (is_weak) *is_weak = 0;
    if (!name) return NULL;
    for (size_t i = 0; i < SOMBIE_ARRAY_LEN(g_sdl_syms); i++) {
        if (strcmp(g_sdl_syms[i].name, name) == 0) return g_sdl_syms[i].ptr;
    }
    return NULL;
}
