#ifndef SOMBIE_INTERNAL_H
#define SOMBIE_INTERNAL_H

#include "sombie.h"
#include <limits.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

#define SOMBIE_ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))

// Logging
void sombie_log_raw(const char *text, size_t len);

// Filesystem helpers
int sombie_mkdir_p(const char *path);
char *sombie_read_file(const char *path, size_t *out_len);
int sombie_write_file(const char *path, const void *data, size_t len);
int sombie_file_exists(const char *path);
int sombie_copy_file(const char *src, const char *dst);
int sombie_ends_with_ci(const char *s, const char *suffix);
int sombie_starts_with(const char *s, const char *prefix);
const char *sombie_basename(const char *path);
void sombie_join_path(char *out, size_t out_len, const char *a, const char *b);

// Zip
struct sombie_zip;
typedef struct sombie_zip sombie_zip;
sombie_zip *sombie_zip_open(const char *path, char *err, size_t errlen);
void sombie_zip_close(sombie_zip *z);
int sombie_zip_count(const sombie_zip *z);
const char *sombie_zip_name(const sombie_zip *z, int index);
uint64_t sombie_zip_usize(const sombie_zip *z, int index);
int sombie_zip_is_dir(const sombie_zip *z, int index);
int sombie_zip_read_entry(const sombie_zip *z, int index, uint8_t **out, size_t *out_len, char *err, size_t errlen);
int sombie_zip_extract_entry(const sombie_zip *z, int index, const char *dest_path, char *err, size_t errlen);

// ELF loader
struct sombie_elf;
typedef struct sombie_elf sombie_elf;
int sombie_elf_init_resolver(void);
typedef void *(*sombie_sym_fn)(void *ctx, const char *name, int *is_weak);
sombie_elf *sombie_elf_load(const char *path, const char *name, char *err, size_t errlen);
int sombie_elf_relocate(sombie_elf *e, char *err, size_t errlen);
int sombie_elf_run_init(sombie_elf *e, char *err, size_t errlen);
void *sombie_elf_lookup(sombie_elf *e, const char *name);
void *sombie_elf_base(const sombie_elf *e);
const char *sombie_elf_path(const sombie_elf *e);
void sombie_elf_free(sombie_elf *e);
void sombie_elf_register_global(sombie_elf *e);
void *sombie_resolve_symbol(const char *name, int *out_weak);

// iOS 26 TXM JIT script protocol
int sombie_jit26_txm_present(void);
int sombie_jit26_begin(void);
void *sombie_jit26_prepare(void *addr, size_t len);
void *sombie_jit26_alloc_dual(size_t len, void **out_rw);
void sombie_jit26_free_dual(void *rx, void *rw, size_t len);
int sombie_jit26_is_active(void);
void sombie_jit26_detach(void);

// Bionic shim
void sombie_bionic_init(const char *game_dir, const char *storage_dir);
void sombie_bionic_set_resolver(sombie_sym_fn fn, void *ctx);
void sombie_bionic_android_main_ready(void);
void *sombie_shim_lookup(const char *name, int *is_data_ptr, int *is_weak);
void sombie_android_native_window_set_layer(void *layer_handle, int width, int height);
int sombie_android_native_window_width(void);
int sombie_android_native_window_height(void);
const char *sombie_bionic_game_dir(void);
const char *sombie_remap_game_path(const char *path, char *buf, size_t buflen);
void sombie_bionic_set_data_dir(const char *dir);

// SDL compat + table
void sombie_sdl_prepare(void);
void *sombie_sdl_lookup(const char *name, int *is_weak);
void sombie_sdl_on_window_created(void *sdl_window_ptr);

// wgpu table + interposers
void *sombie_wgpu_lookup(const char *name, int *is_weak);

// JNI
void sombie_jni_init(sombie_sym_fn fn, void *ctx);
void *sombie_jni_lookup(const char *name, int *is_weak);
void sombie_jni_prepare_start(void);

// Audio
void *sombie_audio_lookup(const char *name);
typedef void *(*sombie_dlsym_fn)(void *handle, const char *name);
void *sombie_bionic_dlopen(const char *name, int flags);
void *sombie_bionic_dlsym(void *handle, const char *name);

#endif
