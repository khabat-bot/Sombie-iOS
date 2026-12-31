#define _GNU_SOURCE
#include "sombie_internal.h"
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/select.h>
#include <poll.h>
#include <unistd.h>
#include <arpa/inet.h>

// These live in sombie_bionic.c.
extern void sombie_sync_errno_from_darwin(void);
extern int sombie_darwin_to_bionic_errno(int e);
extern int sombie_bionic_to_darwin_errno(int e);
extern void sombie_set_bionic_errno_value(int e);

#if defined(__APPLE__)
#ifndef AF_INET6
#define AF_INET6 30
#endif
#endif

static int bionic_to_host_domain(int d) {
#if defined(__APPLE__)
    if (d == 10) return AF_INET6;
#endif
    return d;
}
static int host_to_bionic_domain(int d) {
#if defined(__APPLE__)
    if (d == AF_INET6) return 10;
#endif
    return d;
}

typedef struct {
    uint16_t family;
    uint16_t port;
    uint32_t addr;
    uint8_t zero[8];
} bionic_sockaddr_in;

typedef struct {
    uint16_t family;
    uint16_t port;
    uint32_t flowinfo;
    uint8_t addr[16];
    uint32_t scope_id;
} bionic_sockaddr_in6;

static int bionic_to_darwin_sockaddr(const void *src, unsigned int srclen, void *dst, unsigned int *dstlen) {
    if (!src || srclen < 2) return -1;
    const uint8_t *b = (const uint8_t *)src;
    uint16_t fam = (uint16_t)(b[0] | (b[1] << 8));
#if defined(__APPLE__)
    memset(dst, 0, 128);
    if (fam == 2 && srclen >= 16) { // AF_INET
        const bionic_sockaddr_in *bi = (const bionic_sockaddr_in *)src;
        struct sockaddr_in *di = (struct sockaddr_in *)dst;
        di->sin_len = sizeof(struct sockaddr_in);
        di->sin_family = AF_INET;
        memcpy(&di->sin_port, &bi->port, 2);
        memcpy(&di->sin_addr.s_addr, &bi->addr, 4);
        *dstlen = sizeof(struct sockaddr_in);
        return 0;
    }
    if (fam == 10 && srclen >= 28) { // bionic AF_INET6 -> Darwin AF_INET6
        const bionic_sockaddr_in6 *bi = (const bionic_sockaddr_in6 *)src;
        struct sockaddr_in6 *di = (struct sockaddr_in6 *)dst;
        di->sin6_len = sizeof(struct sockaddr_in6);
        di->sin6_family = AF_INET6;
        memcpy(&di->sin6_port, &bi->port, 2);
        di->sin6_flowinfo = bi->flowinfo;
        memcpy(&di->sin6_addr, bi->addr, 16);
        di->sin6_scope_id = bi->scope_id;
        *dstlen = sizeof(struct sockaddr_in6);
        return 0;
    }
    if (fam == 1) { // AF_UNIX
        const uint8_t *path = b + 2;
        struct sockaddr_un *du = (struct sockaddr_un *)dst;
        du->sun_len = sizeof(struct sockaddr_un);
        du->sun_family = AF_UNIX;
        snprintf(du->sun_path, sizeof(du->sun_path), "%.*s", (int)(srclen > 2 ? (srclen - 2) : 0), (const char *)path);
        *dstlen = sizeof(struct sockaddr_un);
        return 0;
    }
#endif
    if (srclen > 128) srclen = 128;
    memcpy(dst, src, srclen);
    *dstlen = srclen;
    return 0;
}

static int darwin_to_bionic_sockaddr(const void *src, unsigned int srclen, void *dst, unsigned int *dstlen, unsigned int dstcap) {
#if defined(__APPLE__)
    if (!src) return -1;
    const struct sockaddr *sa = (const struct sockaddr *)src;
    memset(dst, 0, dstcap);
    if (sa->sa_family == AF_INET && srclen >= sizeof(struct sockaddr_in)) {
        const struct sockaddr_in *si = (const struct sockaddr_in *)src;
        bionic_sockaddr_in bi;
        memset(&bi, 0, sizeof(bi));
        bi.family = 2;
        memcpy(&bi.port, &si->sin_port, 2);
        memcpy(&bi.addr, &si->sin_addr.s_addr, 4);
        unsigned int n = sizeof(bi) < dstcap ? sizeof(bi) : dstcap;
        memcpy(dst, &bi, n);
        *dstlen = (unsigned int)sizeof(bi);
        return 0;
    }
    if (sa->sa_family == AF_INET6 && srclen >= sizeof(struct sockaddr_in6)) {
        const struct sockaddr_in6 *si = (const struct sockaddr_in6 *)src;
        bionic_sockaddr_in6 bi;
        memset(&bi, 0, sizeof(bi));
        bi.family = 10;
        memcpy(&bi.port, &si->sin6_port, 2);
        bi.flowinfo = si->sin6_flowinfo;
        memcpy(bi.addr, &si->sin6_addr, 16);
        bi.scope_id = si->sin6_scope_id;
        unsigned int n = sizeof(bi) < dstcap ? sizeof(bi) : dstcap;
        memcpy(dst, &bi, n);
        *dstlen = (unsigned int)sizeof(bi);
        return 0;
    }
    if (sa->sa_family == AF_UNIX) {
        const struct sockaddr_un *su = (const struct sockaddr_un *)src;
        uint8_t *b = (uint8_t *)dst;
        if (dstcap >= 2) { b[0] = 1; b[1] = 0; }
        size_t plen = strnlen(su->sun_path, sizeof(su->sun_path));
        if (dstcap > 2) {
            size_t maxp = dstcap - 2;
            if (plen > maxp) plen = maxp;
            memcpy(b + 2, su->sun_path, plen);
        }
        *dstlen = (unsigned int)(2 + plen + 1);
        return 0;
    }
#endif
    if (srclen > dstcap) srclen = dstcap;
    memcpy(dst, src, srclen);
    *dstlen = srclen;
    return 0;
}

int sombie_socket(int domain, int type, int protocol) {
    int stype = type & 0xff;
    int flags = type & ~0xff;
#if defined(__APPLE__)
    int dflags = 0;
    if (flags & 0x800) dflags |= O_NONBLOCK;
    if (flags & 0x80000) dflags |= 0; // handled with FD_CLOEXEC below
    int fd = socket(bionic_to_host_domain(domain), stype, protocol);
    if (fd < 0) { sombie_sync_errno_from_darwin(); return -1; }
    if (flags & 0x800) fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    if (flags & 0x80000) fcntl(fd, F_SETFD, FD_CLOEXEC);
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
    (void)dflags;
#else
    int fd = socket(domain, type, protocol);
    if (fd < 0) { sombie_sync_errno_from_darwin(); return -1; }
#endif
    return fd;
}

int sombie_bind(int fd, const void *addr, unsigned int len) {
    if (!addr) { sombie_set_bionic_errno_value(22); return -1; }
    unsigned char dst[128]; unsigned int dlen = 0;
    bionic_to_darwin_sockaddr(addr, len, dst, &dlen);
    int r = bind(fd, (const struct sockaddr *)dst, dlen);
    if (r != 0) sombie_sync_errno_from_darwin();
    return r;
}
int sombie_connect(int fd, const void *addr, unsigned int len) {
    if (!addr) { sombie_set_bionic_errno_value(22); return -1; }
    unsigned char dst[128]; unsigned int dlen = 0;
    bionic_to_darwin_sockaddr(addr, len, dst, &dlen);
    int r = connect(fd, (const struct sockaddr *)dst, dlen);
    if (r != 0) {
        sombie_sync_errno_from_darwin();
        static int logged;
        if (logged < 20) { logged++; sombie_log("[net] connect(%d) failed: errno %d", fd, errno); }
    }
    return r;
}
static int bionic_to_darwin_msgflags(int f) {
#if defined(__APPLE__)
    int d = 0;
    if (f & 0x1) d |= MSG_OOB;
    if (f & 0x2) d |= MSG_PEEK;
    if (f & 0x4) d |= MSG_DONTROUTE;
    if (f & 0x20) d |= MSG_TRUNC;
    if (f & 0x40) d |= MSG_DONTWAIT;
    if (f & 0x80) d |= MSG_EOR;
    if (f & 0x100) d |= MSG_WAITALL;
    return d;
#else
    return f;
#endif
}

int sombie_accept(int fd, void *addr, unsigned int *len) {
    struct sockaddr_storage ss;
    unsigned int slen = sizeof(ss);
    int cfd = accept(fd, addr ? (struct sockaddr *)&ss : NULL, addr ? &slen : NULL);
    if (cfd < 0) { sombie_sync_errno_from_darwin(); return -1; }
    if (addr && len) {
        unsigned char tmp[128]; unsigned int blen = 0;
        darwin_to_bionic_sockaddr(&ss, slen, tmp, &blen, *len < sizeof(tmp) ? *len : sizeof(tmp));
        unsigned int n = blen < *len ? blen : *len;
        memcpy(addr, tmp, n);
        *len = blen;
    }
    return cfd;
}
int sombie_listen(int fd, int backlog) {
    int r = listen(fd, backlog);
    if (r != 0) sombie_sync_errno_from_darwin();
    return r;
}
int sombie_getsockname(int fd, void *addr, unsigned int *len) {
    struct sockaddr_storage ss;
    unsigned int slen = sizeof(ss);
    if (!addr || !len) { sombie_set_bionic_errno_value(22); return -1; }
    int r = getsockname(fd, (struct sockaddr *)&ss, &slen);
    if (r != 0) { sombie_sync_errno_from_darwin(); return -1; }
    unsigned char tmp[128]; unsigned int blen = 0;
    darwin_to_bionic_sockaddr(&ss, slen, tmp, &blen, *len < sizeof(tmp) ? *len : sizeof(tmp));
    unsigned int n = blen < *len ? blen : *len;
    memcpy(addr, tmp, n);
    *len = blen;
    return 0;
}
ssize_t sombie_sendto(int fd, const void *buf, size_t len, int flags, const void *addr, unsigned int addrlen) {
    unsigned char dst[128]; unsigned int dlen = 0;
    if (addr) bionic_to_darwin_sockaddr(addr, addrlen, dst, &dlen);
    ssize_t r = sendto(fd, buf, len, bionic_to_darwin_msgflags(flags), addr ? (const struct sockaddr *)dst : NULL, dlen);
    if (r < 0) sombie_sync_errno_from_darwin();
    return r;
}
ssize_t sombie_recvfrom(int fd, void *buf, size_t len, int flags, void *addr, unsigned int *addrlen) {
    struct sockaddr_storage ss;
    unsigned int slen = sizeof(ss);
    ssize_t r = recvfrom(fd, buf, len, bionic_to_darwin_msgflags(flags), addr ? (struct sockaddr *)&ss : NULL, addr ? &slen : NULL);
    if (r < 0) { sombie_sync_errno_from_darwin(); return -1; }
    if (addr && addrlen) {
        unsigned char tmp[128]; unsigned int blen = 0;
        darwin_to_bionic_sockaddr(&ss, slen, tmp, &blen, *addrlen < sizeof(tmp) ? *addrlen : sizeof(tmp));
        unsigned int n = blen < *addrlen ? blen : *addrlen;
        memcpy(addr, tmp, n);
        *addrlen = blen;
    }
    return r;
}
int sombie_shutdown(int fd, int how) {
    int r = shutdown(fd, how);
    if (r != 0) sombie_sync_errno_from_darwin();
    return r;
}

static int map_sock_level(int level) {
#if defined(__APPLE__)
    if (level == 1) return SOL_SOCKET;
    if (level == 41) return IPPROTO_IPV6;
#endif
    return level;
}

static int map_sock_opt(int level, int opt, int *is_error_opt) {
    if (is_error_opt) *is_error_opt = 0;
#if defined(__APPLE__)
    if (level == 1) {
        switch (opt) {
            case 1: return SO_DEBUG;
            case 2: return SO_REUSEADDR;
            case 3: return SO_TYPE;
            case 4: *is_error_opt = 1; return SO_ERROR;
            case 5: return SO_DONTROUTE;
            case 6: return SO_BROADCAST;
            case 7: return SO_SNDBUF;
            case 8: return SO_RCVBUF;
            case 9: return SO_KEEPALIVE;
            case 10: return SO_OOBINLINE;
            case 13: return SO_LINGER;
            case 15: return SO_REUSEPORT;
            case 18: return SO_RCVLOWAT;
            case 19: return SO_SNDLOWAT;
            case 20: return SO_RCVTIMEO;
            case 21: return SO_SNDTIMEO;
            case 30: return SO_ACCEPTCONN;
            case 38: return SO_NOSIGPIPE;
            default: return opt;
        }
    }
    if (level == 6) {
        switch (opt) {
            case 1: return TCP_NODELAY;
            case 2: return TCP_MAXSEG;
            case 4: return TCP_KEEPALIVE;
            case 5: return TCP_KEEPINTVL;
            case 6: return TCP_KEEPCNT;
            default: return opt;
        }
    }
    if (level == 0) {
        switch (opt) {
            case 2: return IP_TTL;
            default: return opt;
        }
    }
#endif
    return opt;
}

int sombie_setsockopt(int fd, int level, int optname, const void *optval, unsigned int optlen) {
    int iserr = 0;
    int dl = map_sock_level(level);
    int do_opt = map_sock_opt(level, optname, &iserr);
    int r = setsockopt(fd, dl, do_opt, optval, optlen);
    if (r != 0) sombie_sync_errno_from_darwin();
    return r;
}
int sombie_getsockopt(int fd, int level, int optname, void *optval, unsigned int *optlen) {
    int iserr = 0;
    int dl = map_sock_level(level);
    int do_opt = map_sock_opt(level, optname, &iserr);
    int r = getsockopt(fd, dl, do_opt, optval, optlen);
    if (r != 0) { sombie_sync_errno_from_darwin(); return -1; }
    if (iserr && optval && *optlen >= sizeof(int)) {
        int *e = (int *)optval;
        *e = sombie_darwin_to_bionic_errno(*e);
    }
    return r;
}

int sombie_poll(struct pollfd *fds, unsigned long nfds, int timeout) {
    int r = poll(fds, (nfds_t)nfds, timeout);
    if (r < 0) sombie_sync_errno_from_darwin();
    return r;
}
int sombie_select(int nfds, fd_set *r, fd_set *w, fd_set *e, struct timeval *tv) {
    int rc = select(nfds, r, w, e, tv);
    if (rc < 0) sombie_sync_errno_from_darwin();
    return rc;
}

// Bionic and Darwin both put ai_canonname before ai_addr.
typedef struct sombie_bionic_addrinfo {
    int ai_flags;
    int ai_family;
    int ai_socktype;
    int ai_protocol;
    unsigned int ai_addrlen;
    char *ai_canonname;
    void *ai_addr;
    struct sombie_bionic_addrinfo *ai_next;
} sombie_bionic_addrinfo;

static int translate_ai_flags_to_darwin(int f) {
#if defined(__APPLE__)
    int d = 0;
    if (f & 0x1) d |= AI_PASSIVE;
    if (f & 0x2) d |= AI_CANONNAME;
    if (f & 0x4) d |= AI_NUMERICHOST;
    if (f & 0x8) d |= AI_NUMERICSERV;
    if (f & 0x100) d |= AI_ALL;
    if (f & 0x400) d |= AI_ADDRCONFIG;
    if (f & 0x800) d |= AI_V4MAPPED;
    return d;
#else
    return f;
#endif
}

int sombie_getaddrinfo(const char *node, const char *service, const void *hints, void **res) {
    struct addrinfo dh;
    memset(&dh, 0, sizeof(dh));
    const struct addrinfo *dhp = NULL;
    if (hints) {
        const sombie_bionic_addrinfo *bh = (const sombie_bionic_addrinfo *)hints;
        dh.ai_flags = translate_ai_flags_to_darwin(bh->ai_flags);
        dh.ai_family = bionic_to_host_domain(bh->ai_family);
        dh.ai_socktype = bh->ai_socktype;
        dh.ai_protocol = bh->ai_protocol;
        dhp = &dh;
    }
    struct addrinfo *hres = NULL;
    int rc = getaddrinfo(node, service, dhp, &hres);
    if (rc != 0) {
#if defined(__APPLE__)
        if (rc == EAI_SYSTEM) sombie_sync_errno_from_darwin();
#endif
        sombie_log("[net] getaddrinfo(%s, %s) failed: %d", node ? node : "(null)", service ? service : "(null)", rc);
        return rc;
    }
    sombie_bionic_addrinfo *head = NULL, **tail = &head;
    for (struct addrinfo *ai = hres; ai; ai = ai->ai_next) {
        sombie_bionic_addrinfo *bn = (sombie_bionic_addrinfo *)calloc(1, sizeof(*bn));
        if (!bn) { rc = -10; break; }
        bn->ai_flags = ai->ai_flags;
        bn->ai_family = host_to_bionic_domain(ai->ai_family);
        bn->ai_socktype = ai->ai_socktype;
        bn->ai_protocol = ai->ai_protocol;
        if (ai->ai_addr && ai->ai_addrlen) {
            unsigned char tmp[128];
            unsigned int blen = 0;
            darwin_to_bionic_sockaddr(ai->ai_addr, (unsigned int)ai->ai_addrlen, tmp, &blen, sizeof(tmp));
            bn->ai_addr = malloc(blen);
            if (bn->ai_addr) {
                memcpy(bn->ai_addr, tmp, blen);
                bn->ai_addrlen = blen;
            }
        }
        if (ai->ai_canonname) bn->ai_canonname = strdup(ai->ai_canonname);
        *tail = bn;
        tail = &bn->ai_next;
    }
    freeaddrinfo(hres);
    if (rc != 0) {
        // free partial list
        void *p = head;
        while (p) {
            sombie_bionic_addrinfo *n = ((sombie_bionic_addrinfo *)p)->ai_next;
            free(((sombie_bionic_addrinfo *)p)->ai_addr);
            free(((sombie_bionic_addrinfo *)p)->ai_canonname);
            free(p);
            p = n;
        }
        return rc;
    }
    *res = head;
    {
        static int logged;
        if (logged < 20) {
            logged++;
            sombie_log("[net] getaddrinfo(%s, %s) ok family=%d", node ? node : "(null)",
                       service ? service : "(null)", head ? head->ai_family : -1);
        }
    }
    return 0;
}

void sombie_freeaddrinfo(void *res) {
    sombie_bionic_addrinfo *n = (sombie_bionic_addrinfo *)res;
    while (n) {
        sombie_bionic_addrinfo *next = n->ai_next;
        free(n->ai_addr);
        free(n->ai_canonname);
        free(n);
        n = next;
    }
}

static const char *bionic_gai_strerror(int code) {
    switch (code) {
        case 1: return "Address family for hostname not supported";
        case 2: return "Temporary failure in name resolution";
        case 3: return "Bad value for ai_flags";
        case 4: return "Non-recoverable failure in name resolution";
        case 5: return "ai_family not supported";
        case 6: return "Memory allocation failure";
        case 7: return "No address associated with hostname";
        case 8: return "Name or service not known";
        case 9: return "Servname not supported for ai_socktype";
        case 10: return "ai_socktype not supported";
        case 11: return "System error";
        case 12: return "Bad hints";
        case 13: return "Unknown protocol";
        case 14: return "Argument buffer overflow";
        default: return "Unknown getaddrinfo error";
    }
}
const char *sombie_gai_strerror(int code) { return bionic_gai_strerror(code); }

int sombie_getnameinfo(const void *sa, unsigned int salen, char *host, unsigned int hostlen,
                       char *serv, unsigned int servlen, int flags) {
    unsigned char tmp[128]; unsigned int tlen = 0;
    bionic_to_darwin_sockaddr(sa, salen, tmp, &tlen);
    int r = getnameinfo((const struct sockaddr *)tmp, tlen, host, (socklen_t)hostlen,
                        serv, (socklen_t)servlen, flags);
#if defined(__APPLE__)
    if (r == EAI_SYSTEM) sombie_sync_errno_from_darwin();
#endif
    return r;
}

int sombie_inet_pton(int af, const char *src, void *dst) {
    return inet_pton(bionic_to_host_domain(af), src, dst);
}
const char *sombie_inet_ntop(int af, const void *src, char *dst, unsigned int size) {
    return inet_ntop(bionic_to_host_domain(af), src, dst, size);
}

// msghdr on bionic has size_t msg_iovlen/msg_controllen; Darwin uses int/socklen_t.
typedef struct {
    void *msg_name;
    unsigned int msg_namelen;
    void *msg_iov;
    size_t msg_iovlen;
    void *msg_control;
    size_t msg_controllen;
    int msg_flags;
} sombie_bionic_msghdr;

ssize_t sombie_sendmsg(int fd, const void *message, int flags) {
    const sombie_bionic_msghdr *bm = (const sombie_bionic_msghdr *)message;
    struct msghdr dm;
    memset(&dm, 0, sizeof(dm));
    unsigned char name[128]; unsigned int nlen = 0;
    if (bm->msg_name && bm->msg_namelen) {
        bionic_to_darwin_sockaddr(bm->msg_name, bm->msg_namelen, name, &nlen);
        dm.msg_name = name;
        dm.msg_namelen = (socklen_t)nlen;
    }
    dm.msg_iov = (struct iovec *)bm->msg_iov;
    dm.msg_iovlen = (int)bm->msg_iovlen;
    dm.msg_control = bm->msg_control;
    dm.msg_controllen = (socklen_t)bm->msg_controllen;
    dm.msg_flags = bm->msg_flags;
    ssize_t r = sendmsg(fd, &dm, bionic_to_darwin_msgflags(flags));
    if (r < 0) sombie_sync_errno_from_darwin();
    return r;
}

ssize_t sombie_recvmsg(int fd, void *message, int flags) {
    sombie_bionic_msghdr *bm = (sombie_bionic_msghdr *)message;
    struct msghdr dm;
    memset(&dm, 0, sizeof(dm));
    unsigned char name[128];
    dm.msg_name = bm->msg_name ? name : NULL;
    dm.msg_namelen = sizeof(name);
    dm.msg_iov = (struct iovec *)bm->msg_iov;
    dm.msg_iovlen = (int)bm->msg_iovlen;
    dm.msg_control = bm->msg_control;
    dm.msg_controllen = (socklen_t)bm->msg_controllen;
    dm.msg_flags = bm->msg_flags;
    ssize_t r = recvmsg(fd, &dm, bionic_to_darwin_msgflags(flags));
    if (r < 0) { sombie_sync_errno_from_darwin(); return -1; }
    if (bm->msg_name && dm.msg_namelen) {
        unsigned int blen = 0;
        unsigned char tmp[128];
        darwin_to_bionic_sockaddr(name, (unsigned int)dm.msg_namelen, tmp, &blen,
                                  bm->msg_namelen < sizeof(tmp) ? bm->msg_namelen : sizeof(tmp));
        unsigned int n = blen < bm->msg_namelen ? blen : bm->msg_namelen;
        memcpy(bm->msg_name, tmp, n);
        bm->msg_namelen = blen;
    }
    bm->msg_flags = dm.msg_flags;
    bm->msg_controllen = dm.msg_controllen;
    return r;
}

#define NWSYM(ext, impl) { ext, (void *)(impl) }
typedef struct { const char *name; void *ptr; } net_sym;
static const net_sym g_net_syms[] = {
    NWSYM("socket", sombie_socket),
    NWSYM("bind", sombie_bind),
    NWSYM("connect", sombie_connect),
    NWSYM("accept", sombie_accept),
    NWSYM("listen", sombie_listen),
    NWSYM("getsockname", sombie_getsockname),
    NWSYM("sendto", sombie_sendto),
    NWSYM("recvfrom", sombie_recvfrom),
    NWSYM("shutdown", sombie_shutdown),
    NWSYM("setsockopt", sombie_setsockopt),
    NWSYM("getsockopt", sombie_getsockopt),
    NWSYM("poll", sombie_poll),
    NWSYM("select", sombie_select),
    NWSYM("getaddrinfo", sombie_getaddrinfo),
    NWSYM("freeaddrinfo", sombie_freeaddrinfo),
    NWSYM("gai_strerror", sombie_gai_strerror),
    NWSYM("getnameinfo", sombie_getnameinfo),
    NWSYM("inet_pton", sombie_inet_pton),
    NWSYM("inet_ntop", sombie_inet_ntop),
    NWSYM("sendmsg", sombie_sendmsg),
    NWSYM("recvmsg", sombie_recvmsg),
};

void *sombie_net_lookup(const char *name) {
    if (!name) return NULL;
    for (size_t i = 0; i < SOMBIE_ARRAY_LEN(g_net_syms); i++)
        if (strcmp(g_net_syms[i].name, name) == 0) return g_net_syms[i].ptr;
    return NULL;
}
