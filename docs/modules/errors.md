# Module: errors (`<novadev/errors.h>`)

Error context, propagation, diagnostics, stack traces and fatal assertions,
built on `nova_status` from [core](core.md). Always built.

## Model

* Functions return `nova_status`.
* When a function fails it also records details in the **calling thread's
  error record**: message, origin (file/line/function), the OS error code
  that caused it, the propagation path and optionally a native stack.
* The record is thread-local: no locks, no allocation, no interference
  between threads. Like `errno`, it is only meaningful **right after a call
  reported failure** — it is not cleared on success.
* Recording errors never modifies `errno` or `GetLastError()`.

```c
static nova_status parse_port(const char *s, int *out) {
    if (!*s) return NOVA_ERROR(NOVA_ERR_PARSE, "empty port");         /* raise    */
    ...
}
static nova_status load(const char *host, const char *port, int *p) {
    NOVA_TRY_CTX(parse_port(port, p), "endpoint %s", host);           /* context  */
    return NOVA_OK;
}
static nova_status start(void) {
    int p;
    NOVA_TRY(load("api", "", &p));                                    /* trace    */
    return NOVA_OK;
}

if (start() != NOVA_OK) {
    fprintf(stderr, "%s\n", nova_error_last_message());  /* "endpoint api: empty port" */
    nova_error_print(stderr, NOVA_ERROR_FORMAT_ALL);
}
```

`NOVA_ERROR_FORMAT_ALL` output:

```
NOVA_ERR_PARSE: endpoint api: empty port (at src/server.c:12 in parse_port)
  via load (src/server.c:18)
  via start (src/server.c:23)
stack trace:
  #0  parse_port+0x2a (myapp)
  ...
```

## Macros

| Macro | Expands to / does |
|---|---|
| `NOVA_ERROR(status, fmt, ...)` | Record a new error with a printf message (`NULL` fmt → standard description); evaluates to `status`. |
| `NOVA_ERROR_ERRNO(errnum, fmt, ...)` | Status from errno; message `"<fmt>: <strerror>"`; `sys_code = errnum`. errno 0 still records `NOVA_ERR_UNKNOWN` so failures are never silent. |
| `NOVA_ERROR_WIN32(code, fmt, ...)` | Same for Windows error codes (message text from `FormatMessageW` on Windows). |
| `NOVA_TRY(expr)` | Evaluate; on failure append a trace frame and `return` the status. |
| `NOVA_TRY_CTX(expr, fmt, ...)` | Same, and prefix the message with `"<context>: "`. |
| `NOVA_CHECK_ARG(cond)` | Return `NOVA_ERR_INVALID_ARGUMENT` ("invalid argument: cond") unless `cond`. |
| `NOVA_ASSERT(cond)` | Abort with a diagnostic and stack trace unless `cond` (active in release builds). |
| `NOVA_DEBUG_ASSERT(cond)` | Like `NOVA_ASSERT`, compiled out with `NDEBUG`. |

## Functions

### Raising

| Function | |
|---|---|
| `nova_error_set(status, file, line, func, fmt, ...)` / `nova_error_setv(...)` | Start a new record (replaces the old one). `NOVA_OK` clears. Returns `status`. |
| `nova_error_set_errno(errnum, file, line, func, fmt, ...)` | See `NOVA_ERROR_ERRNO`. Thread-safe `strerror`. |
| `nova_error_set_win32(code, file, line, func, fmt, ...)` | See `NOVA_ERROR_WIN32`. |

### Propagation

| Function | |
|---|---|
| `nova_error_trace(status, file, line, func)` | If the record holds `status`, append a frame (up to `NOVA_ERROR_TRACE_MAX` = 16, then `trace_truncated`). Otherwise start a new record at this location (the callee returned an error it did not record). `NOVA_OK` passes through untouched. |
| `nova_error_context(status, file, line, func, fmt, ...)` | `nova_error_trace` + message prefix. |

### Inspection

```c
typedef struct nova_error_info {
    nova_status status;            /* NOVA_OK if no error */
    int32_t sys_code;              /* errno / GetLastError() at origin, or 0 */
    const char *message;           /* never NULL */
    bool message_truncated;        /* > NOVA_ERROR_MESSAGE_MAX - 1 (511) bytes */
    nova_error_frame origin;       /* {file, function, line} */
    size_t trace_count;
    const nova_error_frame *trace; /* innermost first, origin excluded */
    bool trace_truncated;
    size_t stack_depth;
    void *const *stack;            /* native return addresses at origin */
} nova_error_info;
```

| Function | |
|---|---|
| `const nova_error_info *nova_error_last(void)` | The thread's record (never NULL). Points to thread-local storage; contents change at the next error call in the same thread. Allocated by the library, so fields may be appended in future versions. |
| `nova_error_last_status()`, `nova_error_last_message()` | Shorthands. |
| `nova_error_clear()` | Reset to "no error". |
| `size_t nova_error_format(char *buf, size_t size, unsigned flags)` | snprintf semantics (returns the full length; `buf` may be NULL with size 0). Flags: `NOVA_ERROR_FORMAT_MESSAGE` (0), `_LOCATION`, `_TRACE`, `_STACK`, `_ALL`. |
| `void nova_error_print(FILE *stream, unsigned flags)` | Format + newline; NULL stream = stderr. |

Messages longer than 511 bytes are truncated (flagged, and shown with `...`
by `nova_error_format`). Arguments to the formatting functions may safely
refer to the current message (`NOVA_ERROR(st, "%s", nova_error_last_message())`).

### Stack traces

| Function | |
|---|---|
| `bool nova_stacktrace_supported(void)` | Build/platform support. |
| `nova_status nova_error_set_stack_capture(bool)` / `bool nova_error_stack_capture(void)` | Per-thread toggle (default off; initial value from env `NOVA_STACKTRACE=1/true/yes/on`). Enabling when unsupported returns `NOVA_ERR_UNSUPPORTED`. |
| `size_t nova_stacktrace_capture(void **frames, size_t max, size_t skip)` | Capture now; returns depth (0 if unsupported). |
| `nova_status nova_stacktrace_describe(const void *addr, char *buf, size_t size)` | `"symbol+0xoff (module)"` (POSIX, via `dladdr`) or `"module+0xoff"` (Windows). `NOT_FOUND` if unknown (buf then holds the raw address), `BUFFER_TOO_SMALL` on truncation. |

Support and limitations:

| Platform | Capture | Symbols |
|---|---|---|
| Linux (glibc) | `backtrace()` | Exported symbols via `dladdr`; static/hidden functions show as `0xaddr (module+0xoff)`. Link executables with `-rdynamic` for more names; resolve offsets offline with `addr2line -e module 0xoff`. |
| musl | not available (no `<execinfo.h>`) unless libexecinfo is installed | — |
| macOS | `backtrace()` | `dladdr` |
| FreeBSD / NetBSD / OpenBSD | `backtrace()` from libexecinfo | `dladdr` |
| Windows | `RtlCaptureStackBackTrace` | `module+0xoffset` only (no DbgHelp dependency); resolve with the module's PDB. |

Capturing costs roughly 1–2 µs (see [benchmarks](../benchmarks.md)), which is
why it is opt-in. Build with `-DNOVA_ENABLE_STACKTRACE=OFF` (CMake) or
`-Dstacktrace=disabled` (Meson) to remove the feature entirely.

### Fatal errors

`nova_panic(file, line, func, fmt, ...)` prints `libnovadev panic: <msg>`,
the location and the current stack to stderr, then calls `abort()`. Used by
`NOVA_ASSERT`; never called by the library for recoverable conditions.

## Guidelines

* Raise at the point where the most context is available; add context with
  `NOVA_TRY_CTX` as the error moves up through layers that know *why* the
  operation was attempted.
* Show `nova_error_last_message()` to users and `nova_error_print(...,
  NOVA_ERROR_FORMAT_ALL)` in logs and debug output.
* Read the record immediately after the failing call; any further library
  call that fails will overwrite it.
* `_or` accessors and other "cannot fail" functions never modify the record.
