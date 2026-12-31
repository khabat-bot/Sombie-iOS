#define _GNU_SOURCE
#include "sombie_internal.h"
#include "sombie_elf_defs.h"
#include <errno.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#if defined(__APPLE__)
#include <dlfcn.h>
#include <libkern/OSCacheControl.h>
#else
#include <dlfcn.h>
#endif

static void sombie_flush_icache(void *start, size_t len) {
#if defined(__APPLE__)
    sys_icache_invalidate(start, len);
#else
    __builtin___clear_cache((char *)start, (char *)start + len);
#endif
}

#ifndef R_AARCH64_ABS64
#define R_AARCH64_ABS64 257
#endif
#ifndef R_AARCH64_COPY
#define R_AARCH64_COPY 1024
#endif
#ifndef R_AARCH64_GLOB_DAT
#define R_AARCH64_GLOB_DAT 1025
#endif
#ifndef R_AARCH64_JUMP_SLOT
#define R_AARCH64_JUMP_SLOT 1026
#endif
#ifndef R_AARCH64_RELATIVE
#define R_AARCH64_RELATIVE 1027
#endif
#ifndef R_AARCH64_TLS_TPREL64
#define R_AARCH64_TLS_TPREL64 1030
#endif
#ifndef R_AARCH64_TLSDESC
#define R_AARCH64_TLSDESC 1031
#endif
#ifndef R_AARCH64_IRELATIVE
#define R_AARCH64_IRELATIVE 1032
#endif

typedef struct {
    const char *name;
    uintptr_t addr;
    unsigned char bind;
    unsigned char type;
    uint64_t size;
} elf_export;

struct sombie_elf {
    char name[128];
    char path[PATH_MAX];
    uint8_t *file;
    size_t file_size;
    uint8_t *map;
    uint8_t *exec_map;
    size_t map_size;
    int dual_mapped;
    uintptr_t load_bias;
    uintptr_t min_vaddr;
    uintptr_t max_vaddr;
    size_t page_size;
    Elf64_Ehdr eh;
    Elf64_Phdr *phdrs;
    int phnum;
    Elf64_Phdr *phdrs_copy;

    const Elf64_Sym *symtab;
    size_t symcount;
    const char *strtab;
    size_t strsz;
    const Elf64_Dyn *dynamic;

    const Elf64_Rela *rela;
    size_t relasz;
    const Elf64_Rela *jmprel;
    size_t pltrelsz;
    int pltrel_type;
    const Elf64_Rela *relr;
    uint64_t init_addr;
    const uintptr_t *init_array;
    size_t init_arraysz;

    elf_export *exports;
    size_t export_count;
    int registered;
    int relocated;
};

static uint8_t *elf_write_ptr(sombie_elf *e, uint64_t vaddr) {
    return e->map + (uintptr_t)(vaddr - e->min_vaddr);
}

#define MAX_OBJECTS 8
static sombie_elf *g_objects[MAX_OBJECTS];
static int g_object_count;
static sombie_sym_fn g_extra_resolver;
static void *g_extra_ctx;
static int g_logged_unresolved;
static int g_unresolved_count;

// Unresolved symbol stubs: a small page with 24-byte stubs.
static uint8_t *g_stub_rw;
static uint8_t *g_stub_rx;
static size_t g_stub_used;
static const char *g_stub_names[256];
static int g_stub_count;

static void write_log_stub_page(void) {
    if (g_stub_rx) return;
    long ps = sysconf(_SC_PAGESIZE);
    if (ps <= 0) ps = 16384;
    if (sombie_jit26_is_active()) {
        void *rw = NULL;
        void *rx = sombie_jit26_alloc_dual((size_t)ps, &rw);
        if (!rx || !rw) {
            sombie_log("[elf] unresolved-symbol stub page allocation failed");
            return;
        }
        g_stub_rw = (uint8_t *)rw;
        g_stub_rx = (uint8_t *)rx;
        return;
    }
    uint8_t *page = (uint8_t *)mmap(NULL, (size_t)ps, PROT_READ | PROT_WRITE | PROT_EXEC,
                                    MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (page == MAP_FAILED) {
        sombie_log("[elf] unresolved-symbol stub page mmap failed: %s", strerror(errno));
        return;
    }
    g_stub_rw = page;
    g_stub_rx = page;
}

static void unresolved_called(uint32_t idx) {
    const char *name = idx < (uint32_t)g_stub_count ? g_stub_names[idx] : "(unknown)";
    sombie_log("[elf] FATAL: called unresolved symbol: %s", name);
    sombie_log_flush();
    abort();
}

static uintptr_t make_unresolved_stub(const char *name) {
    if (!g_stub_rx) write_log_stub_page();
    if (!g_stub_rx || g_stub_count >= (int)SOMBIE_ARRAY_LEN(g_stub_names)) return 0;
    size_t idx = (size_t)g_stub_count;
    if (g_stub_used + 24 > 16384) return 0;
    uint8_t *p = g_stub_rw + g_stub_used;
    uint8_t *xp = g_stub_rx + g_stub_used;
    uint32_t lo = (uint32_t)(idx & 0xffff);
    uint32_t hi = (uint32_t)((idx >> 16) & 0xffff);
    uint32_t ins0 = 0xD2800000u | (lo << 5);            // movz x0, #lo
    uint32_t ins1 = 0xF2A00000u | (hi << 5);            // movk x0, #hi, lsl #16
    uint32_t ins2 = 0x58000041u;                         // ldr x1, [pc, #8]
    uint32_t ins3 = 0xD61F0020u;                         // br x1
    uintptr_t handler = (uintptr_t)&unresolved_called;
    memcpy(p + 0, &ins0, 4);
    memcpy(p + 4, &ins1, 4);
    memcpy(p + 8, &ins2, 4);
    memcpy(p + 12, &ins3, 4);
    memcpy(p + 16, &handler, sizeof(handler));
    g_stub_names[g_stub_count++] = name; // name belongs to a loaded strtab; kept alive
    g_stub_used += 24;
    sombie_flush_icache(xp, 24);
    return (uintptr_t)xp;
}

void sombie_bionic_set_resolver(sombie_sym_fn fn, void *ctx) {
    g_extra_resolver = fn;
    g_extra_ctx = ctx;
}

int sombie_elf_init_resolver(void) {
    if (g_stub_rx) return 0;
    write_log_stub_page();
    return 0;
}

static void set_err(char *err, size_t errlen, const char *fmt, ...) {
    if (!err || !errlen) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, errlen, fmt, ap);
    va_end(ap);
}

static uint64_t page_align_down(uint64_t v, size_t ps) { return v & ~(uint64_t)(ps - 1); }
static uint64_t page_align_up(uint64_t v, size_t ps) { return (v + ps - 1) & ~(uint64_t)(ps - 1); }

static int read_whole_file(const char *path, uint8_t **out, size_t *out_len, char *err, size_t errlen) {
    FILE *f = fopen(path, "rb");
    if (!f) { set_err(err, errlen, "cannot open %s: %s", path, strerror(errno)); return -1; }
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return -1; }
    long sz = ftell(f);
    if (sz <= 0) { fclose(f); set_err(err, errlen, "empty file %s", path); return -1; }
    if (fseek(f, 0, SEEK_SET) != 0) { fclose(f); return -1; }
    uint8_t *buf = (uint8_t *)malloc((size_t)sz);
    if (!buf) { fclose(f); set_err(err, errlen, "out of memory reading %s", path); return -1; }
    if (fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
        free(buf); fclose(f); set_err(err, errlen, "short read: %s", path); return -1;
    }
    fclose(f);
    *out = buf;
    *out_len = (size_t)sz;
    return 0;
}

static int cmp_export(const void *a, const void *b) {
    const elf_export *ea = (const elf_export *)a;
    const elf_export *eb = (const elf_export *)b;
    return strcmp(ea->name, eb->name);
}

static void build_export_table(sombie_elf *e) {
    if (!e->symtab || !e->strtab || !e->symcount) return;
    size_t cap = 0;
    for (size_t i = 1; i < e->symcount; i++) {
        const Elf64_Sym *s = &e->symtab[i];
        if (s->st_shndx == SHN_UNDEF || s->st_value == 0) continue;
        unsigned bind = ELF64_ST_BIND(s->st_info);
        if (bind != STB_GLOBAL && bind != STB_WEAK) continue;
        const char *nm = e->strtab + s->st_name;
        if (!nm || !*nm) continue;
        cap++;
    }
    if (!cap) return;
    e->exports = (elf_export *)calloc(cap, sizeof(elf_export));
    if (!e->exports) return;
    size_t n = 0;
    for (size_t i = 1; i < e->symcount && n < cap; i++) {
        const Elf64_Sym *s = &e->symtab[i];
        if (s->st_shndx == SHN_UNDEF || s->st_value == 0) continue;
        unsigned bind = ELF64_ST_BIND(s->st_info);
        if (bind != STB_GLOBAL && bind != STB_WEAK) continue;
        const char *nm = e->strtab + s->st_name;
        if (!nm || !*nm) continue;
        e->exports[n].name = nm;
        e->exports[n].addr = e->load_bias + s->st_value;
        e->exports[n].bind = (unsigned char)bind;
        e->exports[n].type = (unsigned char)ELF64_ST_TYPE(s->st_info);
        e->exports[n].size = s->st_size;
        n++;
    }
    e->export_count = n;
    qsort(e->exports, n, sizeof(elf_export), cmp_export);
}

void *sombie_elf_lookup(sombie_elf *e, const char *name) {
    if (!e || !name) return NULL;
    if (e->exports && e->export_count) {
        size_t lo = 0, hi = e->export_count;
        while (lo < hi) {
            size_t mid = (lo + hi) / 2;
            int c = strcmp(e->exports[mid].name, name);
            if (c == 0) return (void *)e->exports[mid].addr;
            if (c < 0) lo = mid + 1; else hi = mid;
        }
    }
    return NULL;
}

static void *lookup_global_exports(const char *name, int *out_weak) {
    for (int i = g_object_count - 1; i >= 0; i--) {
        sombie_elf *e = g_objects[i];
        if (!e || !e->exports) continue;
        size_t lo = 0, hi = e->export_count;
        while (lo < hi) {
            size_t mid = (lo + hi) / 2;
            int c = strcmp(e->exports[mid].name, name);
            if (c == 0) {
                if (out_weak) *out_weak = (e->exports[mid].bind == STB_WEAK);
                return (void *)e->exports[mid].addr;
            }
            if (c < 0) lo = mid + 1; else hi = mid;
        }
    }
    return NULL;
}

void *sombie_resolve_symbol(const char *name, int *out_weak) {
    if (out_weak) *out_weak = 0;
    if (!name || !*name) return NULL;

    // 1. Android/bionic shim table first (libc, libdl, libandroid, liblog, AAudio...).
    int is_data = 0;
    int shim_weak = 0;
    void *p = sombie_shim_lookup(name, &is_data, &shim_weak);
    if (p) { if (out_weak) *out_weak = shim_weak; return p; }

    // 2. Exports of loaded ELF objects (libc++_shared.so, libmain.so).
    p = lookup_global_exports(name, out_weak);
    if (p) return p;

    // 3. SDL3 (iOS build) + Android-only SDL compat.
    p = sombie_sdl_lookup(name, out_weak);
    if (p) return p;

    // 4. wgpu-native (iOS Metal build) + interposers.
    p = sombie_wgpu_lookup(name, out_weak);
    if (p) return p;

    // 5. Any extra resolver (tests).
    if (g_extra_resolver) {
        int w = 0;
        p = g_extra_resolver(g_extra_ctx, name, &w);
        if (p) { if (out_weak) *out_weak = w; return p; }
    }

    // 6. Darwin/iOS system symbols (libSystem, libz, ...).
    dlerror();
    p = dlsym(RTLD_DEFAULT, name);
    if (p) return p;
    return NULL;
}

static void derive_symcount(sombie_elf *e) {
    // Prefer section headers (.dynsym) when present.
    if (e->eh.e_shoff && e->eh.e_shnum && e->eh.e_shentsize == sizeof(Elf64_Shdr)) {
        if (e->eh.e_shoff + (uint64_t)e->eh.e_shnum * sizeof(Elf64_Shdr) <= e->file_size) {
            const Elf64_Shdr *sh = (const Elf64_Shdr *)(e->file + e->eh.e_shoff);
            for (int i = 0; i < e->eh.e_shnum; i++) {
                if (sh[i].sh_type == SHT_DYNSYM && sh[i].sh_entsize == sizeof(Elf64_Sym) && sh[i].sh_size) {
                    e->symcount = sh[i].sh_size / sizeof(Elf64_Sym);
                    return;
                }
            }
        }
    }
    // Fall back to DT_HASH nchain if present.
    if (e->dynamic) {
        for (const Elf64_Dyn *d = e->dynamic; d->d_tag != DT_NULL; d++) {
            if (d->d_tag == DT_HASH) {
                const uint32_t *h = (const uint32_t *)(e->load_bias + d->d_un.d_ptr);
                e->symcount = h[1];
                return;
            }
        }
    }
}

sombie_elf *sombie_elf_load(const char *path, const char *name, char *err, size_t errlen) {
    sombie_elf *e = (sombie_elf *)calloc(1, sizeof(*e));
    if (!e) { set_err(err, errlen, "out of memory"); return NULL; }
    snprintf(e->name, sizeof(e->name), "%s", name ? name : sombie_basename(path));
    snprintf(e->path, sizeof(e->path), "%s", path);
    long ps = sysconf(_SC_PAGESIZE);
    e->page_size = ps > 0 ? (size_t)ps : 16384;
    if (read_whole_file(path, &e->file, &e->file_size, err, errlen) != 0) goto fail;
    if (e->file_size < sizeof(Elf64_Ehdr)) { set_err(err, errlen, "%s: too small for ELF", path); goto fail; }
    memcpy(&e->eh, e->file, sizeof(e->eh));
    if (memcmp(e->eh.e_ident, ELFMAG, SELFMAG) != 0) { set_err(err, errlen, "%s: not an ELF file", path); goto fail; }
    if (e->eh.e_ident[EI_CLASS] != ELFCLASS64) { set_err(err, errlen, "%s: not 64-bit ELF", path); goto fail; }
    if (e->eh.e_machine != EM_AARCH64) { set_err(err, errlen, "%s: not arm64 ELF (machine=%u)", path, e->eh.e_machine); goto fail; }
    if (e->eh.e_type != ET_DYN) { set_err(err, errlen, "%s: not a shared object (type=%u)", path, e->eh.e_type); goto fail; }
    if (e->eh.e_phnum == 0 || e->eh.e_phentsize != sizeof(Elf64_Phdr)) { set_err(err, errlen, "%s: bad program headers", path); goto fail; }
    if (e->eh.e_phoff + (uint64_t)e->eh.e_phnum * sizeof(Elf64_Phdr) > e->file_size) { set_err(err, errlen, "%s: program headers outside file", path); goto fail; }
    e->phnum = e->eh.e_phnum;
    e->phdrs = (Elf64_Phdr *)calloc((size_t)e->phnum, sizeof(Elf64_Phdr));
    e->phdrs_copy = (Elf64_Phdr *)calloc((size_t)e->phnum, sizeof(Elf64_Phdr));
    if (!e->phdrs || !e->phdrs_copy) { set_err(err, errlen, "out of memory"); goto fail; }
    memcpy(e->phdrs, e->file + e->eh.e_phoff, (size_t)e->phnum * sizeof(Elf64_Phdr));
    memcpy(e->phdrs_copy, e->phdrs, (size_t)e->phnum * sizeof(Elf64_Phdr));

    uint64_t min_v = UINT64_MAX, max_v = 0;
    int load_count = 0;
    const Elf64_Phdr *dyn_phdr = NULL;
    for (int i = 0; i < e->phnum; i++) {
        const Elf64_Phdr *ph = &e->phdrs[i];
        if (ph->p_type == PT_LOAD) {
            if (ph->p_memsz < ph->p_filesz) { set_err(err, errlen, "%s: bad segment sizes", path); goto fail; }
            if (ph->p_offset + ph->p_filesz > e->file_size) { set_err(err, errlen, "%s: segment outside file", path); goto fail; }
            uint64_t lo = page_align_down(ph->p_vaddr, e->page_size);
            uint64_t hi = page_align_up(ph->p_vaddr + ph->p_memsz, e->page_size);
            if (lo < min_v) min_v = lo;
            if (hi > max_v) max_v = hi;
            load_count++;
        } else if (ph->p_type == PT_DYNAMIC) {
            dyn_phdr = ph;
        }
    }
    if (!load_count || max_v <= min_v) { set_err(err, errlen, "%s: no loadable segments", path); goto fail; }
    e->min_vaddr = min_v;
    e->max_vaddr = max_v;
    e->map_size = (size_t)(max_v - min_v);
    if (sombie_jit26_is_active()) {
        void *rw = NULL;
        void *rx = sombie_jit26_alloc_dual(e->map_size, &rw);
        if (!rx || !rw) {
            set_err(err, errlen, "%s: JIT26 allocation of %zu bytes failed", path, e->map_size);
            goto fail;
        }
        e->map = (uint8_t *)rw;
        e->exec_map = (uint8_t *)rx;
        e->dual_mapped = 1;
    } else {
        e->map = (uint8_t *)mmap(NULL, e->map_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (e->map == MAP_FAILED) {
            e->map = NULL;
            set_err(err, errlen, "%s: mmap %zu failed: %s", path, e->map_size, strerror(errno));
            goto fail;
        }
        e->exec_map = e->map;
    }
    e->load_bias = (uintptr_t)e->exec_map - e->min_vaddr;

    for (int i = 0; i < e->phnum; i++) {
        const Elf64_Phdr *ph = &e->phdrs[i];
        if (ph->p_type != PT_LOAD || ph->p_memsz == 0) continue;
        uint8_t *dst = elf_write_ptr(e, ph->p_vaddr);
        if (ph->p_filesz) memcpy(dst, e->file + ph->p_offset, ph->p_filesz);
        if (ph->p_memsz > ph->p_filesz) memset(dst + ph->p_filesz, 0, ph->p_memsz - ph->p_filesz);
    }
#if defined(__APPLE__) && defined(__aarch64__)
    // Darwin keeps CPU info in TPIDR_EL0 and the thread-local block in
    // TPIDRRO_EL0. Android code (libmain) reads its stack guard from
    // [TPIDR_EL0, #40]; point those reads at the Darwin thread-local block.
    size_t patched_tpidr = 0;
    for (int i = 0; i < e->phnum; i++) {
        const Elf64_Phdr *ph = &e->phdrs[i];
        if (ph->p_type != PT_LOAD || !(ph->p_flags & PF_X) || ph->p_filesz < 4) continue;
        uint8_t *seg = elf_write_ptr(e, ph->p_vaddr);
        for (size_t off = 0; off + 4 <= (size_t)ph->p_filesz; off += 4) {
            uint32_t insn;
            memcpy(&insn, seg + off, sizeof(insn));
            if ((insn & 0xFFFFFFE0u) == 0xD53BD040u) {
                insn |= 0x20u; // mrs xN, tpidr_el0 -> mrs xN, tpidrro_el0
                memcpy(seg + off, &insn, sizeof(insn));
                patched_tpidr++;
            }
        }
    }
    if (patched_tpidr) sombie_log("[elf] %s: patched %zu tpidr_el0 reads", e->name, patched_tpidr);
#endif

    if (dyn_phdr) {
        e->dynamic = (const Elf64_Dyn *)(e->load_bias + dyn_phdr->p_vaddr);
        const char *strtab = NULL;
        uintptr_t symtab = 0;
        size_t syment = sizeof(Elf64_Sym);
        for (const Elf64_Dyn *d = e->dynamic; d->d_tag != DT_NULL; d++) {
            switch (d->d_tag) {
                case DT_SYMTAB: symtab = (uintptr_t)(e->load_bias + d->d_un.d_ptr); break;
                case DT_STRTAB: strtab = (const char *)(e->load_bias + d->d_un.d_ptr); break;
                case DT_STRSZ: e->strsz = (size_t)d->d_un.d_val; break;
                case DT_SYMENT: syment = (size_t)d->d_un.d_val; break;
                case DT_RELA: e->rela = (const Elf64_Rela *)(e->load_bias + d->d_un.d_ptr); break;
                case DT_RELASZ: e->relasz = (size_t)d->d_un.d_val; break;
                case DT_JMPREL: e->jmprel = (const Elf64_Rela *)(e->load_bias + d->d_un.d_ptr); break;
                case DT_PLTRELSZ: e->pltrelsz = (size_t)d->d_un.d_val; break;
                case DT_PLTREL: e->pltrel_type = (int)d->d_un.d_val; break;
                case DT_INIT: e->init_addr = (uintptr_t)(e->load_bias + d->d_un.d_ptr); break;
                case DT_INIT_ARRAY: e->init_array = (const uintptr_t *)(e->load_bias + d->d_un.d_ptr); break;
                case DT_INIT_ARRAYSZ: e->init_arraysz = (size_t)d->d_un.d_val; break;
                default: break;
            }
        }
        if (symtab && syment == sizeof(Elf64_Sym)) e->symtab = (const Elf64_Sym *)symtab;
        e->strtab = strtab;
        derive_symcount(e);
        if (e->symtab && !e->symcount) {
            // Last-resort: scan strtab for GNU hash via DT_GNU_HASH.
            for (const Elf64_Dyn *d = e->dynamic; d->d_tag != DT_NULL; d++) {
                if (d->d_tag == DT_GNU_HASH) {
                    const uint32_t *gh = (const uint32_t *)(e->load_bias + d->d_un.d_ptr);
                    uint32_t nbuckets = gh[0], symoffset = gh[1], bloom_size = gh[2];
                    const uint64_t *bloom = (const uint64_t *)(gh + 4);
                    const uint32_t *buckets = (const uint32_t *)(bloom + bloom_size);
                    const uint32_t *chains = buckets + nbuckets;
                    uint32_t maxb = 0;
                    for (uint32_t b = 0; b < nbuckets; b++) if (buckets[b] > maxb) maxb = buckets[b];
                    if (maxb < symoffset) {
                        e->symcount = symoffset;
                    } else {
                        uint32_t idx = maxb;
                        while ((chains[idx - symoffset] & 1u) == 0) idx++;
                        e->symcount = idx + 1;
                    }
                    break;
                }
            }
        }
    }
    build_export_table(e);
    sombie_log("[elf] mapped %s at %p (span %zu, exports %zu, syms %zu)", e->name, (void *)e->load_bias, e->map_size, e->export_count, e->symcount);
    return e;

fail:
    sombie_elf_free(e);
    return NULL;
}

static void apply_rela(sombie_elf *e, const Elf64_Rela *table, size_t bytes, char *err, size_t errlen, int *failed) {
    if (!table || !bytes) return;
    size_t n = bytes / sizeof(Elf64_Rela);
    for (size_t i = 0; i < n; i++) {
        const Elf64_Rela *r = &table[i];
        uint32_t type = (uint32_t)ELF64_R_TYPE(r->r_info);
        uint32_t symidx = (uint32_t)ELF64_R_SYM(r->r_info);
        uint8_t *place = elf_write_ptr(e, r->r_offset);
        if (type == 0) continue;
        uintptr_t value = 0;
        if (type == R_AARCH64_RELATIVE) {
            value = e->load_bias + (uintptr_t)r->r_addend;
            *(uint64_t *)place = value;
            continue;
        }
        uintptr_t symval = 0;
        int is_weak = 0;
        if (symidx != 0 && e->symtab && e->strtab && symidx < e->symcount) {
            const Elf64_Sym *s = &e->symtab[symidx];
            const char *nm = e->strtab + s->st_name;
            if (s->st_shndx != SHN_UNDEF && s->st_value != 0) {
                symval = e->load_bias + s->st_value;
                is_weak = (ELF64_ST_BIND(s->st_info) == STB_WEAK);
            } else {
                is_weak = (ELF64_ST_BIND(s->st_info) == STB_WEAK);
                int res_weak = 0;
                void *p = sombie_resolve_symbol(nm, &res_weak);
                if (p) {
                    symval = (uintptr_t)p;
                    is_weak = res_weak;
                } else if (is_weak) {
                    symval = 0;
                } else {
                    // Log unresolved strong symbols; bind a stub that names the symbol when called.
                    g_unresolved_count++;
                    if (g_logged_unresolved < 120) {
                        sombie_log("[elf] %s: unresolved strong symbol %s", e->name, nm);
                        g_logged_unresolved++;
                    }
                    symval = make_unresolved_stub(nm);
                    if (!symval) symval = 0;
                }
            }
        }
        switch (type) {
            case R_AARCH64_ABS64:
            case R_AARCH64_GLOB_DAT:
            case R_AARCH64_JUMP_SLOT:
                value = symval + (uintptr_t)r->r_addend;
                *(uint64_t *)place = value;
                break;
            case R_AARCH64_IRELATIVE: {
                uintptr_t resolver = e->load_bias + (uintptr_t)r->r_addend;
                uint64_t (*fn)(void) = (uint64_t (*)(void))resolver;
                *(uint64_t *)place = fn();
                break;
            }
            case R_AARCH64_COPY: {
                if (symidx && e->symtab && e->strtab && symidx < e->symcount) {
                    const Elf64_Sym *s = &e->symtab[symidx];
                    const char *nm = e->strtab + s->st_name;
                    void *src = sombie_resolve_symbol(nm, NULL);
                    if (src && s->st_size) memcpy((void *)place, src, (size_t)s->st_size);
                }
                break;
            }
            case R_AARCH64_TLS_TPREL64:
            case R_AARCH64_TLSDESC:
                // Not used by Sombie's libraries; bind zero so loading can continue.
                *(uint64_t *)place = symval;
                break;
            default:
                if (g_logged_unresolved < 120) {
                    sombie_log("[elf] %s: unhandled reloc type %u at 0x%llx", e->name, type,
                               (unsigned long long)r->r_offset);
                    g_logged_unresolved++;
                }
                *failed = 1;
                break;
        }
    }
}

int sombie_elf_relocate(sombie_elf *e, char *err, size_t errlen) {
    if (!e) return -1;
    if (e->relocated) return 0;
    int failed = 0;
    g_logged_unresolved = 0;
    g_unresolved_count = 0;
    if (e->rela && e->relasz) apply_rela(e, e->rela, e->relasz, err, errlen, &failed);
    if (e->jmprel && e->pltrelsz && e->pltrel_type == DT_RELA) apply_rela(e, e->jmprel, e->pltrelsz, err, errlen, &failed);

    // Set final page protections.
    size_t pages = e->map_size / e->page_size;
    if (pages == 0) pages = 1;
    unsigned char *prot = (unsigned char *)calloc(pages, 1);
    if (prot) {
        for (int i = 0; i < e->phnum; i++) {
            const Elf64_Phdr *ph = &e->phdrs[i];
            if (ph->p_type != PT_LOAD || ph->p_memsz == 0) continue;
            uint64_t lo = page_align_down(ph->p_vaddr, e->page_size);
            uint64_t hi = page_align_up(ph->p_vaddr + ph->p_memsz, e->page_size);
            unsigned char p = 0;
            if (ph->p_flags & PF_R) p |= 1;
            if (ph->p_flags & PF_W) p |= 2;
            if (ph->p_flags & PF_X) p |= 4;
            for (uint64_t v = lo; v < hi; v += e->page_size) {
                size_t idx = (size_t)((v - e->min_vaddr) / e->page_size);
                if (idx < pages) prot[idx] |= p;
            }
        }
        size_t i = 0;
        while (i < pages) {
            size_t j = i + 1;
            while (j < pages && prot[j] == prot[i]) j++;
            int mp = 0;
            if (prot[i] & 1) mp |= PROT_READ;
            if (prot[i] & 2) mp |= PROT_WRITE;
            if (prot[i] & 4) mp |= PROT_EXEC;
            if (mp == 0) mp = PROT_READ;
            uint8_t *prot_base = e->dual_mapped ? e->exec_map : e->map;
            if (mprotect(prot_base + i * e->page_size, (j - i) * e->page_size, mp) != 0) {
                sombie_log("[elf] %s: mprotect(0x%zx..0x%zx) prot=%d failed: %s", e->name,
                           i * e->page_size, j * e->page_size, mp, strerror(errno));
            }
            if (mp & PROT_EXEC) {
                sombie_flush_icache(prot_base + i * e->page_size, (j - i) * e->page_size);
                if (!e->dual_mapped) sombie_jit26_prepare(prot_base + i * e->page_size, (j - i) * e->page_size);
            }
            i = j;
        }
        free(prot);
    }
    e->relocated = 1;
    sombie_log("[elf] relocated %s (%zu relocs, %d unresolved strong)", e->name,
               (e->relasz + e->pltrelsz) / sizeof(Elf64_Rela), g_unresolved_count);
    if (failed) {
        set_err(err, errlen, "%s had unhandled relocations", e->name);
        return -1;
    }
    return 0;
}

int sombie_elf_run_init(sombie_elf *e, char *err, size_t errlen) {
    if (!e) return -1;
    if (e->init_addr) {
        void (*init_fn)(void) = (void (*)(void))e->init_addr;
        sombie_log("[elf] running DT_INIT of %s", e->name);
        init_fn();
    }
    if (e->init_array && e->init_arraysz) {
        size_t n = e->init_arraysz / sizeof(uintptr_t);
        sombie_log("[elf] running %zu initializers of %s", n, e->name);
        for (size_t i = 0; i < n; i++) {
            uintptr_t fn = e->init_array[i];
            if (fn) {
                sombie_log("[elf] %s init %zu/%zu at 0x%llx", e->name, i + 1, n, (unsigned long long)fn);
                void (*f)(void) = (void (*)(void))fn;
                f();
            }
        }
        sombie_log("[elf] initializers done for %s", e->name);
        sombie_log_flush();
    }
    (void)err; (void)errlen;
    return 0;
}

void sombie_elf_register_global(sombie_elf *e) {
    if (!e || e->registered) return;
    if (g_object_count < MAX_OBJECTS) {
        g_objects[g_object_count++] = e;
        e->registered = 1;
    }
}

void *sombie_elf_base(const sombie_elf *e) { return e ? (void *)e->load_bias : NULL; }
const char *sombie_elf_path(const sombie_elf *e) { return e ? e->path : ""; }

void sombie_elf_free(sombie_elf *e) {
    if (!e) return;
    if (e->registered) {
        for (int i = 0; i < g_object_count; i++) {
            if (g_objects[i] == e) {
                for (int j = i; j < g_object_count - 1; j++) g_objects[j] = g_objects[j + 1];
                g_object_count--;
                break;
            }
        }
    }
    if (e->dual_mapped) {
        sombie_jit26_free_dual(e->exec_map, e->map, e->map_size);
    } else if (e->map) {
        munmap(e->map, e->map_size);
    }
    free(e->phdrs);
    free(e->phdrs_copy);
    free(e->exports);
    free(e->file);
    free(e);
}

// dl_iterate_phdr support for libc++_shared's statically linked unwinder.
typedef struct sombie_dl_phdr_info {
    uint64_t dlpi_addr;
    const char *dlpi_name;
    const Elf64_Phdr *dlpi_phdr;
    uint16_t dlpi_phnum;
    uint16_t __pad;
    unsigned long long dlpi_adds;
    unsigned long long dlpi_subs;
    size_t dlpi_tls_modid;
    void *dlpi_tls_data;
} sombie_dl_phdr_info;

int sombie_dl_iterate_phdr(int (*callback)(sombie_dl_phdr_info *, size_t, void *), void *data) {
    if (!callback) return 0;
    for (int i = 0; i < g_object_count; i++) {
        sombie_elf *e = g_objects[i];
        if (!e) continue;
        sombie_dl_phdr_info info;
        memset(&info, 0, sizeof(info));
        info.dlpi_addr = e->load_bias;
        info.dlpi_name = e->path;
        info.dlpi_phdr = e->phdrs_copy;
        info.dlpi_phnum = (uint16_t)e->phnum;
        info.dlpi_adds = (unsigned long long)g_object_count;
        int rc = callback(&info, sizeof(info), data);
        if (rc != 0) return rc;
    }
    return 0;
}

int sombie_dladdr(const void *addr, void *info_out) {
    // Minimal Dl_info compatible layout on both Apple and Linux: {fname, fbase, sname, saddr}.
    typedef struct { const char *dli_fname; void *dli_fbase; const char *dli_sname; void *dli_saddr; } dl_info_compat;
    dl_info_compat *out = (dl_info_compat *)info_out;
    if (!out) return 0;
    uintptr_t a = (uintptr_t)addr;
    for (int i = 0; i < g_object_count; i++) {
        sombie_elf *e = g_objects[i];
        if (!e || !e->exec_map) continue;
        if (a >= (uintptr_t)e->exec_map && a < (uintptr_t)e->exec_map + e->map_size) {
            out->dli_fname = e->path;
            out->dli_fbase = (void *)e->load_bias;
            out->dli_sname = NULL;
            out->dli_saddr = NULL;
            // Find nearest preceding export.
            for (size_t j = 0; j < e->export_count; j++) {
                if (e->exports[j].addr <= a && (uintptr_t)e->exports[j].addr > (uintptr_t)out->dli_saddr) {
                    out->dli_sname = e->exports[j].name;
                    out->dli_saddr = (void *)e->exports[j].addr;
                }
            }
            return 1;
        }
    }
    return 0;
}

// dlfcn wrappers used by the shim (named differently so Darwin symbols are untouched).
void *sombie_dlopen_real(const char *name, int flags);
