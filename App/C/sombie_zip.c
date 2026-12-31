#include "sombie_internal.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <time.h>
#include <zlib.h>

#define ZIP_LOCAL_SIG 0x04034b50u
#define ZIP_CENTRAL_SIG 0x02014b50u
#define ZIP_EOCD_SIG 0x06054b50u

typedef struct {
    char *name;
    uint16_t method;
    uint16_t flags;
    uint32_t crc;
    uint64_t comp_size;
    uint64_t uncomp_size;
    uint64_t local_offset;
} zip_entry;

struct sombie_zip {
    char *path;
    FILE *fp;
    uint64_t file_size;
    zip_entry *entries;
    int count;
};

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint64_t rd64(const uint8_t *p) {
    return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32);
}

static void set_err(char *err, size_t errlen, const char *fmt, ...) {
    if (!err || errlen == 0) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, errlen, fmt, ap);
    va_end(ap);
}

sombie_zip *sombie_zip_open(const char *path, char *err, size_t errlen) {
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        set_err(err, errlen, "cannot open %s: %s", path, strerror(errno));
        return NULL;
    }
    if (fseek(fp, 0, SEEK_END) != 0) { fclose(fp); return NULL; }
    long sz_long = ftell(fp);
    if (sz_long < 22) { fclose(fp); set_err(err, errlen, "not a zip file: %s", path); return NULL; }
    uint64_t fsz = (uint64_t)sz_long;
    uint64_t tail_len = fsz < 65557 ? fsz : 65557;
    uint8_t *tail = (uint8_t *)malloc((size_t)tail_len);
    if (!tail) { fclose(fp); return NULL; }
    fseek(fp, (long)(fsz - tail_len), SEEK_SET);
    if (fread(tail, 1, (size_t)tail_len, fp) != tail_len) {
        free(tail); fclose(fp); set_err(err, errlen, "short read: %s", path); return NULL;
    }
    long eocd = -1;
    for (long i = (long)tail_len - 22; i >= 0; i--) {
        if (rd32(tail + i) == ZIP_EOCD_SIG) { eocd = i; break; }
    }
    if (eocd < 0) {
        free(tail); fclose(fp); set_err(err, errlen, "no zip end record: %s", path); return NULL;
    }
    uint16_t disk = rd16(tail + eocd + 4);
    uint16_t cd_disk = rd16(tail + eocd + 6);
    uint16_t count16 = rd16(tail + eocd + 10);
    uint32_t cd_size = rd32(tail + eocd + 12);
    uint32_t cd_off = rd32(tail + eocd + 16);
    free(tail);
    if (disk != 0 || cd_disk != 0) {
        fclose(fp); set_err(err, errlen, "multi-disk zip not supported: %s", path); return NULL;
    }
    if (cd_off == 0xffffffffu || cd_size == 0xffffffffu || count16 == 0xffff) {
        fclose(fp); set_err(err, errlen, "zip64 not supported: %s", path); return NULL;
    }
    if ((uint64_t)cd_off + cd_size > fsz) {
        fclose(fp); set_err(err, errlen, "bad central directory: %s", path); return NULL;
    }
    uint8_t *cd = (uint8_t *)malloc(cd_size ? cd_size : 1);
    if (!cd) { fclose(fp); return NULL; }
    fseek(fp, (long)cd_off, SEEK_SET);
    if (fread(cd, 1, cd_size, fp) != cd_size) {
        free(cd); fclose(fp); set_err(err, errlen, "short central directory read: %s", path); return NULL;
    }
    sombie_zip *z = (sombie_zip *)calloc(1, sizeof(*z));
    if (!z) { free(cd); fclose(fp); return NULL; }
    z->path = strdup(path);
    z->fp = fp;
    z->file_size = fsz;
    z->count = (int)count16;
    z->entries = (zip_entry *)calloc((size_t)(z->count ? z->count : 1), sizeof(zip_entry));
    if (!z->entries) { sombie_zip_close(z); free(cd); return NULL; }
    size_t pos = 0;
    int ok = 1;
    for (int i = 0; i < z->count; i++) {
        if (pos + 46 > cd_size || rd32(cd + pos) != ZIP_CENTRAL_SIG) { ok = 0; break; }
        uint8_t *h = cd + pos;
        zip_entry *e = &z->entries[i];
        e->flags = rd16(h + 8);
        e->method = rd16(h + 10);
        e->crc = rd32(h + 16);
        e->comp_size = rd32(h + 20);
        e->uncomp_size = rd32(h + 24);
        uint16_t nlen = rd16(h + 28);
        uint16_t elen = rd16(h + 30);
        uint16_t clen = rd16(h + 32);
        e->local_offset = rd32(h + 42);
        if (pos + 46 + nlen + elen + clen > cd_size) { ok = 0; break; }
        e->name = (char *)malloc((size_t)nlen + 1);
        if (!e->name) { ok = 0; break; }
        memcpy(e->name, h + 46, nlen);
        e->name[nlen] = 0;
        // extra field: look for zip64 sizes (0x0001) if values are 0xffffffff
        if (e->uncomp_size == 0xffffffffu || e->comp_size == 0xffffffffu || e->local_offset == 0xffffffffu) {
            const uint8_t *extra = h + 46 + nlen;
            size_t ep = 0;
            while (ep + 4 <= elen) {
                uint16_t id = rd16(extra + ep);
                uint16_t esz = rd16(extra + ep + 2);
                if (ep + 4 + esz > elen) break;
                if (id == 0x0001) {
                    size_t q = ep + 4;
                    if (e->uncomp_size == 0xffffffffu && q + 8 <= ep + 4 + esz) { e->uncomp_size = rd64(extra + q); q += 8; }
                    if (e->comp_size == 0xffffffffu && q + 8 <= ep + 4 + esz) { e->comp_size = rd64(extra + q); q += 8; }
                    if (e->local_offset == 0xffffffffu && q + 8 <= ep + 4 + esz) { e->local_offset = rd64(extra + q); q += 8; }
                }
                ep += 4 + esz;
            }
        }
        if (e->method != 0 && e->method != 8) { ok = 0; set_err(err, errlen, "unsupported zip method %u for %s", e->method, e->name); break; }
        if (e->local_offset + 30 > fsz) { ok = 0; set_err(err, errlen, "bad local header offset for %s", e->name); break; }
        pos += 46 + nlen + elen + clen;
    }
    free(cd);
    if (!ok) {
        if (err && !*err) set_err(err, errlen, "corrupt zip: %s", path);
        sombie_zip_close(z);
        return NULL;
    }
    return z;
}

void sombie_zip_close(sombie_zip *z) {
    if (!z) return;
    if (z->entries) {
        for (int i = 0; i < z->count; i++) free(z->entries[i].name);
        free(z->entries);
    }
    if (z->fp) fclose(z->fp);
    free(z->path);
    free(z);
}

int sombie_zip_count(const sombie_zip *z) { return z ? z->count : 0; }
const char *sombie_zip_name(const sombie_zip *z, int i) { return z && i >= 0 && i < z->count ? z->entries[i].name : ""; }
uint64_t sombie_zip_usize(const sombie_zip *z, int i) { return z && i >= 0 && i < z->count ? z->entries[i].uncomp_size : 0; }
int sombie_zip_is_dir(const sombie_zip *z, int i) {
    if (!z || i < 0 || i >= z->count) return 0;
    const char *n = z->entries[i].name;
    size_t l = strlen(n);
    return l > 0 && n[l - 1] == '/';
}

static int zip_read_at(FILE *fp, uint64_t off, void *buf, size_t len) {
    if (fseek(fp, (long)off, SEEK_SET) != 0) return -1;
    return fread(buf, 1, len, fp) == len ? 0 : -1;
}

// Stream the entry data into write_cb in uncompressed chunks.
typedef int (*zip_write_cb)(void *ctx, const uint8_t *data, size_t len);
static int zip_stream_entry(const sombie_zip *z, int index, zip_write_cb cb, void *ctx, char *err, size_t errlen) {
    if (!z || index < 0 || index >= z->count) return -1;
    const zip_entry *e = &z->entries[index];
    uint8_t lh[30];
    if (zip_read_at(z->fp, e->local_offset, lh, 30) != 0 || rd32(lh) != ZIP_LOCAL_SIG) {
        set_err(err, errlen, "bad local header for %s", e->name);
        return -1;
    }
    uint16_t nlen = rd16(lh + 26), elen = rd16(lh + 28);
    uint64_t data_off = e->local_offset + 30 + nlen + elen;
    if (data_off + e->comp_size > z->file_size) {
        set_err(err, errlen, "truncated entry %s", e->name);
        return -1;
    }
    if (fseek(z->fp, (long)data_off, SEEK_SET) != 0) return -1;
    uint32_t crc = (uint32_t)crc32(0, Z_NULL, 0);
    if (e->method == 0) {
        if (e->comp_size != e->uncomp_size) {
            set_err(err, errlen, "stored entry size mismatch: %s", e->name);
            return -1;
        }
        uint8_t buf[65536];
        uint64_t left = e->comp_size;
        while (left > 0) {
            size_t chunk = left > sizeof(buf) ? sizeof(buf) : (size_t)left;
            if (fread(buf, 1, chunk, z->fp) != chunk) { set_err(err, errlen, "read failed: %s", e->name); return -1; }
            crc = (uint32_t)crc32(crc, buf, (uInt)chunk);
            if (cb(ctx, buf, chunk) != 0) { set_err(err, errlen, "write failed: %s", e->name); return -1; }
            left -= chunk;
        }
    } else {
        z_stream strm;
        memset(&strm, 0, sizeof(strm));
        if (inflateInit2(&strm, -MAX_WBITS) != Z_OK) { set_err(err, errlen, "inflate init failed"); return -1; }
        uint8_t inbuf[65536], outbuf[65536];
        uint64_t in_left = e->comp_size;
        int done = 0;
        uint64_t total_out = 0;
        while (!done) {
            if (strm.avail_in == 0) {
                if (in_left == 0) break;
                size_t chunk = in_left > sizeof(inbuf) ? sizeof(inbuf) : (size_t)in_left;
                if (fread(inbuf, 1, chunk, z->fp) != chunk) { inflateEnd(&strm); set_err(err, errlen, "read failed: %s", e->name); return -1; }
                in_left -= chunk;
                strm.next_in = inbuf;
                strm.avail_in = (uInt)chunk;
            }
            do {
                strm.next_out = outbuf;
                strm.avail_out = sizeof(outbuf);
                int rc = inflate(&strm, Z_NO_FLUSH);
                if (rc != Z_OK && rc != Z_STREAM_END) {
                    inflateEnd(&strm);
                    set_err(err, errlen, "inflate failed (%d): %s", rc, e->name);
                    return -1;
                }
                size_t produced = sizeof(outbuf) - strm.avail_out;
                if (produced) {
                    total_out += produced;
                    if (total_out > e->uncomp_size) {
                        inflateEnd(&strm);
                        set_err(err, errlen, "entry larger than declared: %s", e->name);
                        return -1;
                    }
                    crc = (uint32_t)crc32(crc, outbuf, (uInt)produced);
                    if (cb(ctx, outbuf, produced) != 0) { inflateEnd(&strm); set_err(err, errlen, "write failed: %s", e->name); return -1; }
                }
                if (rc == Z_STREAM_END) { done = 1; break; }
            } while (strm.avail_out == 0 || strm.avail_in > 0);
        }
        inflateEnd(&strm);
        if (total_out != e->uncomp_size) {
            set_err(err, errlen, "size mismatch for %s (%llu != %llu)", e->name,
                    (unsigned long long)total_out, (unsigned long long)e->uncomp_size);
            return -1;
        }
    }
    if ((uint32_t)crc != e->crc) {
        set_err(err, errlen, "crc mismatch for %s", e->name);
        return -1;
    }
    return 0;
}

typedef struct { FILE *fp; } file_sink;
static int file_write_cb(void *ctx, const uint8_t *data, size_t len) {
    file_sink *s = (file_sink *)ctx;
    return fwrite(data, 1, len, s->fp) == len ? 0 : -1;
}

typedef struct { uint8_t *buf; size_t cap; size_t len; } mem_sink;
static int mem_write_cb(void *ctx, const uint8_t *data, size_t len) {
    mem_sink *s = (mem_sink *)ctx;
    if (s->len + len > s->cap) {
        size_t nc = s->cap ? s->cap * 2 : 4096;
        while (nc < s->len + len) nc *= 2;
        uint8_t *nb = (uint8_t *)realloc(s->buf, nc);
        if (!nb) return -1;
        s->buf = nb; s->cap = nc;
    }
    memcpy(s->buf + s->len, data, len);
    s->len += len;
    return 0;
}

int sombie_zip_read_entry(const sombie_zip *z, int index, uint8_t **out, size_t *out_len, char *err, size_t errlen) {
    if (!z || index < 0 || index >= z->count) return -1;
    mem_sink sink = {0};
    if (zip_stream_entry(z, index, mem_write_cb, &sink, err, errlen) != 0) {
        free(sink.buf);
        return -1;
    }
    *out = sink.buf ? sink.buf : (uint8_t *)calloc(1, 1);
    *out_len = sink.len;
    return 0;
}

int sombie_zip_extract_entry(const sombie_zip *z, int index, const char *dest_path, char *err, size_t errlen) {
    if (!z || index < 0 || index >= z->count) return -1;
    if (sombie_zip_is_dir(z, index)) return sombie_mkdir_p(dest_path);
    char parent[PATH_MAX];
    snprintf(parent, sizeof(parent), "%s", dest_path);
    char *slash = strrchr(parent, '/');
    if (slash) { *slash = 0; if (*parent) sombie_mkdir_p(parent); }
    FILE *fp = fopen(dest_path, "wb");
    if (!fp) { set_err(err, errlen, "cannot create %s: %s", dest_path, strerror(errno)); return -1; }
    file_sink sink = { fp };
    int rc = zip_stream_entry(z, index, file_write_cb, &sink, err, errlen);
    if (fclose(fp) != 0 && rc == 0) { set_err(err, errlen, "close failed: %s", dest_path); rc = -1; }
    if (rc != 0) unlink(dest_path);
    return rc;
}

static int find_entry(const sombie_zip *z, const char *name) {
    int n = sombie_zip_count(z);
    for (int i = 0; i < n; i++) {
        if (strcmp(sombie_zip_name(z, i), name) == 0) return i;
    }
    return -1;
}

static int entry_has_prefix(const sombie_zip *z, const char *prefix) {
    int n = sombie_zip_count(z);
    size_t pl = strlen(prefix);
    for (int i = 0; i < n; i++) {
        const char *nm = sombie_zip_name(z, i);
        if (strncmp(nm, prefix, pl) == 0) return 1;
    }
    return 0;
}

static void rm_rf(const char *path) {
    struct stat st;
    if (lstat(path, &st) != 0) return;
    if (S_ISDIR(st.st_mode)) {
        DIR *d = opendir(path);
        if (d) {
            struct dirent *de;
            while ((de = readdir(d)) != NULL) {
                if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
                char child[PATH_MAX];
                sombie_join_path(child, sizeof(child), path, de->d_name);
                rm_rf(child);
            }
            closedir(d);
        }
        rmdir(path);
    } else {
        unlink(path);
    }
}

static int json_get_string(const char *json, const char *key, char *out, size_t out_len) {
    char pat[128];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(json, pat);
    if (!p) return -1;
    p += strlen(pat);
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r' || *p == ':') p++;
    if (*p != '"') {
        // numeric value
        size_t i = 0;
        while (*p && *p != ',' && *p != '}' && *p != '\n' && i + 1 < out_len) out[i++] = *p++;
        out[i] = 0;
        return i > 0 ? 0 : -1;
    }
    p++;
    size_t i = 0;
    while (*p && *p != '"') {
        if (*p == '\\' && p[1]) p++;
        if (i + 1 < out_len) out[i++] = *p;
        p++;
    }
    out[i] = 0;
    return 0;
}

static int extract_tree(const sombie_zip *apk, const char *prefix, const char *dest_dir,
                        int *done, int total, sombie_progress_cb cb, void *ctx,
                        const char *stage, char *err, size_t errlen) {
    int n = sombie_zip_count(apk);
    size_t pl = strlen(prefix);
    for (int i = 0; i < n; i++) {
        const char *nm = sombie_zip_name(apk, i);
        if (strncmp(nm, prefix, pl) != 0) continue;
        const char *rel = nm + pl;
        if (!*rel) continue;
        if (strstr(rel, "..") != NULL) continue;
        char out[PATH_MAX];
        sombie_join_path(out, sizeof(out), dest_dir, rel);
        if (sombie_zip_is_dir(apk, i)) {
            if (sombie_mkdir_p(out) != 0) {
                set_err(err, errlen, "cannot create directory %s", out);
                return -1;
            }
        } else {
            if (sombie_zip_extract_entry(apk, i, out, err, errlen) != 0) return -1;
        }
        (*done)++;
        if (cb) cb(ctx, stage, total > 0 ? (double)(*done) / (double)total : 0.0);
    }
    return 0;
}

int sombie_import_xapk(const char *xapk_path, const char *root_dir,
                       sombie_progress_cb cb, void *ctx,
                       char *err, size_t errlen) {
    if (err && errlen) err[0] = 0;
    if (!xapk_path || !root_dir) { set_err(err, errlen, "missing arguments"); return -1; }
    if (sombie_mkdir_p(root_dir) != 0) { set_err(err, errlen, "cannot create %s", root_dir); return -1; }
    char tmp_root[PATH_MAX], tmp_apk[PATH_MAX], tmp_game[PATH_MAX], tmp_lib[PATH_MAX];
    sombie_join_path(tmp_root, sizeof(tmp_root), root_dir, ".import-tmp");
    rm_rf(tmp_root);
    if (sombie_mkdir_p(tmp_root) != 0) { set_err(err, errlen, "cannot create temp dir"); return -1; }
    sombie_join_path(tmp_game, sizeof(tmp_game), root_dir, ".import-game");
    sombie_join_path(tmp_lib, sizeof(tmp_lib), root_dir, ".import-lib");
    rm_rf(tmp_game);
    rm_rf(tmp_lib);
    if (sombie_mkdir_p(tmp_game) != 0 || sombie_mkdir_p(tmp_lib) != 0) {
        set_err(err, errlen, "cannot create staging dirs");
        return -1;
    }

    sombie_log("[import] opening %s", xapk_path);
    sombie_zip *xapk = sombie_zip_open(xapk_path, err, errlen);
    if (!xapk) return -1;

    // Read XAPK manifest.json for the version label.
    char version_name[128] = "", version_code[64] = "", package_name[128] = "sombie.app";
    int mi = find_entry(xapk, "manifest.json");
    if (mi >= 0) {
        uint8_t *mb = NULL; size_t mlen = 0;
        if (sombie_zip_read_entry(xapk, mi, &mb, &mlen, err, errlen) == 0) {
            char *mj = (char *)malloc(mlen + 1);
            if (mj) {
                memcpy(mj, mb, mlen); mj[mlen] = 0;
                json_get_string(mj, "version_name", version_name, sizeof(version_name));
                json_get_string(mj, "version_code", version_code, sizeof(version_code));
                json_get_string(mj, "package_name", package_name, sizeof(package_name));
                free(mj);
            }
            free(mb);
        }
    }
    sombie_log("[import] xapk package=%s version=%s (%s)", package_name, version_name, version_code);

    sombie_zip *base = NULL, *split = NULL;
    char base_path[PATH_MAX] = "", split_path[PATH_MAX] = "";
    int xn = sombie_zip_count(xapk);
    for (int i = 0; i < xn && (!base || !split); i++) {
        const char *nm = sombie_zip_name(xapk, i);
        if (!sombie_ends_with_ci(nm, ".apk")) continue;
        snprintf(tmp_apk, sizeof(tmp_apk), "%s/inspect.apk", tmp_root);
        if (sombie_zip_extract_entry(xapk, i, tmp_apk, err, errlen) != 0) goto fail;
        sombie_zip *apk = sombie_zip_open(tmp_apk, err, errlen);
        if (!apk) goto fail;
        int is_base = find_entry(apk, "assets/manifest.txt") >= 0 || entry_has_prefix(apk, "assets/assets/") || entry_has_prefix(apk, "assets/shaders/");
        int is_split = entry_has_prefix(apk, "lib/arm64-v8a/");
        if (is_base && !base) {
            base = apk;
            snprintf(base_path, sizeof(base_path), "%s/base.apk", tmp_root);
            rename(tmp_apk, base_path);
            // Reopen under its permanent path.
            sombie_zip_close(base);
            base = sombie_zip_open(base_path, err, errlen);
            if (!base) goto fail;
            sombie_log("[import] base apk: %s", nm);
        } else if (is_split && !split) {
            split = apk;
            snprintf(split_path, sizeof(split_path), "%s/split.apk", tmp_root);
            rename(tmp_apk, split_path);
            sombie_zip_close(split);
            split = sombie_zip_open(split_path, err, errlen);
            if (!split) goto fail;
            sombie_log("[import] arm64 split: %s", nm);
        } else {
            sombie_zip_close(apk);
        }
        unlink(tmp_apk);
    }
    if (!base) { set_err(err, errlen, "no base APK with assets found in XAPK"); goto fail; }
    if (!split) { set_err(err, errlen, "no arm64 split APK found in XAPK"); goto fail; }

    // Count the files we will extract (base assets + split libs).
    int total = 0;
    int bn = sombie_zip_count(base), sn = sombie_zip_count(split);
    for (int i = 0; i < bn; i++) {
        const char *nm = sombie_zip_name(base, i);
        if (strncmp(nm, "assets/", 7) == 0 && !sombie_zip_is_dir(base, i)) total++;
    }
    for (int i = 0; i < sn; i++) {
        const char *nm = sombie_zip_name(split, i);
        if (strncmp(nm, "lib/arm64-v8a/", 14) == 0 && !sombie_zip_is_dir(split, i)) total++;
    }
    sombie_log("[import] extracting %d files", total);
    int done = 0;
    if (cb) cb(ctx, "Extracting game assets...", 0.0);
    if (extract_tree(base, "assets/", tmp_game, &done, total, cb, ctx, "Extracting game assets...", err, errlen) != 0) goto fail;
    if (extract_tree(split, "lib/arm64-v8a/", tmp_lib, &done, total, cb, ctx, "Extracting game libraries...", err, errlen) != 0) goto fail;

    // The game compares manifest.installed.txt against manifest.txt and skips
    // its own extraction when they match. Make the pre-extracted copy current.
    {
        char src_manifest[PATH_MAX], dst_installed[PATH_MAX];
        sombie_join_path(src_manifest, sizeof(src_manifest), tmp_game, "manifest.txt");
        sombie_join_path(dst_installed, sizeof(dst_installed), tmp_game, "manifest.installed.txt");
        if (sombie_file_exists(src_manifest)) {
            if (sombie_copy_file(src_manifest, dst_installed) != 0) {
                set_err(err, errlen, "cannot write manifest.installed.txt");
                goto fail;
            }
        }
    }

    // Verify the essential files are present.
    const char *required_game[] = { "manifest.txt", "shaders/scene3d.wgsl", NULL };
    for (int i = 0; required_game[i]; i++) {
        char p[PATH_MAX];
        sombie_join_path(p, sizeof(p), tmp_game, required_game[i]);
        if (!sombie_file_exists(p)) {
            set_err(err, errlen, "extracted assets are missing %s", required_game[i]);
            goto fail;
        }
    }
    const char *required_libs[] = { "libmain.so", "libc++_shared.so", "libSDL3.so", "libwgpu_native.so", NULL };
    for (int i = 0; required_libs[i]; i++) {
        char p[PATH_MAX];
        sombie_join_path(p, sizeof(p), tmp_lib, required_libs[i]);
        if (!sombie_file_exists(p)) {
            set_err(err, errlen, "extracted libraries are missing %s", required_libs[i]);
            goto fail;
        }
    }

    // Write metadata outside the asset tree.
    char meta[1024];
    int mn = snprintf(meta, sizeof(meta),
        "{\n  \"package_name\": \"%s\",\n  \"version_name\": \"%s\",\n  \"version_code\": \"%s\",\n  \"imported_at\": %lld\n}\n",
        package_name, version_name, version_code, (long long)time(NULL));
    char meta_path[PATH_MAX];
    sombie_join_path(meta_path, sizeof(meta_path), root_dir, "import.json");
    if (sombie_write_file(meta_path, meta, (size_t)mn) != 0) {
        set_err(err, errlen, "cannot write import.json");
        goto fail;
    }

    // Swap the new import in place, keeping the old one if anything failed above.
    char game_dir[PATH_MAX], lib_dir[PATH_MAX];
    sombie_join_path(game_dir, sizeof(game_dir), root_dir, "game");
    sombie_join_path(lib_dir, sizeof(lib_dir), root_dir, "lib");
    rm_rf(game_dir);
    rm_rf(lib_dir);
    if (rename(tmp_game, game_dir) != 0) { set_err(err, errlen, "cannot install game dir: %s", strerror(errno)); goto fail; }
    if (rename(tmp_lib, lib_dir) != 0) { set_err(err, errlen, "cannot install lib dir: %s", strerror(errno)); goto fail; }

    sombie_zip_close(base);
    sombie_zip_close(split);
    sombie_zip_close(xapk);
    rm_rf(tmp_root);
    sombie_log("[import] done: %d files extracted", total);
    if (cb) cb(ctx, "Import complete", 1.0);
    return 0;

fail:
    if (base) sombie_zip_close(base);
    if (split) sombie_zip_close(split);
    if (xapk) sombie_zip_close(xapk);
    rm_rf(tmp_root);
    return -1;
}

int sombie_game_imported(const char *root_dir, char *version_out, size_t version_len) {
    if (version_out && version_len) version_out[0] = 0;
    if (!root_dir) return 0;
    char p[PATH_MAX];
    sombie_join_path(p, sizeof(p), root_dir, "game/manifest.txt");
    if (!sombie_file_exists(p)) return 0;
    sombie_join_path(p, sizeof(p), root_dir, "lib/libmain.so");
    if (!sombie_file_exists(p)) return 0;
    sombie_join_path(p, sizeof(p), root_dir, "import.json");
    size_t len = 0;
    char *meta = sombie_read_file(p, &len);
    if (meta) {
        if (version_out && version_len) json_get_string(meta, "version_name", version_out, version_len);
        free(meta);
    }
    return 1;
}
