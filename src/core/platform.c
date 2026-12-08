/*
 * libNovaDev - runtime platform information.
 *
 * SPDX-License-Identifier: MIT
 */
#include "../internal/nova_internal.h"

#if defined(NOVA_OS_POSIX)
#  include <unistd.h>
#endif

static uint32_t nova_platform_cpu_count(void)
{
#if defined(NOVA_OS_WINDOWS)
    DWORD n = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    return n > 0 ? (uint32_t)n : 1u;
#elif defined(_SC_NPROCESSORS_ONLN)
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    return n > 0 ? (uint32_t)n : 1u;
#else
    return 1u;
#endif
}

static size_t nova_platform_page_size(void)
{
#if defined(NOVA_OS_WINDOWS)
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    return si.dwPageSize > 0 ? (size_t)si.dwPageSize : 4096u;
#elif defined(_SC_PAGESIZE)
    long n = sysconf(_SC_PAGESIZE);
    return n > 0 ? (size_t)n : 4096u;
#else
    return 4096u;
#endif
}

nova_status nova_platform_query(nova_platform_info *out)
{
    uint32_t features = NOVA_FEATURE_THREADS;
    if (out == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "out must not be NULL");
    }
    if (nova_stacktrace_supported()) {
        features |= NOVA_FEATURE_STACKTRACE;
    }
#if !defined(NDEBUG)
    features |= NOVA_FEATURE_DEBUG;
#endif
    out->os_name = NOVA_OS_NAME;
    out->arch_name = NOVA_ARCH_NAME;
    out->compiler_name = NOVA_COMPILER_NAME;
    out->compiler_version = (uint32_t)NOVA_COMPILER_VERSION;
    out->pointer_bits = NOVA_POINTER_BITS;
#if defined(NOVA_LITTLE_ENDIAN)
    out->little_endian = true;
#else
    out->little_endian = false;
#endif
    out->cpu_count = nova_platform_cpu_count();
    out->page_size = nova_platform_page_size();
    out->features = features;
    return NOVA_OK;
}
