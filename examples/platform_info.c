/*
 * Example: query version, platform and build information.
 */
#include <novadev/novadev.h>

#include <stdio.h>

int main(void)
{
    nova_platform_info info;

    if (!nova_version_compatible(NOVA_VERSION)) {
        fprintf(stderr, "libNovaDev %s is not compatible with headers %s\n", nova_version_string(),
                NOVA_VERSION_STRING);
        return 1;
    }
    if (nova_platform_query(&info) != NOVA_OK) {
        nova_error_print(stderr, NOVA_ERROR_FORMAT_ALL);
        return 1;
    }
    printf("libNovaDev %s\n", nova_version_string());
    printf("  os          : %s\n", info.os_name);
    printf("  arch        : %s (%u-bit, %s-endian)\n", info.arch_name, (unsigned)info.pointer_bits,
           info.little_endian ? "little" : "big");
    printf("  compiler    : %s %u.%u.%u\n", info.compiler_name, (unsigned)(info.compiler_version / 10000),
           (unsigned)(info.compiler_version / 100 % 100), (unsigned)(info.compiler_version % 100));
    printf("  cpus        : %u\n", (unsigned)info.cpu_count);
    printf("  page size   : %zu\n", info.page_size);
    printf("  stacktraces : %s\n", (info.features & NOVA_FEATURE_STACKTRACE) ? "yes" : "no");
    printf("  debug build : %s\n", (info.features & NOVA_FEATURE_DEBUG) ? "yes" : "no");
    return 0;
}
