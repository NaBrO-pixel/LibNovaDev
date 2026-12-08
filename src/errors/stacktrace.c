/*
 * libNovaDev - native stack-trace capture and symbolisation.
 *
 * Backends:
 *   - Windows: RtlCaptureStackBackTrace + module-relative addresses.
 *   - POSIX with <execinfo.h> (glibc, macOS, FreeBSD, NetBSD, OpenBSD with
 *     libexecinfo): backtrace() + dladdr().
 *   - otherwise: unsupported (capture returns 0).
 *
 * The build system defines NOVA_HAVE_EXECINFO / NOVA_HAVE_DLADDR after
 * probing, and NOVA_DISABLE_STACKTRACE to compile the feature out.
 *
 * SPDX-License-Identifier: MIT
 */
#include "../internal/nova_internal.h"

#include <stdlib.h>
#include <string.h>

#if defined(NOVA_DISABLE_STACKTRACE)
#  undef NOVA_HAVE_EXECINFO
#  undef NOVA_HAVE_DLADDR
#  define NOVA_STACKTRACE_BACKEND 0
#elif defined(NOVA_OS_WINDOWS)
#  define NOVA_STACKTRACE_BACKEND 1
#elif defined(NOVA_HAVE_EXECINFO)
#  include <execinfo.h>
#  define NOVA_STACKTRACE_BACKEND 2
#else
#  define NOVA_STACKTRACE_BACKEND 0
#endif

#if defined(NOVA_HAVE_DLADDR) && !defined(NOVA_OS_WINDOWS)
#  include <dlfcn.h>
#endif

bool nova_stacktrace_supported(void)
{
    return NOVA_STACKTRACE_BACKEND != 0;
}

#if defined(NOVA_COMPILER_GNUC_COMPATIBLE)
/* Keep this function out of callers so that `skip` counts frames reliably. */
__attribute__((noinline))
#elif defined(_MSC_VER)
__declspec(noinline)
#endif
size_t nova_stacktrace_capture(void **frames, size_t max, size_t skip)
{
    if (frames == NULL || max == 0) {
        return 0;
    }
#if NOVA_STACKTRACE_BACKEND == 1
    {
        /* RtlCaptureStackBackTrace limits FramesToSkip + FramesToCapture to < 63 on old systems. */
        size_t total = 0;
        DWORD to_skip = (DWORD)NOVA_MIN(skip + 1, (size_t)62);
        DWORD want = (DWORD)NOVA_MIN(max, (size_t)(62 - to_skip));
        if (want > 0) {
            total = RtlCaptureStackBackTrace(to_skip, want, frames, NULL);
        }
        return total;
    }
#elif NOVA_STACKTRACE_BACKEND == 2
    {
        void *buf[128];
        int got;
        size_t n, first = skip + 1; /* +1: this function */
        /* glibc/macOS declare backtrace(void **, int); FreeBSD/NetBSD use
         * size_t for both. A literal and an explicit cast suit both. */
        got = (int)backtrace(buf, 128);
        if (got <= 0 || (size_t)got <= first) {
            return 0;
        }
        n = NOVA_MIN((size_t)got - first, max);
        memcpy(frames, buf + first, n * sizeof(void *));
        return n;
    }
#else
    NOVA_UNUSED(skip);
    return 0;
#endif
}

#if defined(NOVA_OS_WINDOWS) || defined(NOVA_HAVE_DLADDR)
static const char *nova_path_basename(const char *p)
{
    const char *b = p;
    for (; *p != '\0'; p++) {
        if (*p == '/' || *p == '\\') {
            b = p + 1;
        }
    }
    return b;
}
#endif

static nova_status nova_stacktrace_result(int n, size_t size)
{
    if (n < 0) {
        return NOVA_ERR_UNKNOWN;
    }
    return (size_t)n >= size ? NOVA_ERR_BUFFER_TOO_SMALL : NOVA_OK;
}

nova_status nova_stacktrace_describe(const void *address, char *buf, size_t size)
{
    if (buf == NULL || size == 0) {
        return NOVA_ERR_INVALID_ARGUMENT;
    }
#if defined(NOVA_OS_WINDOWS)
    {
        HMODULE module = NULL;
        wchar_t wpath[MAX_PATH];
        DWORD len;
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               (LPCWSTR)address, &module) &&
            (len = GetModuleFileNameW(module, wpath, (DWORD)NOVA_ARRAY_SIZE(wpath))) > 0 &&
            len < NOVA_ARRAY_SIZE(wpath)) {
            size_t ulen = 0;
            char *u = nova__wide_to_utf8(wpath, (int)len, &ulen);
            uintptr_t off = (uintptr_t)address - (uintptr_t)module;
            int n;
            if (u != NULL) {
                n = snprintf(buf, size, "%s+0x%llx", nova_path_basename(u), (unsigned long long)off);
                free(u);
                return nova_stacktrace_result(n, size);
            }
        }
    }
#elif defined(NOVA_HAVE_DLADDR)
    {
        Dl_info info;
        memset(&info, 0, sizeof(info));
        if (dladdr(address, &info) != 0) {
            const char *module = info.dli_fname != NULL ? nova_path_basename(info.dli_fname) : "?";
            int n;
            if (info.dli_sname != NULL && info.dli_saddr != NULL) {
                n = snprintf(buf, size, "%s+0x%llx (%s)", info.dli_sname,
                             (unsigned long long)((uintptr_t)address - (uintptr_t)info.dli_saddr), module);
            } else {
                n = snprintf(buf, size, "%p (%s+0x%llx)", (void *)(uintptr_t)address, module,
                             (unsigned long long)((uintptr_t)address - (uintptr_t)info.dli_fbase));
            }
            return nova_stacktrace_result(n, size);
        }
    }
#endif
    {
        int n = snprintf(buf, size, "%p", (void *)(uintptr_t)address);
        nova_status st = nova_stacktrace_result(n, size);
        return st == NOVA_OK ? NOVA_ERR_NOT_FOUND : st;
    }
}
