/*
 * Phase 2 string benchmarks. Matching C++ standard library workloads are in
 * bench_cxx_baseline.cpp (same labels, "std::" prefix).
 */
#include "nova_bench.h"

#include <novadev/novadev.h>

#include <string.h>

enum { APPENDS = 1000000, TEXT = 1 << 20 };
static char text[TEXT];

int main(void)
{
    nova_string s = NOVA_STRING_INIT;
    size_t i;
    nova_strview hay, needle = nova_sv_n("needle in haystack", 18);

    printf("libNovaDev %s string benchmarks\n", nova_version_string());

    NB_RUN_BULK("append 3 bytes x 1M (nova_string)", APPENDS, {
        nova_string_clear(&s);
        nova_string_deinit(&s);
        for (i = 0; i < APPENDS; i++) nb_sink += (uintptr_t)nova_string_append(&s, nova_sv_n("abc", 3));
        nb_sink += s.length;
    });
    NB_RUN_BULK("appendf(\"%d,\") x 1M (nova_string)", APPENDS, {
        nova_string_deinit(&s);
        for (i = 0; i < APPENDS; i++) nb_sink += (uintptr_t)nova_string_appendf(&s, "%d,", (int)i);
        nb_sink += s.length;
    });
    nova_string_deinit(&s);

    for (i = 0; i < TEXT; i++) text[i] = (char)('a' + (char)(i % 23));
    memcpy(text + TEXT - 18, "needle in haystack", 18);
    hay = nova_sv_n(text, TEXT);
    NB_RUN_BULK("find 18-byte needle at end of 1 MiB (per byte)", TEXT,
                nb_sink += nova_sv_find(hay, needle, 0));
    NB_RUN_BULK("utf8 validate 1 MiB ASCII (per byte)", TEXT, nb_sink += nova_utf8_valid(text, TEXT));
    for (i = 0; i + 3 <= TEXT; i += 3) memcpy(text + i, "\xE2\x82\xAC", 3);
    NB_RUN_BULK("utf8 validate 1 MiB 3-byte sequences (per byte)", TEXT - TEXT % 3,
                nb_sink += nova_utf8_valid(text, TEXT - TEXT % 3));
    NB_RUN("parse int64 \"-1234567890\"", APPENDS, {
        int64_t v = 0;
        nb_sink += (uintptr_t)nova_sv_parse_int64(nova_sv_n("-1234567890", 11), &v);
        nb_sink += (uintptr_t)v;
    });
    return 0;
}
