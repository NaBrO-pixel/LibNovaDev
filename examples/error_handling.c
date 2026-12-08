/*
 * Example: raising, propagating and reporting errors with libNovaDev.
 *
 * Build: cc error_handling.c $(pkg-config --cflags --libs novadev)
 */
#include <novadev/novadev.h>

#include <stdio.h>

/* A low-level function raises an error with a descriptive message. */
static nova_status parse_port(const char *text, int *out)
{
    int value = 0;
    const char *p;
    NOVA_CHECK_ARG(text != NULL && out != NULL);
    if (*text == '\0') {
        return NOVA_ERROR(NOVA_ERR_PARSE, "empty port number");
    }
    for (p = text; *p != '\0'; p++) {
        if (*p < '0' || *p > '9') {
            return NOVA_ERROR(NOVA_ERR_PARSE, "invalid character '%c' in port '%s'", *p, text);
        }
        value = value * 10 + (*p - '0');
        if (value > 65535) {
            return NOVA_ERROR(NOVA_ERR_OUT_OF_RANGE, "port '%s' exceeds 65535", text);
        }
    }
    *out = value;
    return NOVA_OK;
}

/* Intermediate layers add context while propagating. */
static nova_status load_endpoint(const char *host, const char *port, int *out_port)
{
    NOVA_TRY_CTX(parse_port(port, out_port), "endpoint %s", host);
    return NOVA_OK;
}

static nova_status start_server(void)
{
    int port = 0;
    NOVA_TRY(load_endpoint("api.example.com", "80a0", &port));
    printf("listening on %d\n", port);
    return NOVA_OK;
}

int main(void)
{
    nova_status st;

    /* Stack traces are opt-in per thread (or via NOVA_STACKTRACE=1). */
    if (nova_stacktrace_supported()) {
        (void)nova_error_set_stack_capture(true);
    }

    st = start_server();
    if (st != NOVA_OK) {
        /* Short form for users ... */
        fprintf(stderr, "error: %s\n", nova_error_last_message());
        /* ... and the full diagnostic for developers. */
        nova_error_print(stderr, NOVA_ERROR_FORMAT_LOCATION | NOVA_ERROR_FORMAT_TRACE);
        if (st == NOVA_ERR_PARSE) {
            printf("example finished: the parse error above was expected\n");
            return 0;
        }
        return 1;
    }
    return 0;
}
