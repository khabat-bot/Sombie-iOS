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
    SDL_GetWindowSizeInPixels(win, &pw, &ph);
    sombie_log("[sdl] window created: uiwindow=%p size=%dx%d", uiwindow, pw, ph);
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

static bool sombie_SDL_GetWindowSizeInPixels(SDL_Window *window, int *w, int *h) {
    bool ok = SDL_GetWindowSizeInPixels(window, w, h);
    if (ok) {
        // The game renders at 0.8x the window size. Round the pixel size down to
        // a multiple of 5 so 0.8x stays an integer and ImGui's draw data matches
        // the render target instead of being 1 px too wide.
        if (w) *w = (*w / 5) * 5;
        if (h) *h = (*h / 5) * 5;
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
    return SDL_SetTextInputArea(window, rect, cursor);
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
    SREAL(SDL_GetCurrentDisplayMode),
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
    SREAL(SDL_GetGlobalMouseState),
    SREAL(SDL_GetHaptics),
    SREAL(SDL_GetIOSize),
    SREAL(SDL_GetKeyFromScancode),
    SREAL(SDL_GetKeyboardFocus),
    SREAL(SDL_GetKeyboardState),
    SREAL(SDL_GetMouseFocus),
    SREAL(SDL_GetMouseState),
    SREAL(SDL_GetPerformanceCounter),
    SREAL(SDL_GetPerformanceFrequency),
    SFN("SDL_GetPointerProperty", sombie_SDL_GetPointerProperty),
    SREAL(SDL_GetPrimaryDisplay),
    SREAL(SDL_GetRelativeMouseState),
    SREAL(SDL_GetScancodeFromName),
    SREAL(SDL_GetScancodeName),
    SREAL(SDL_GetTicks),
    SREAL(SDL_GetTicksNS),
    SREAL(SDL_GetUserFolder),
    SREAL(SDL_GetVersion),
    SREAL(SDL_GetWindowDisplayScale),
    SREAL(SDL_GetWindowFlags),
    SREAL(SDL_GetWindowID),
    SREAL(SDL_GetWindowPosition),
    SREAL(SDL_GetWindowProperties),
    SREAL(SDL_GetWindowRelativeMouseMode),
    SREAL(SDL_GetWindowSafeArea),
    SREAL(SDL_GetWindowSize),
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
    SREAL(SDL_PollEvent),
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
    SREAL(SDL_WarpMouseInWindow),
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
