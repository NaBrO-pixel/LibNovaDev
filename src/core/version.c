/*
 * libNovaDev - version information.
 *
 * SPDX-License-Identifier: MIT
 */
#include "../internal/nova_internal.h"

uint32_t nova_version(void)
{
    return NOVA_VERSION;
}

const char *nova_version_string(void)
{
    return NOVA_VERSION_STRING;
}

bool nova_version_compatible(uint32_t header_version)
{
    uint32_t h_major = (header_version >> 24) & 0xFFu;
    uint32_t h_minor = (header_version >> 16) & 0xFFu;
    uint32_t h_patch = header_version & 0xFFFFu;

    if (h_major != NOVA_VERSION_MAJOR) {
        return false;
    }
#if NOVA_VERSION_MAJOR == 0
    /* Pre-1.0: every minor release may break the ABI. */
    return h_minor == NOVA_VERSION_MINOR && NOVA_VERSION_PATCH >= h_patch;
#else
    if (NOVA_VERSION_MINOR != h_minor) {
        return NOVA_VERSION_MINOR > h_minor;
    }
    return NOVA_VERSION_PATCH >= h_patch;
#endif
}
