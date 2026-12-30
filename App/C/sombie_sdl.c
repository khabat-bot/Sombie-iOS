#define _GNU_SOURCE
#include "sombie_internal.h"
#include <SDL3/SDL.h>
#include <unistd.h>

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
    SREAL(SDL_GetWindowSizeInPixels),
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
    SREAL(SDL_SetTextInputArea),
    SREAL(SDL_SetWindowFullscreen),
    SREAL(SDL_SetWindowRelativeMouseMode),
    SREAL(SDL_SetWindowSize),
    SREAL(SDL_ShowCursor),
    SREAL(SDL_StartTextInput),
    SREAL(SDL_StartTextInputWithProperties),
    SREAL(SDL_StopTextInput),
    SREAL(SDL_TextInputActive),
    SREAL(SDL_UnlockProperties),
    SREAL(SDL_WarpMouseInWindow),
    SREAL(SDL_atan2f),
    SREAL(SDL_free),
    SREAL(SDL_getenv),
    SREAL(SDL_lroundf),
    SREAL(SDL_powf),
};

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
