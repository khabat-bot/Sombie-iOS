#define _GNU_SOURCE
#include "sombie_internal.h"
#include <unistd.h>
#include <sys/types.h>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#if !TARGET_OS_SIMULATOR
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <mach/mach.h>
#include <mach/vm_map.h>
// libSystem's csops; the header is not available on every iOS SDK.
extern int csops(int pid, unsigned int ops, void *useraddr, size_t usersize);
#define SOMBIE_CS_OPS_STATUS 0u
#define SOMBIE_CS_DEBUGGED 0x00000004
#endif
#endif

static int g_txm_checked;
static int g_txm_present;
static int g_jit26_active;
static int g_jit26_detached;

int sombie_jit26_txm_present(void) {
#if defined(__APPLE__) && !TARGET_OS_SIMULATOR
    if (g_txm_checked) return g_txm_present;
    g_txm_checked = 1;
    io_registry_entry_t memory_map = IORegistryEntryFromPath(0, "IODeviceTree:/chosen/memory-map");
    if (memory_map == IO_OBJECT_NULL) {
        sombie_log("[jit26] chosen/memory-map entry not found");
        return 0;
    }
    CFTypeRef keys = IORegistryEntryCreateCFProperty(memory_map, CFSTR("IORegistryEntryPropertyKeys"), kCFAllocatorDefault, 0);
    IOObjectRelease(memory_map);
    if (!keys) {
        sombie_log("[jit26] chosen/memory-map keys missing");
        return 0;
    }
    if (CFGetTypeID(keys) == CFArrayGetTypeID()) {
        CFArrayRef array = (CFArrayRef)keys;
        CFIndex count = CFArrayGetCount(array);
        for (CFIndex i = 0; i < count; i++) {
            CFStringRef key = (CFStringRef)CFArrayGetValueAtIndex(array, i);
            if (key && CFGetTypeID(key) == CFStringGetTypeID() &&
                CFStringCompare(key, CFSTR("TXM"), 0) == kCFCompareEqualTo) {
                g_txm_present = 1;
                break;
            }
        }
    }
    CFRelease(keys);
    sombie_log("[jit26] TXM present=%d", g_txm_present);
    return g_txm_present;
#else
    return 0;
#endif
}

static int jit26_debugged(void) {
#if defined(__APPLE__) && !TARGET_OS_SIMULATOR
    int flags = 0;
    if (csops(getpid(), SOMBIE_CS_OPS_STATUS, &flags, sizeof(flags)) != 0) return 0;
    return (flags & SOMBIE_CS_DEBUGGED) != 0;
#else
    return 1;
#endif
}

#if defined(__aarch64__)
// JIT26PrepareRegion: x0 = address, x1 = length. The universal.js script
// prepares the pages through the debug connection and returns the address.
__attribute__((naked, noinline))
static void *jit26_prepare_region(void *addr, size_t len) {
    __asm__ volatile(
        "mov x16, #1\n"
        "brk #0xf00d\n"
        "ret\n");
}

__attribute__((naked, noinline))
static void jit26_detach_call(void) {
    __asm__ volatile(
        "mov x16, #0\n"
        "brk #0xf00d\n"
        "ret\n");
}
#else
static void *jit26_prepare_region(void *addr, size_t len) { (void)len; return addr; }
static void jit26_detach_call(void) {}
#endif

int sombie_jit26_begin(void) {
    if (!sombie_jit26_txm_present()) return 1;
    if (g_jit26_active) return 1;
    int attached = 0;
    for (int i = 0; i < 80; i++) { // up to 4 seconds
        if (jit26_debugged()) { attached = 1; break; }
        usleep(50000);
    }
    if (!attached) {
        sombie_log("[jit26] TXM present, but no debugger is attached; select the universal.js JIT script");
        return 0;
    }
    g_jit26_active = 1;
    g_jit26_detached = 0;
    sombie_log("[jit26] debugger attached; using the universal JIT script protocol");
    return 1;
}

int sombie_jit26_is_active(void) {
    return g_jit26_active && !g_jit26_detached;
}

void *sombie_jit26_alloc_dual(size_t len, void **out_rw) {
    if (out_rw) *out_rw = NULL;
    if (!sombie_jit26_is_active() || len == 0) return NULL;
    void *rx = jit26_prepare_region(NULL, len);
    if (!rx) {
        sombie_log("[jit26] fresh allocation failed (len %zu)", len);
        return NULL;
    }
#if defined(__APPLE__) && !TARGET_OS_SIMULATOR
    vm_address_t rw = 0;
    vm_prot_t cur = VM_PROT_NONE, max = VM_PROT_NONE;
    kern_return_t kr = vm_remap(mach_task_self(), &rw, (vm_size_t)len, 0, VM_FLAGS_ANYWHERE,
                                mach_task_self(), (vm_address_t)rx, FALSE, &cur, &max, VM_INHERIT_NONE);
    if (kr != KERN_SUCCESS) {
        sombie_log("[jit26] vm_remap(%zu) failed: %d", len, (int)kr);
        return NULL;
    }
    kr = vm_protect(mach_task_self(), rw, (vm_size_t)len, FALSE, VM_PROT_READ | VM_PROT_WRITE);
    if (kr != KERN_SUCCESS) {
        sombie_log("[jit26] vm_protect(RW) failed: %d", (int)kr);
        vm_deallocate(mach_task_self(), rw, (vm_size_t)len);
        return NULL;
    }
    if (out_rw) *out_rw = (void *)rw;
    sombie_log("[jit26] allocated rx=%p rw=%p len=%zu", rx, (void *)rw, len);
    return rx;
#else
    if (out_rw) *out_rw = rx;
    return rx;
#endif
}

void sombie_jit26_free_dual(void *rx, void *rw, size_t len) {
#if defined(__APPLE__) && !TARGET_OS_SIMULATOR
    if (rx && rw && rx != rw) {
        vm_deallocate(mach_task_self(), (vm_address_t)rw, (vm_size_t)len);
        vm_deallocate(mach_task_self(), (vm_address_t)rx, (vm_size_t)len);
    }
#else
    (void)rx; (void)rw; (void)len;
#endif
}

void *sombie_jit26_prepare(void *addr, size_t len) {
    if (!g_jit26_active || g_jit26_detached || !addr || len == 0) return addr;
    void *returned = jit26_prepare_region(addr, len);
    if (returned && returned != addr) {
        sombie_log("[jit26] prepare %p len %zu returned %p", addr, len, returned);
    } else {
        sombie_log("[jit26] prepared %p len %zu", addr, len);
    }
    return addr;
}

void sombie_jit26_detach(void) {
    if (!g_jit26_active || g_jit26_detached) return;
    g_jit26_active = 0;
    g_jit26_detached = 1;
    jit26_detach_call();
    sombie_log("[jit26] detached from the JIT script");
}
