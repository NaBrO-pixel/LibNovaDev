#include <novadev/novadev.h>

#include <stdio.h>

/* Uses one function from every installed module so that the install test
 * proves each module's symbols are exported and linkable. */
static int use_optional_modules(void)
{
    int failures = 0;
#if defined(NOVA_HAVE_MODULE_MEMORY)
    {
        nova_arena *arena = NULL;
        if (nova_arena_create(&arena, 0, NULL) != NOVA_OK || nova_arena_strdup(arena, "x") == NULL) failures++;
        nova_arena_destroy(arena);
    }
#endif
#if defined(NOVA_HAVE_MODULE_STRINGS)
    {
        nova_string s = NOVA_STRING_INIT;
        if (nova_string_appendf(&s, "%d", 42) != NOVA_OK || s.length != 2) failures++;
        nova_string_deinit(&s);
    }
#endif
#if defined(NOVA_HAVE_MODULE_COLLECTIONS)
    {
        nova_array a;
        int v = 7;
        if (nova_array_init(&a, sizeof(int), NULL) != NOVA_OK || nova_array_push(&a, &v) != NOVA_OK) failures++;
        nova_array_deinit(&a);
    }
#endif
    return failures;
}

int main(void)
{
    nova_config *cfg = NULL;
    if (!nova_version_compatible(NOVA_VERSION)) {
        fprintf(stderr, "incompatible library version %s\n", nova_version_string());
        return 1;
    }
    if (nova_config_create(&cfg, NULL) != NOVA_OK || nova_config_set(cfg, "hello", "world") != NOVA_OK ||
        use_optional_modules() != 0) {
        nova_error_print(stderr, NOVA_ERROR_FORMAT_ALL);
        return 1;
    }
    printf("consumer ok: libNovaDev %s, hello=%s\n", nova_version_string(),
           nova_config_get_string_or(cfg, "hello", "?"));
    nova_config_destroy(cfg);
    return 0;
}
