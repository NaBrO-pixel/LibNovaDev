/*
 * Phase 1 micro-benchmarks: cost of error recording/propagation, allocator
 * dispatch overhead versus raw malloc, and configuration lookups.
 */
#include "nova_bench.h"

#include <novadev/novadev.h>

#include <string.h>

static nova_status leaf(int fail)
{
    if (fail) {
        return NOVA_ERROR(NOVA_ERR_NOT_FOUND, "item %d not found", fail);
    }
    return NOVA_OK;
}

static nova_status mid(int fail)
{
    NOVA_TRY(leaf(fail));
    return NOVA_OK;
}

static nova_status top(int fail)
{
    NOVA_TRY_CTX(mid(fail), "loading %s", "thing");
    return NOVA_OK;
}

int main(void)
{
    enum { N = 1000000 };
    nova_config *cfg = NULL;
    char key[32];
    int i;

    printf("libNovaDev %s core benchmarks\n", nova_version_string());

    NB_RUN("status: success path through 3 frames", N, nb_sink += (uintptr_t)top(0));
    NB_RUN("error: raise + 2 trace frames + context", N, nb_sink += (uintptr_t)top(1));
    NB_RUN("error: raise with constant message", N,
           nb_sink += (uintptr_t)NOVA_ERROR(NOVA_ERR_IO, NULL));
    if (nova_stacktrace_supported()) {
        (void)nova_error_set_stack_capture(true);
        NB_RUN("error: raise with stack capture", N / 10, nb_sink += (uintptr_t)top(1));
        (void)nova_error_set_stack_capture(false);
    }

    NB_RUN("malloc+free 64 B (libc, baseline)", N, {
        void *p = malloc(64);
        nb_sink += (uintptr_t)p;
        free(p);
    });
    NB_RUN("nova_allocator_alloc+free 64 B (system)", N, {
        void *p = nova_allocator_alloc(NULL, 64, 0);
        nb_sink += (uintptr_t)p;
        nova_allocator_free(NULL, p, 64, 0);
    });
    NB_RUN("nova_allocator_alloc+free 64 B, align 64", N, {
        void *p = nova_allocator_alloc(NULL, 64, 64);
        nb_sink += (uintptr_t)p;
        nova_allocator_free(NULL, p, 64, 64);
    });

    if (nova_config_create(&cfg, NULL) != NOVA_OK) {
        nova_error_print(stderr, NOVA_ERROR_FORMAT_ALL);
        return 1;
    }
    for (i = 0; i < 1000; i++) {
        snprintf(key, sizeof key, "section%d.key%d", i % 10, i);
        if (nova_config_set_int(cfg, key, i) != NOVA_OK) {
            nova_error_print(stderr, NOVA_ERROR_FORMAT_ALL);
            return 1;
        }
    }
    NB_RUN("config: get_string hit (1000 keys)", N,
           nb_sink += (uintptr_t)nova_config_get_string_or(cfg, "section7.key777", NULL));
    NB_RUN("config: get_int hit (1000 keys)", N,
           nb_sink += (uintptr_t)nova_config_get_int_or(cfg, "section3.key503", 0));
    NB_RUN("config: lookup miss (1000 keys)", N,
           nb_sink += (uintptr_t)nova_config_has(cfg, "section3.missing"));
    NB_RUN("config: set existing key (replace value)", N / 4,
           nb_sink += (uintptr_t)nova_config_set(cfg, "section1.key1", "value"));
    nova_config_destroy(cfg);
    return 0;
}
