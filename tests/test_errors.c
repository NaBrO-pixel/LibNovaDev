/*
 * Tests: errors.h - error records, propagation, formatting, stack traces,
 * thread isolation and OS error preservation.
 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#  define _POSIX_C_SOURCE 200809L /* setenv, unsetenv, pthreads under -std=c11 */
#endif
#include "nova_test.h"

#include <errno.h>

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#else
#  include <pthread.h>
#endif

NOVA_TEST(initial_state_and_clear)
{
    const nova_error_info *e;
    nova_error_clear();
    e = nova_error_last();
    NT_REQUIRE(e != NULL);
    NT_CHECK_INT(e->status, NOVA_OK);
    NT_CHECK_STR(e->message, "");
    NT_CHECK_INT(e->trace_count, 0);
    NT_CHECK_INT(e->stack_depth, 0);
    NT_CHECK_INT(nova_error_last_status(), NOVA_OK);
    NT_CHECK_STR(nova_error_last_message(), "");
    {
        char buf[64];
        size_t n = nova_error_format(buf, sizeof buf, NOVA_ERROR_FORMAT_ALL);
        NT_CHECK_STR(buf, "NOVA_OK: no error");
        NT_CHECK_INT(n, strlen("NOVA_OK: no error"));
    }
}

static nova_status nt_inner(int x)
{
    if (x < 0) {
        return NOVA_ERROR(NOVA_ERR_OUT_OF_RANGE, "x must be >= 0, got %d", x);
    }
    return NOVA_OK;
}

static nova_status nt_middle(int x)
{
    NOVA_TRY(nt_inner(x));
    return NOVA_OK;
}

static nova_status nt_outer(int x)
{
    NOVA_TRY_CTX(nt_middle(x), "processing item %d", 7);
    return NOVA_OK;
}

NOVA_TEST(raise_and_inspect)
{
    const nova_error_info *e;
    int line_before = __LINE__;
    nova_status st = NOVA_ERROR(NOVA_ERR_PARSE, "bad token '%c' at %d", '@', 12);
    NT_CHECK_INT(st, NOVA_ERR_PARSE);
    e = nova_error_last();
    NT_CHECK_INT(e->status, NOVA_ERR_PARSE);
    NT_CHECK_STR(e->message, "bad token '@' at 12");
    NT_CHECK(!e->message_truncated);
    NT_CHECK(e->origin.file != NULL && strstr(e->origin.file, "test_errors.c") != NULL);
    NT_CHECK_INT(e->origin.line, line_before + 1);
    NT_CHECK_STR(e->origin.function, "nt_test_raise_and_inspect");
    NT_CHECK_INT(e->sys_code, 0);

    /* NULL format uses the status description. */
    NT_CHECK_INT(NOVA_ERROR(NOVA_ERR_TIMEOUT, NULL), NOVA_ERR_TIMEOUT);
    NT_CHECK_STR(nova_error_last_message(), "operation timed out");

    /* Raising NOVA_OK clears. */
    NT_CHECK_INT(NOVA_ERROR(NOVA_OK, "ignored"), NOVA_OK);
    NT_CHECK_INT(nova_error_last_status(), NOVA_OK);
    NT_CHECK_STR(nova_error_last_message(), "");
}

NOVA_TEST(propagation_trace_and_context)
{
    const nova_error_info *e;
    NT_CHECK_OK(nt_outer(1));
    NT_CHECK_STATUS(nt_outer(-3), NOVA_ERR_OUT_OF_RANGE);
    e = nova_error_last();
    NT_CHECK_STR(e->message, "processing item 7: x must be >= 0, got -3");
    NT_CHECK_STR(e->origin.function, "nt_inner");
    NT_REQUIRE(e->trace_count == 2);
    NT_CHECK_STR(e->trace[0].function, "nt_middle");
    NT_CHECK_STR(e->trace[1].function, "nt_outer");
    NT_CHECK(e->trace[0].line > 0);
    NT_CHECK(!e->trace_truncated);
    {
        char buf[1024];
        nova_error_format(buf, sizeof buf, NOVA_ERROR_FORMAT_LOCATION | NOVA_ERROR_FORMAT_TRACE);
        const char *prefix = "NOVA_ERR_OUT_OF_RANGE: processing item 7: x must be >= 0, got -3 (at ";
        NT_CHECK(strncmp(buf, prefix, strlen(prefix)) == 0);
        NT_CHECK(strstr(buf, "in nt_inner)") != NULL);
        NT_CHECK(strstr(buf, "\n  via nt_middle (") != NULL);
        NT_CHECK(strstr(buf, "\n  via nt_outer (") != NULL);
    }
}

NOVA_TEST(trace_starts_new_record_for_unrecorded_errors)
{
    const nova_error_info *e;
    nova_error_clear();
    /* A callee returned a status without recording it. */
    NT_CHECK_INT(nova_error_trace(NOVA_ERR_BUSY, "f.c", 10, "caller"), NOVA_ERR_BUSY);
    e = nova_error_last();
    NT_CHECK_INT(e->status, NOVA_ERR_BUSY);
    NT_CHECK_STR(e->message, "resource busy");
    NT_CHECK_STR(e->origin.function, "caller");
    NT_CHECK_INT(e->trace_count, 0);
    /* Different status than recorded: new record too. */
    NT_CHECK_INT(nova_error_context(NOVA_ERR_IO, "g.c", 20, "other", "reading %s", "x"), NOVA_ERR_IO);
    NT_CHECK_STR(e->message, "reading x: input/output error");
    NT_CHECK_STR(e->origin.function, "other");
    /* NOVA_OK passes through untouched. */
    NT_CHECK_INT(nova_error_trace(NOVA_OK, "h.c", 1, "x"), NOVA_OK);
    NT_CHECK_INT(nova_error_context(NOVA_OK, "h.c", 1, "x", "ctx"), NOVA_OK);
    NT_CHECK_INT(e->status, NOVA_ERR_IO);
    /* NULL context format only traces. */
    NT_CHECK_INT(nova_error_context(NOVA_ERR_IO, "h.c", 2, "y", NULL), NOVA_ERR_IO);
    NT_CHECK_STR(e->message, "reading x: input/output error");
    NT_CHECK_INT(e->trace_count, 1);
}

NOVA_TEST(trace_truncation)
{
    const nova_error_info *e;
    int i;
    NOVA_ERROR(NOVA_ERR_UNKNOWN, "deep");
    for (i = 0; i < NOVA_ERROR_TRACE_MAX + 5; i++) {
        nova_error_trace(NOVA_ERR_UNKNOWN, "deep.c", (uint32_t)i + 1, "level");
    }
    e = nova_error_last();
    NT_CHECK_INT(e->trace_count, NOVA_ERROR_TRACE_MAX);
    NT_CHECK(e->trace_truncated);
    NT_CHECK_INT(e->trace[NOVA_ERROR_TRACE_MAX - 1].line, NOVA_ERROR_TRACE_MAX);
    {
        char buf[4096];
        nova_error_format(buf, sizeof buf, NOVA_ERROR_FORMAT_TRACE);
        NT_CHECK(strstr(buf, "trace truncated") != NULL);
    }
}

NOVA_TEST(message_truncation)
{
    char big[NOVA_ERROR_MESSAGE_MAX * 2];
    const nova_error_info *e;
    memset(big, 'x', sizeof big - 1);
    big[sizeof big - 1] = '\0';
    NOVA_ERROR(NOVA_ERR_PARSE, "%s", big);
    e = nova_error_last();
    NT_CHECK(e->message_truncated);
    NT_CHECK_INT(strlen(e->message), NOVA_ERROR_MESSAGE_MAX - 1);

    /* Context prefix on a long message keeps the prefix and truncates the tail. */
    NOVA_ERROR(NOVA_ERR_PARSE, "%.*s", NOVA_ERROR_MESSAGE_MAX - 5, big);
    NT_CHECK(!nova_error_last()->message_truncated);
    nova_error_context(NOVA_ERR_PARSE, __FILE__, 1, "f", "context");
    NT_CHECK(strncmp(nova_error_last_message(), "context: xxx", 12) == 0);
    NT_CHECK_INT(strlen(nova_error_last_message()), NOVA_ERROR_MESSAGE_MAX - 1);
    NT_CHECK(nova_error_last()->message_truncated);
    {
        char buf[NOVA_ERROR_MESSAGE_MAX + 64];
        nova_error_format(buf, sizeof buf, 0);
        NT_CHECK(strstr(buf, "...") != NULL);
    }
}

NOVA_TEST(message_may_reference_previous_message)
{
    /* Formatting from the record itself must be safe (no aliasing issues). */
    NOVA_ERROR(NOVA_ERR_IO, "first");
    NOVA_ERROR(NOVA_ERR_IO, "%s and %s", nova_error_last_message(), nova_error_last_message());
    NT_CHECK_STR(nova_error_last_message(), "first and first");
    nova_error_context(NOVA_ERR_IO, __FILE__, 1, "f", "%s", nova_error_last_message());
    NT_CHECK_STR(nova_error_last_message(), "first and first: first and first");
}

NOVA_TEST(errno_errors)
{
    const nova_error_info *e;
    NT_CHECK_INT(NOVA_ERROR_ERRNO(ENOENT, "opening '%s'", "missing.txt"), NOVA_ERR_NOT_FOUND);
    e = nova_error_last();
    NT_CHECK_INT(e->sys_code, ENOENT);
    NT_CHECK(strncmp(e->message, "opening 'missing.txt': ", 23) == 0);
    NT_CHECK(strlen(e->message) > 23);
    NT_CHECK_INT(NOVA_ERROR_ERRNO(EACCES, NULL), NOVA_ERR_PERMISSION_DENIED);
    NT_CHECK(strlen(nova_error_last_message()) > 0);
    NT_CHECK(strchr(nova_error_last_message(), ':') == NULL);
    /* errno 0 still yields a failure record. */
    NT_CHECK_INT(NOVA_ERROR_ERRNO(0, "weird"), NOVA_ERR_UNKNOWN);
    /* Unknown errno values. */
    NT_CHECK_INT(NOVA_ERROR_ERRNO(987654, "odd"), NOVA_ERR_UNKNOWN);
    NT_CHECK(strncmp(nova_error_last_message(), "odd: ", 5) == 0);
}

NOVA_TEST(win32_errors)
{
    NT_CHECK_INT(NOVA_ERROR_WIN32(5u, "opening"), NOVA_ERR_PERMISSION_DENIED);
    NT_CHECK_INT(nova_error_last()->sys_code, 5);
    NT_CHECK(strncmp(nova_error_last_message(), "opening: ", 9) == 0);
    NT_CHECK(strstr(nova_error_last_message(), "Win32 error 5") != NULL);
    NT_CHECK_INT(NOVA_ERROR_WIN32(0u, NULL), NOVA_ERR_UNKNOWN);
}

NOVA_TEST(os_error_preserved)
{
    errno = EBADF;
    NOVA_ERROR(NOVA_ERR_IO, "x");
    NT_CHECK_INT(errno, EBADF);
    NOVA_ERROR_ERRNO(ENOENT, "y");
    NT_CHECK_INT(errno, EBADF);
    nova_error_context(NOVA_ERR_NOT_FOUND, __FILE__, 1, "f", "z");
    NT_CHECK_INT(errno, EBADF);
    {
        char buf[64];
        nova_error_format(buf, sizeof buf, NOVA_ERROR_FORMAT_ALL);
    }
    NT_CHECK_INT(errno, EBADF);
#if defined(_WIN32)
    SetLastError(1234);
    NOVA_ERROR_WIN32(5u, "x");
    NT_CHECK_INT(GetLastError(), 1234);
#endif
}

NOVA_TEST(format_snprintf_semantics)
{
    char buf[16];
    size_t full, n;
    NOVA_ERROR(NOVA_ERR_PARSE, "a fairly long message for a tiny buffer");
    full = nova_error_format(NULL, 0, 0);
    NT_CHECK_INT(full, strlen("NOVA_ERR_PARSE: a fairly long message for a tiny buffer"));
    n = nova_error_format(buf, sizeof buf, 0);
    NT_CHECK_INT(n, full);
    NT_CHECK_INT(strlen(buf), sizeof buf - 1);
    NT_CHECK(strncmp(buf, "NOVA_ERR_PARSE:", 15) == 0);
    n = nova_error_format(buf, 1, 0);
    NT_CHECK_INT(n, full);
    NT_CHECK_STR(buf, "");
}

static nova_status nt_needs_positive(int v)
{
    NOVA_CHECK_ARG(v > 0);
    return NOVA_OK;
}

NOVA_TEST(check_arg)
{
    NT_CHECK_OK(nt_needs_positive(1));
    NT_CHECK_STATUS(nt_needs_positive(0), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_STR(nova_error_last_message(), "invalid argument: v > 0");
}

NOVA_TEST(print_to_stream)
{
    FILE *f = tmpfile();
    char line[256] = "";
    if (f == NULL) {
        fprintf(stdout, "    (tmpfile unavailable; skipped)\n");
        return;
    }
    NOVA_ERROR(NOVA_ERR_BUSY, "printing %d", 42);
    nova_error_print(f, NOVA_ERROR_FORMAT_MESSAGE);
    rewind(f);
    NT_CHECK(fgets(line, sizeof line, f) != NULL);
    NT_CHECK_STR(line, "NOVA_ERR_BUSY: printing 42\n");
    fclose(f);
}

/* ------------------------------------------------------------ stack traces */

static nova_status nt_raise_with_stack(void)
{
    return NOVA_ERROR(NOVA_ERR_UNKNOWN, "with stack");
}

NOVA_TEST(stack_capture)
{
    void *frames[32];
    size_t n = nova_stacktrace_capture(frames, NOVA_ARRAY_SIZE(frames), 0);
    NT_CHECK_INT(nova_stacktrace_capture(NULL, 4, 0), 0);
    NT_CHECK_INT(nova_stacktrace_capture(frames, 0, 0), 0);
    NT_CHECK_INT(nova_stacktrace_capture(frames, NOVA_ARRAY_SIZE(frames), 10000), 0);
    if (!nova_stacktrace_supported()) {
        NT_CHECK_INT(n, 0);
        NT_CHECK_STATUS(nova_error_set_stack_capture(true), NOVA_ERR_UNSUPPORTED);
        NT_CHECK(!nova_error_stack_capture());
        fprintf(stdout, "    (stack traces unsupported in this build)\n");
        return;
    }
    NT_CHECK(n > 0);
    {
        char desc[256];
        nova_status st = nova_stacktrace_describe(frames[0], desc, sizeof desc);
        NT_CHECK(st == NOVA_OK || st == NOVA_ERR_NOT_FOUND);
        NT_CHECK(strlen(desc) > 0);
        NT_CHECK_STATUS(nova_stacktrace_describe(frames[0], desc, 3), NOVA_ERR_BUFFER_TOO_SMALL);
        NT_CHECK_INT(strlen(desc), 2);
        NT_CHECK_STATUS(nova_stacktrace_describe(frames[0], NULL, 10), NOVA_ERR_INVALID_ARGUMENT);
        NT_CHECK_STATUS(nova_stacktrace_describe(frames[0], desc, 0), NOVA_ERR_INVALID_ARGUMENT);
    }

    NT_CHECK_OK(nova_error_set_stack_capture(false));
    nt_raise_with_stack();
    NT_CHECK_INT(nova_error_last()->stack_depth, 0);

    NT_CHECK_OK(nova_error_set_stack_capture(true));
    NT_CHECK(nova_error_stack_capture());
    nt_raise_with_stack();
    NT_CHECK(nova_error_last()->stack_depth > 0);
    NT_CHECK(nova_error_last()->stack_depth <= NOVA_ERROR_STACK_MAX);
    {
        char buf[8192];
        nova_error_format(buf, sizeof buf, NOVA_ERROR_FORMAT_STACK);
        NT_CHECK(strstr(buf, "\nstack trace:\n  #0 ") != NULL);
    }
    NT_CHECK_OK(nova_error_set_stack_capture(false));
    NT_CHECK(!nova_error_stack_capture());
}

/* ------------------------------------------------------- thread isolation */

typedef struct nt_thread_result {
    int ok;
    char message[64];
} nt_thread_result;

static void nt_thread_body(nt_thread_result *r)
{
    /* A new thread starts with no error, independent of the main thread. */
    r->ok = nova_error_last_status() == NOVA_OK;
    NOVA_ERROR(NOVA_ERR_TIMEOUT, "thread error");
    snprintf(r->message, sizeof r->message, "%s", nova_error_last_message());
}

#if defined(_WIN32)
static DWORD WINAPI nt_thread_main(LPVOID arg)
{
    nt_thread_body((nt_thread_result *)arg);
    return 0;
}
#else
static void *nt_thread_main(void *arg)
{
    nt_thread_body((nt_thread_result *)arg);
    return NULL;
}
#endif

NOVA_TEST(records_are_thread_local)
{
    nt_thread_result results[8];
    int i;
    memset(results, 0, sizeof results);
    NOVA_ERROR(NOVA_ERR_PARSE, "main thread error");
    {
#if defined(_WIN32)
        HANDLE threads[8];
        for (i = 0; i < 8; i++) {
            threads[i] = CreateThread(NULL, 0, nt_thread_main, &results[i], 0, NULL);
            NT_REQUIRE(threads[i] != NULL);
        }
        WaitForMultipleObjects(8, threads, TRUE, INFINITE);
        for (i = 0; i < 8; i++) CloseHandle(threads[i]);
#else
        pthread_t threads[8];
        for (i = 0; i < 8; i++) {
            NT_REQUIRE(pthread_create(&threads[i], NULL, nt_thread_main, &results[i]) == 0);
        }
        for (i = 0; i < 8; i++) pthread_join(threads[i], NULL);
#endif
    }
    for (i = 0; i < 8; i++) {
        NT_CHECK(results[i].ok);
        NT_CHECK_STR(results[i].message, "thread error");
    }
    NT_CHECK_INT(nova_error_last_status(), NOVA_ERR_PARSE);
    NT_CHECK_STR(nova_error_last_message(), "main thread error");
}

NOVA_TEST_MAIN(
    NT_ENTRY(initial_state_and_clear),
    NT_ENTRY(raise_and_inspect),
    NT_ENTRY(propagation_trace_and_context),
    NT_ENTRY(trace_starts_new_record_for_unrecorded_errors),
    NT_ENTRY(trace_truncation),
    NT_ENTRY(message_truncation),
    NT_ENTRY(message_may_reference_previous_message),
    NT_ENTRY(errno_errors),
    NT_ENTRY(win32_errors),
    NT_ENTRY(os_error_preserved),
    NT_ENTRY(format_snprintf_semantics),
    NT_ENTRY(check_arg),
    NT_ENTRY(print_to_stream),
    NT_ENTRY(stack_capture),
    NT_ENTRY(records_are_thread_local))
