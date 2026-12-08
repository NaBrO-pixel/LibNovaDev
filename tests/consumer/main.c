#include <novadev/novadev.h>

#include <stdio.h>

int main(void)
{
    nova_config *cfg = NULL;
    if (!nova_version_compatible(NOVA_VERSION)) {
        fprintf(stderr, "incompatible library version %s\n", nova_version_string());
        return 1;
    }
    if (nova_config_create(&cfg, NULL) != NOVA_OK || nova_config_set(cfg, "hello", "world") != NOVA_OK) {
        nova_error_print(stderr, NOVA_ERROR_FORMAT_ALL);
        return 1;
    }
    printf("consumer ok: libNovaDev %s, hello=%s\n", nova_version_string(),
           nova_config_get_string_or(cfg, "hello", "?"));
    nova_config_destroy(cfg);
    return 0;
}
