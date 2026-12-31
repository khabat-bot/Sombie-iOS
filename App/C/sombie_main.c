#define _GNU_SOURCE
#include "sombie_internal.h"
#include <errno.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#define SDL_MAIN_HANDLED
#include <SDL3/SDL_main.h>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

static void set_err(char *err, size_t errlen, const char *fmt, ...) {
    if (!err || !errlen) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, errlen, fmt, ap);
    va_end(ap);
}

static void *resolve_adapter(void *ctx, const char *name, int *weak) {
    (void)ctx;
    return sombie_resolve_symbol(name, weak);
}

int sombie_exec_probe(char *msg, size_t msglen) {
    if (msg && msglen) msg[0] = 0;
    long ps = sysconf(_SC_PAGESIZE);
    if (ps <= 0) ps = 16384;
    void *p = mmap(NULL, (size_t)ps, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) {
        if (msg) snprintf(msg, msglen, "mmap failed: %s", strerror(errno));
        return 0;
    }
    // Write an arm64 'ret' (0xD65F03C0) so the page has something valid in it.
#if defined(__aarch64__)
    uint32_t ret_insn = 0xD65F03C0u;
    memcpy(p, &ret_insn, sizeof(ret_insn));
#endif
    int rc = mprotect(p, (size_t)ps, PROT_READ | PROT_EXEC);
    int saved_errno = errno;
    if (rc != 0) {
        if (msg) snprintf(msg, msglen, "mprotect(PROT_EXEC) failed: %s (errno %d)", strerror(saved_errno), saved_errno);
        munmap(p, (size_t)ps);
        return 0;
    }
    int txm = sombie_jit26_txm_present();
    if (txm) {
        if (!sombie_jit26_begin()) {
            if (msg) snprintf(msg, msglen, "TXM device: StikDebug with the universal.js JIT script is not attached");
            munmap(p, (size_t)ps);
            return 0;
        }
        void *rw = NULL;
        void *rx = sombie_jit26_alloc_dual((size_t)ps, &rw);
        if (!rx || !rw) {
            if (msg) snprintf(msg, msglen, "TXM JIT: debugger allocation failed");
            munmap(p, (size_t)ps);
            return 0;
        }
        sombie_jit26_free_dual(rx, rw, (size_t)ps);
    }
#if defined(__APPLE__) && TARGET_OS_SIMULATOR
    // Safe to execute on the simulator; on device we avoid executing the probe
    // page so the app gets a chance to show an alert when JIT is not enabled.
    ((void (*)(void))p)();
#endif
    munmap(p, (size_t)ps);
    if (msg) {
        if (txm) snprintf(msg, msglen, "anonymous executable memory OK (page %ld, simulator=%d, TXM JIT ready)",
                          ps, sombie_ios_is_device() ? 0 : 1);
        else snprintf(msg, msglen, "anonymous executable memory OK (page %ld, simulator=%d)",
                      ps, sombie_ios_is_device() ? 0 : 1);
    }
    return 1;
}

int sombie_run_game(const char *root_dir, const char *storage_dir,
                    const char *log_path, char *err, size_t errlen) {
    if (err && errlen) err[0] = 0;
    if (!root_dir) { set_err(err, errlen, "missing root dir"); return -1; }
    if (log_path && *log_path) sombie_set_log_path(log_path);
    sombie_log("[main] ==== Sombie iOS loader %s ====", sombie_ios_app_version());
    sombie_log("[main] root=%s device=%d", root_dir, sombie_ios_is_device());

    if (!sombie_jit26_begin()) {
        set_err(err, errlen, "iOS 26 TXM JIT is not attached. In LiveContainer select universal.js as the JIT launch Script and launch with JIT.");
        return -1;
    }

    char game_dir[PATH_MAX], lib_dir[PATH_MAX];
    sombie_join_path(game_dir, sizeof(game_dir), root_dir, "game");
    sombie_join_path(lib_dir, sizeof(lib_dir), root_dir, "lib");
    const char *storage = (storage_dir && *storage_dir) ? storage_dir : game_dir;
    char storage_buf[PATH_MAX];
    snprintf(storage_buf, sizeof(storage_buf), "%s", storage);
    sombie_mkdir_p(storage_buf);

    char path[PATH_MAX];
    sombie_join_path(path, sizeof(path), game_dir, "manifest.txt");
    if (!sombie_file_exists(path)) {
        set_err(err, errlen, "game files are not imported (missing %s)", path);
        return -1;
    }

    char probe_msg[256];
    int probe = sombie_exec_probe(probe_msg, sizeof(probe_msg));
    sombie_log("[main] exec probe: %s -> %s", probe ? "OK" : "FAILED", probe_msg);

    sombie_bionic_init(game_dir, storage_buf);
    sombie_jni_init(resolve_adapter, NULL);
    sombie_sdl_prepare();

    // The demo is enough: tell the game not to show the Google sign-in gate.
    setenv("SOMBIE_SIGNIN_GATE", "0", 1);

    sombie_elf_init_resolver();

    sombie_join_path(path, sizeof(path), lib_dir, "libc++_shared.so");
    sombie_log("[main] loading %s", path);
    sombie_elf *cxx = sombie_elf_load(path, "libc++_shared.so", err, errlen);
    if (!cxx) { sombie_jit26_detach(); return -1; }
    sombie_elf_register_global(cxx);
    if (sombie_elf_relocate(cxx, err, errlen) != 0) { sombie_log("[main] %s", err && *err ? err : "libc++_shared relocation failed"); sombie_jit26_detach(); return -1; }
    if (sombie_elf_run_init(cxx, err, errlen) != 0) { sombie_log("[main] %s", err && *err ? err : "libc++_shared init failed"); sombie_jit26_detach(); return -1; }

    sombie_join_path(path, sizeof(path), lib_dir, "libmain.so");
    sombie_log("[main] loading %s", path);
    sombie_elf *mainlib = sombie_elf_load(path, "libmain.so", err, errlen);
    if (!mainlib) { sombie_jit26_detach(); return -1; }
    sombie_elf_register_global(mainlib);
    if (sombie_elf_relocate(mainlib, err, errlen) != 0) { sombie_log("[main] %s", err && *err ? err : "libmain relocation failed"); sombie_jit26_detach(); return -1; }
    sombie_jit26_detach();
    if (sombie_elf_run_init(mainlib, err, errlen) != 0) { sombie_log("[main] %s", err && *err ? err : "libmain init failed"); return -1; }

    sombie_jni_prepare_start();

    void *sdl_main_sym = sombie_elf_lookup(mainlib, "SDL_main");
    if (!sdl_main_sym) { set_err(err, errlen, "SDL_main not found in libmain.so"); return -1; }

    if (chdir(game_dir) != 0) {
        sombie_log("[main] chdir(%s) failed: %s", game_dir, strerror(errno));
    } else {
        sombie_log("[main] cwd set to %s", game_dir);
    }

    sombie_log("[main] calling SDL_main");
    sombie_log_flush();
    SDL_SetMainReady();
    int (*sdl_main)(int, char **) = (int (*)(int, char **))sdl_main_sym;
    char arg0[] = "sombie";
    char *argv[] = { arg0, NULL };
    int rc = sdl_main(1, argv);
    sombie_log("[main] SDL_main returned %d", rc);
    sombie_log_flush();
    return rc;
}
