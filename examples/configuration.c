/*
 * Example: layered configuration - defaults, then a file, then environment
 * variables (MYAPP_SERVER__PORT=9000 overrides server.port).
 *
 * Run from the examples directory so that app.ini is found.
 */
#include <novadev/novadev.h>

#include <stdio.h>

static bool print_entry(void *user_data, const char *key, const char *value)
{
    (void)user_data;
    printf("  %-20s = %s\n", key, value);
    return true;
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "app.ini";
    nova_config *cfg = NULL;
    nova_config_parse_error where = {0, 0};
    nova_status st;
    size_t from_env = 0;
    int64_t port;
    bool verbose;

    if (nova_config_create(&cfg, NULL) != NOVA_OK) {
        nova_error_print(stderr, NOVA_ERROR_FORMAT_ALL);
        return 1;
    }

    /* 1. Defaults. */
    if (nova_config_set(cfg, "server.host", "127.0.0.1") != NOVA_OK ||
        nova_config_set_int(cfg, "server.port", 8080) != NOVA_OK ||
        nova_config_set_bool(cfg, "log.verbose", false) != NOVA_OK) {
        nova_error_print(stderr, NOVA_ERROR_FORMAT_ALL);
        nova_config_destroy(cfg);
        return 1;
    }

    /* 2. File (optional). */
    st = nova_config_load_file(cfg, path, &where);
    if (st == NOVA_ERR_NOT_FOUND) {
        printf("(no %s; using defaults)\n", path);
    } else if (st != NOVA_OK) {
        fprintf(stderr, "config error at %zu:%zu: %s\n", where.line, where.column, nova_error_last_message());
        nova_config_destroy(cfg);
        return 1;
    }

    /* 3. Environment overrides. */
    if (nova_config_load_env(cfg, "MYAPP_", &from_env) != NOVA_OK) {
        nova_error_print(stderr, NOVA_ERROR_FORMAT_ALL);
        nova_config_destroy(cfg);
        return 1;
    }

    /* Typed access with strict validation. */
    if (nova_config_get_int(cfg, "server.port", &port) != NOVA_OK || port < 1 || port > 65535) {
        fprintf(stderr, "server.port must be an integer in 1..65535\n");
        nova_config_destroy(cfg);
        return 1;
    }
    verbose = nova_config_get_bool_or(cfg, "log.verbose", false);

    printf("effective configuration (%zu value(s) from the environment):\n", from_env);
    nova_config_foreach(cfg, print_entry, NULL);
    printf("server will listen on %s:%lld (verbose=%s)\n", nova_config_get_string_or(cfg, "server.host", "?"),
           (long long)port, verbose ? "yes" : "no");

    nova_config_destroy(cfg);
    return 0;
}
