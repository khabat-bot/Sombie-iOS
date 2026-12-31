#ifndef SOMBIE_H
#define SOMBIE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Progress callback for XAPK import. stage is a short English status line.
typedef void (*sombie_progress_cb)(void *ctx, const char *stage, double fraction);

// Imports the user's XAPK into root_dir/game (assets, extracted from the base APK's
// assets/ folder) and root_dir/lib (the four arm64 .so files). Writes
// root_dir/import.json. Returns 0 on success, -1 on failure (err filled).
int sombie_import_xapk(const char *xapk_path, const char *root_dir,
                       sombie_progress_cb cb, void *ctx,
                       char *err, size_t errlen);

// Returns 1 if root_dir has a complete import, 0 otherwise. Fills version_out
// with the imported version name if available.
int sombie_game_imported(const char *root_dir, char *version_out, size_t version_len);

// Sets the loader log file (also used for crash notes).
void sombie_set_log_path(const char *path);
void sombie_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void sombie_log_flush(void);

// Checks whether the process can execute code from anonymous memory (StikDebug
// or simulator). Returns 1 if yes, 0 if no; msg gets a short explanation.
int sombie_exec_probe(char *msg, size_t msglen);

// Loads root_dir/lib, starts the game and does not return (runs SDL_main on the
// calling thread). storage_dir is the directory handed to the game as its
// Android internal storage path (assets + saves live there). Returns -1 on a
// startup error before SDL_main.
int sombie_run_game(const char *root_dir, const char *storage_dir,
                    const char *log_path, char *err, size_t errlen);

// JNI fake environment access for the shim (non-Swift use).
void *sombie_jni_env(void);
void *sombie_jni_activity(void);

// Native callbacks exported by libmain.so (resolved by the ELF loader).
typedef void (*sombie_native_void_fn)(void);

// Platform helpers (sombie_ios.m on Apple platforms).
void *sombie_ios_make_metal_layer(void *uiwindow_handle);
void sombie_ios_set_layer_size(void *layer_handle, int width, int height);
void sombie_ios_open_url(const char *url);
void sombie_ios_os_log(const char *message);
int sombie_ios_is_device(void);
const char *sombie_ios_app_version(void);
void sombie_ios_audio_session_activate(void);
void sombie_set_render_scale(float scale);
// Reports this refresh rate to the game's SDL display query so its own
// frame cap and dynamic resolution follow it. 0 reports the real display.
void sombie_set_monitor_hz(int hz);

#ifdef __cplusplus
}
#endif

#endif
