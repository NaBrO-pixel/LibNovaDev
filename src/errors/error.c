/*
 * libNovaDev - thread-local error records, propagation and diagnostics.
 *
 * SPDX-License-Identifier: MIT
 */
#include "../internal/nova_internal.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

/* Per-thread state. Zero-initialised; pointers inside `info` are (re)bound to
 * the arrays below on every access, which keeps the TLS initialiser constant
 * (a requirement for C11 _Thread_local / __declspec(thread)). */
typedef struct nova_error_state {
    nova_error_info info;
    char message[NOVA_ERROR_MESSAGE_MAX];
    nova_error_frame trace[NOVA_ERROR_TRACE_MAX];
    void *stack[NOVA_ERROR_STACK_MAX];
    int capture; /* 0 = not yet initialised, 1 = disabled, 2 = enabled */
} nova_error_state;

static NOVA_THREAD_LOCAL nova_error_state nova_tls_error;

/* Error recording must not disturb the caller's errno / GetLastError(), so a
 * function can report an error and the caller can still inspect errno. */
typedef struct nova_saved_os_error {
    int err;
#if defined(NOVA_OS_WINDOWS)
    DWORD last_error;
#endif
} nova_saved_os_error;

static nova_saved_os_error nova_save_os_error(void)
{
    nova_saved_os_error s;
    s.err = errno;
#if defined(NOVA_OS_WINDOWS)
    s.last_error = GetLastError();
#endif
    return s;
}

static void nova_restore_os_error(nova_saved_os_error s)
{
    errno = s.err;
#if defined(NOVA_OS_WINDOWS)
    SetLastError(s.last_error);
#endif
}

static bool nova_env_truthy(const char *name)
{
    char buf[16];
    size_t n;
#if defined(NOVA_OS_WINDOWS)
    DWORD r = GetEnvironmentVariableA(name, buf, (DWORD)sizeof(buf));
    if (r == 0 || r >= sizeof(buf)) {
        return false;
    }
    n = (size_t)r;
#else
    const char *v = getenv(name);
    if (v == NULL) {
        return false;
    }
    n = strlen(v);
    if (n >= sizeof(buf)) {
        return false;
    }
    memcpy(buf, v, n + 1);
#endif
    return nova__ascii_ieq(buf, n, "1") || nova__ascii_ieq(buf, n, "true") || nova__ascii_ieq(buf, n, "yes") ||
           nova__ascii_ieq(buf, n, "on");
}

static nova_error_state *nova_error_state_get(void)
{
    nova_error_state *s = &nova_tls_error;
    s->info.message = s->message;
    s->info.trace = s->trace;
    s->info.stack = s->stack;
    if (s->capture == 0) {
        s->capture = (nova_stacktrace_supported() && nova_env_truthy("NOVA_STACKTRACE")) ? 2 : 1;
    }
    return s;
}

/* Copy src into the message buffer, flagging truncation. */
static void nova_error_store_message(nova_error_state *s, const char *src, size_t len)
{
    if (len >= sizeof(s->message)) {
        len = sizeof(s->message) - 1;
        s->info.message_truncated = true;
    }
    memcpy(s->message, src, len);
    s->message[len] = '\0';
}

/* Format into tmp (always NUL-terminated). Returns the untruncated length. */
static size_t nova_error_vformat(char *tmp, size_t size, const char *fmt, va_list args) NOVA_PRINTF(3, 0);
static size_t nova_error_vformat(char *tmp, size_t size, const char *fmt, va_list args)
{
    int n = vsnprintf(tmp, size, fmt, args);
    if (n < 0) {
        tmp[0] = '\0';
        return 0;
    }
    return (size_t)n;
}

/* Start a fresh record. `text` (may alias nothing in state) becomes the message. */
static void nova_error_begin(nova_error_state *s, nova_status status, int32_t sys_code, const char *file,
                             uint32_t line, const char *func, const char *text, size_t text_len)
{
    s->info.status = status;
    s->info.sys_code = sys_code;
    s->info.message_truncated = false;
    s->info.origin.file = file;
    s->info.origin.function = func;
    s->info.origin.line = line;
    s->info.trace_count = 0;
    s->info.trace_truncated = false;
    s->info.stack_depth = 0;
    nova_error_store_message(s, text, text_len);
    if (s->capture == 2) {
        /* Skip nova_error_begin and the public entry point that called it. */
        s->info.stack_depth = nova_stacktrace_capture(s->stack, NOVA_ERROR_STACK_MAX, 2);
    }
}

nova_status nova_error_setv(nova_status status, const char *file, uint32_t line, const char *func, const char *fmt,
                            va_list args)
{
    nova_saved_os_error saved = nova_save_os_error();
    nova_error_state *s = nova_error_state_get();
    char tmp[NOVA_ERROR_MESSAGE_MAX];
    size_t len;

    if (status == NOVA_OK) {
        nova_error_clear();
        nova_restore_os_error(saved);
        return NOVA_OK;
    }
    if (fmt == NULL) {
        const char *d = nova_status_describe(status);
        len = strlen(d);
        memcpy(tmp, d, len + 1);
    } else {
        len = nova_error_vformat(tmp, sizeof(tmp), fmt, args);
    }
    nova_error_begin(s, status, 0, file, line, func, tmp, len);
    nova_restore_os_error(saved);
    return status;
}

nova_status nova_error_set(nova_status status, const char *file, uint32_t line, const char *func, const char *fmt,
                           ...)
{
    va_list args;
    nova_status r;
    va_start(args, fmt);
    r = nova_error_setv(status, file, line, func, fmt, args);
    va_end(args);
    return r;
}

/* Shared tail for errno / win32: "<user>: <system text>". */
static nova_status nova_error_set_sys(nova_status status, int32_t sys_code, const char *sys_text, const char *file,
                                      uint32_t line, const char *func, const char *fmt, va_list args)
    NOVA_PRINTF(7, 0);
static nova_status nova_error_set_sys(nova_status status, int32_t sys_code, const char *sys_text, const char *file,
                                      uint32_t line, const char *func, const char *fmt, va_list args)
{
    nova_error_state *s = nova_error_state_get();
    char user[NOVA_ERROR_MESSAGE_MAX];
    char tmp[NOVA_ERROR_MESSAGE_MAX];
    int n;

    if (fmt != NULL) {
        (void)nova_error_vformat(user, sizeof(user), fmt, args);
        n = snprintf(tmp, sizeof(tmp), "%s: %s", user, sys_text);
    } else {
        n = snprintf(tmp, sizeof(tmp), "%s", sys_text);
    }
    nova_error_begin(s, status, sys_code, file, line, func, tmp, n < 0 ? 0u : (size_t)n);
    return status;
}

nova_status nova_error_set_errno(int errnum, const char *file, uint32_t line, const char *func, const char *fmt, ...)
{
    nova_saved_os_error saved = nova_save_os_error();
    nova_status status = nova_status_from_errno(errnum);
    char sys_text[128];
    va_list args;

    if (status == NOVA_OK) {
        /* errno 0 means "no error"; callers reporting failure with errno 0
         * still get a record so the failure is never silent. */
        status = NOVA_ERR_UNKNOWN;
    }
    nova__strerror(errnum, sys_text, sizeof(sys_text));
    va_start(args, fmt);
    (void)nova_error_set_sys(status, (int32_t)errnum, sys_text, file, line, func, fmt, args);
    va_end(args);
    nova_restore_os_error(saved);
    return status;
}

nova_status nova_error_set_win32(uint32_t code, const char *file, uint32_t line, const char *func, const char *fmt,
                                 ...)
{
    nova_saved_os_error saved = nova_save_os_error();
    nova_status status = nova_status_from_win32(code);
    char sys_text[256];
    va_list args;

    if (status == NOVA_OK) {
        status = NOVA_ERR_UNKNOWN;
    }
#if defined(NOVA_OS_WINDOWS)
    {
        wchar_t wbuf[256];
        DWORD n = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, (DWORD)code,
                                 MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), wbuf, (DWORD)NOVA_ARRAY_SIZE(wbuf), NULL);
        size_t ulen = 0;
        char *u = NULL;
        /* Strip the trailing CR/LF and period FormatMessage appends. */
        while (n > 0 && (wbuf[n - 1] == L'\r' || wbuf[n - 1] == L'\n' || wbuf[n - 1] == L' ' || wbuf[n - 1] == L'.')) {
            n--;
        }
        if (n > 0) {
            u = nova__wide_to_utf8(wbuf, (int)n, &ulen);
        }
        if (u != NULL) {
            (void)snprintf(sys_text, sizeof(sys_text), "%s (Win32 error %lu)", u, (unsigned long)code);
            free(u);
        } else {
            (void)snprintf(sys_text, sizeof(sys_text), "Win32 error %lu", (unsigned long)code);
        }
    }
#else
    (void)snprintf(sys_text, sizeof(sys_text), "Win32 error %lu", (unsigned long)code);
#endif
    va_start(args, fmt);
    (void)nova_error_set_sys(status, (int32_t)code, sys_text, file, line, func, fmt, args);
    va_end(args);
    nova_restore_os_error(saved);
    return status;
}

/* Either append a propagation frame, or start a new record if the thread's
 * record does not describe `status`. Returns true if a new record began. */
static bool nova_error_continue(nova_error_state *s, nova_status status, const char *file, uint32_t line,
                                const char *func)
{
    if (s->info.status != status) {
        const char *d = nova_status_describe(status);
        nova_error_begin(s, status, 0, file, line, func, d, strlen(d));
        return true;
    }
    if (s->info.trace_count < NOVA_ERROR_TRACE_MAX) {
        nova_error_frame *f = &s->trace[s->info.trace_count++];
        f->file = file;
        f->line = line;
        f->function = func;
    } else {
        s->info.trace_truncated = true;
    }
    return false;
}

nova_status nova_error_trace(nova_status status, const char *file, uint32_t line, const char *func)
{
    nova_saved_os_error saved;
    if (status == NOVA_OK) {
        return NOVA_OK;
    }
    saved = nova_save_os_error();
    (void)nova_error_continue(nova_error_state_get(), status, file, line, func);
    nova_restore_os_error(saved);
    return status;
}

nova_status nova_error_context(nova_status status, const char *file, uint32_t line, const char *func, const char *fmt,
                               ...)
{
    nova_saved_os_error saved;
    nova_error_state *s;
    char ctx[NOVA_ERROR_MESSAGE_MAX];
    char tmp[NOVA_ERROR_MESSAGE_MAX];
    size_t ctx_len, old_len, total;
    va_list args;

    if (status == NOVA_OK) {
        return NOVA_OK;
    }
    saved = nova_save_os_error();
    s = nova_error_state_get();
    (void)nova_error_continue(s, status, file, line, func);
    if (fmt != NULL) {
        va_start(args, fmt);
        ctx_len = nova_error_vformat(ctx, sizeof(ctx), fmt, args);
        va_end(args);
        if (ctx_len >= sizeof(ctx)) {
            ctx_len = sizeof(ctx) - 1;
        }
        /* new message = ctx + ": " + old message, truncated to capacity. */
        old_len = strlen(s->message);
        total = ctx_len + 2 + old_len;
        if (ctx_len > 0) {
            size_t o = 0, copy;
            copy = NOVA_MIN(ctx_len, sizeof(tmp) - 1);
            memcpy(tmp, ctx, copy);
            o = copy;
            copy = NOVA_MIN((size_t)2, sizeof(tmp) - 1 - o);
            memcpy(tmp + o, ": ", copy);
            o += copy;
            copy = NOVA_MIN(old_len, sizeof(tmp) - 1 - o);
            memcpy(tmp + o, s->message, copy);
            o += copy;
            tmp[o] = '\0';
            if (total > o) {
                s->info.message_truncated = true;
            }
            memcpy(s->message, tmp, o + 1);
        }
    }
    nova_restore_os_error(saved);
    return status;
}

const nova_error_info *nova_error_last(void)
{
    return &nova_error_state_get()->info;
}

nova_status nova_error_last_status(void)
{
    return nova_error_state_get()->info.status;
}

const char *nova_error_last_message(void)
{
    return nova_error_state_get()->message;
}

void nova_error_clear(void)
{
    nova_error_state *s = nova_error_state_get();
    s->info.status = NOVA_OK;
    s->info.sys_code = 0;
    s->info.message_truncated = false;
    s->info.origin.file = NULL;
    s->info.origin.function = NULL;
    s->info.origin.line = 0;
    s->info.trace_count = 0;
    s->info.trace_truncated = false;
    s->info.stack_depth = 0;
    s->message[0] = '\0';
}

nova_status nova_error_set_stack_capture(bool enabled)
{
    nova_error_state *s = nova_error_state_get();
    if (enabled && !nova_stacktrace_supported()) {
        return NOVA_ERROR(NOVA_ERR_UNSUPPORTED, "stack traces are not supported by this build");
    }
    s->capture = enabled ? 2 : 1;
    return NOVA_OK;
}

bool nova_error_stack_capture(void)
{
    return nova_error_state_get()->capture == 2;
}

/* -------------------------------------------------------------------------- */
/* Formatting                                                                 */
/* -------------------------------------------------------------------------- */

typedef struct nova_fmt_buf {
    char *buf;
    size_t size;
    size_t len; /* length the full text would have */
} nova_fmt_buf;

static void nova_fmt_append(nova_fmt_buf *b, const char *fmt, ...) NOVA_PRINTF(2, 3);

static void nova_fmt_append(nova_fmt_buf *b, const char *fmt, ...)
{
    va_list args;
    int n;
    char *dst = NULL;
    size_t avail = 0;
    if (b->buf != NULL && b->len < b->size) {
        dst = b->buf + b->len;
        avail = b->size - b->len;
    }
    va_start(args, fmt);
    n = vsnprintf(dst, avail, fmt, args);
    va_end(args);
    if (n > 0) {
        b->len += (size_t)n;
    }
}

static const char *nova_str_or(const char *s, const char *fallback)
{
    return s != NULL ? s : fallback;
}

size_t nova_error_format(char *buf, size_t size, unsigned flags)
{
    nova_saved_os_error saved = nova_save_os_error();
    const nova_error_state *s = nova_error_state_get();
    const nova_error_info *e = &s->info;
    nova_fmt_buf b;
    size_t i;

    b.buf = size > 0 ? buf : NULL;
    b.size = size;
    b.len = 0;
    if (b.buf != NULL) {
        b.buf[0] = '\0';
    }
    if (e->status == NOVA_OK) {
        nova_fmt_append(&b, "NOVA_OK: no error");
        nova_restore_os_error(saved);
        return b.len;
    }
    nova_fmt_append(&b, "%s: %s%s", nova_status_name(e->status), e->message, e->message_truncated ? "..." : "");
    if ((flags & NOVA_ERROR_FORMAT_LOCATION) != 0 && e->origin.file != NULL) {
        nova_fmt_append(&b, " (at %s:%lu in %s)", e->origin.file, (unsigned long)e->origin.line,
                        nova_str_or(e->origin.function, "?"));
    }
    if ((flags & NOVA_ERROR_FORMAT_TRACE) != 0) {
        for (i = 0; i < e->trace_count; i++) {
            const nova_error_frame *f = &e->trace[i];
            nova_fmt_append(&b, "\n  via %s (%s:%lu)", nova_str_or(f->function, "?"), nova_str_or(f->file, "?"),
                            (unsigned long)f->line);
        }
        if (e->trace_truncated) {
            nova_fmt_append(&b, "\n  via ... (trace truncated)");
        }
    }
    if ((flags & NOVA_ERROR_FORMAT_STACK) != 0 && e->stack_depth > 0) {
        nova_fmt_append(&b, "\nstack trace:");
        for (i = 0; i < e->stack_depth; i++) {
            char desc[256];
            (void)nova_stacktrace_describe(e->stack[i], desc, sizeof(desc));
            nova_fmt_append(&b, "\n  #%-2lu %s", (unsigned long)i, desc);
        }
    }
    nova_restore_os_error(saved);
    return b.len;
}

void nova_error_print(FILE *stream, unsigned flags)
{
    char stack_buf[2048];
    char *buf = stack_buf;
    size_t n = nova_error_format(stack_buf, sizeof(stack_buf), flags);
    if (stream == NULL) {
        stream = stderr;
    }
    if (n >= sizeof(stack_buf)) {
        char *big = (char *)malloc(n + 1);
        if (big != NULL) {
            (void)nova_error_format(big, n + 1, flags);
            buf = big;
        }
    }
    (void)fputs(buf, stream);
    (void)fputc('\n', stream);
    if (buf != stack_buf) {
        free(buf);
    }
}

/* -------------------------------------------------------------------------- */
/* Panic                                                                      */
/* -------------------------------------------------------------------------- */

void nova_panic(const char *file, uint32_t line, const char *func, const char *fmt, ...)
{
    char msg[NOVA_ERROR_MESSAGE_MAX];
    void *frames[NOVA_ERROR_STACK_MAX];
    size_t depth, i;
    va_list args;

    va_start(args, fmt);
    (void)vsnprintf(msg, sizeof(msg), fmt != NULL ? fmt : "panic", args);
    va_end(args);
    (void)fprintf(stderr, "libnovadev panic: %s\n  at %s:%lu in %s\n", msg, nova_str_or(file, "?"),
                  (unsigned long)line, nova_str_or(func, "?"));
    depth = nova_stacktrace_capture(frames, NOVA_ARRAY_SIZE(frames), 0);
    if (depth > 0) {
        (void)fputs("stack trace:\n", stderr);
        for (i = 0; i < depth; i++) {
            char desc[256];
            (void)nova_stacktrace_describe(frames[i], desc, sizeof(desc));
            (void)fprintf(stderr, "  #%-2lu %s\n", (unsigned long)i, desc);
        }
    }
    (void)fflush(stderr);
    abort();
}
