/*
 * libNovaDev - errors.h
 *
 * Rich error reporting built on top of nova_status (core.h):
 *
 *   - error context: a per-thread record of the most recent error with a
 *     formatted message, the originating source location and the OS error
 *     code that caused it;
 *   - error propagation: NOVA_TRY / NOVA_TRY_CTX record a trace of the call
 *     sites an error passed through and prefix human-readable context;
 *   - diagnostics: formatting of the full record into a caller buffer or a
 *     stream;
 *   - optional native stack traces captured at the origin of an error;
 *   - fatal assertions (NOVA_ASSERT / nova_panic).
 *
 * Model
 * -----
 * Functions return nova_status. When a libNovaDev function fails it also
 * records details in the calling thread's error record (like errno, the
 * record is only meaningful immediately after a call reports failure; it is
 * NOT cleared on success). Error records are strictly thread-local, so no
 * locking is involved and threads never observe each other's errors.
 *
 * Applications can use the same machinery for their own errors.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef NOVADEV_ERRORS_H
#define NOVADEV_ERRORS_H

#include <stdio.h>

#include "core.h"

NOVA_BEGIN_DECLS

/** Maximum length of the error message, including the terminating NUL. */
#define NOVA_ERROR_MESSAGE_MAX 512
/** Maximum number of propagation frames recorded. */
#define NOVA_ERROR_TRACE_MAX 16
/** Maximum number of native stack frames captured. */
#define NOVA_ERROR_STACK_MAX 48

/** A source location. Strings are static (from __FILE__ / __func__). */
typedef struct nova_error_frame {
    const char *file;     /**< Source file, may be NULL. */
    const char *function; /**< Function name, may be NULL. */
    uint32_t line;        /**< Line number, 0 if unknown. */
} nova_error_frame;

/**
 * The calling thread's most recent error.
 *
 * Obtained with nova_error_last(); the pointer refers to thread-local storage
 * and the contents change with the next error call in the same thread. Copy
 * what you need (or use nova_error_format()) before calling into the library
 * again. Fields may be appended in future versions; the structure is always
 * allocated by the library, never by callers.
 */
typedef struct nova_error_info {
    nova_status status;           /**< NOVA_OK if no error is recorded. */
    int32_t sys_code;             /**< errno / GetLastError() at the origin, 0 if none. */
    const char *message;          /**< Full message including context prefixes. Never NULL. */
    bool message_truncated;       /**< Message exceeded NOVA_ERROR_MESSAGE_MAX - 1 bytes. */
    nova_error_frame origin;      /**< Where the error was first raised. */
    size_t trace_count;           /**< Number of entries in trace. */
    const nova_error_frame *trace;/**< Propagation frames, innermost first (origin excluded). */
    bool trace_truncated;         /**< More than NOVA_ERROR_TRACE_MAX frames were pushed. */
    size_t stack_depth;           /**< Number of native return addresses in stack. */
    void *const *stack;           /**< Native stack at the origin (when capture is enabled). */
} nova_error_info;

/* -------------------------------------------------------------------------- */
/* Raising errors                                                             */
/* -------------------------------------------------------------------------- */

/**
 * Record a new error in the calling thread, replacing any previous record.
 *
 * @param status  The error code; NOVA_OK clears the record and returns NOVA_OK.
 * @param fmt     printf-style message, or NULL to use nova_status_describe(status).
 * @return @p status, so that `return nova_error_set(...)` propagates it.
 *
 * Prefer the NOVA_ERROR() macro, which supplies the source location.
 */
NOVA_API nova_status nova_error_set(nova_status status, const char *file, uint32_t line, const char *func,
                                    const char *fmt, ...) NOVA_PRINTF(5, 6);

/** va_list variant of nova_error_set(). */
NOVA_API nova_status nova_error_setv(nova_status status, const char *file, uint32_t line, const char *func,
                                     const char *fmt, va_list args) NOVA_PRINTF(5, 0);

/**
 * Record an error caused by a C/POSIX errno value. The status is derived with
 * nova_status_from_errno(); the message is "<fmt>: <strerror text>" (or just
 * the strerror text if fmt is NULL). errnum is stored as sys_code.
 * Thread-safe (uses the reentrant strerror variant of each platform).
 */
NOVA_API nova_status nova_error_set_errno(int errnum, const char *file, uint32_t line, const char *func,
                                          const char *fmt, ...) NOVA_PRINTF(5, 6);

/**
 * Record an error caused by a Windows system error code (GetLastError() /
 * WSAGetLastError()). On Windows the system message text is appended; on
 * other platforms the numeric code is shown.
 */
NOVA_API nova_status nova_error_set_win32(uint32_t code, const char *file, uint32_t line, const char *func,
                                          const char *fmt, ...) NOVA_PRINTF(5, 6);

/* -------------------------------------------------------------------------- */
/* Propagation                                                                */
/* -------------------------------------------------------------------------- */

/**
 * Note that @p status passed through the given location.
 *
 * If the thread's record holds the same status, a frame is appended to its
 * trace. Otherwise (the callee returned an error without recording it, or
 * returned a different code) a new record is started with this location as
 * its origin. NOVA_OK is returned unchanged and touches nothing.
 *
 * @return @p status.
 */
NOVA_API nova_status nova_error_trace(nova_status status, const char *file, uint32_t line, const char *func);

/**
 * Like nova_error_trace(), and additionally prefix the message with
 * "<formatted context>: ", building messages such as
 * "loading settings: opening 'app.ini': No such file or directory".
 */
NOVA_API nova_status nova_error_context(nova_status status, const char *file, uint32_t line, const char *func,
                                        const char *fmt, ...) NOVA_PRINTF(5, 6);

/* -------------------------------------------------------------------------- */
/* Inspection                                                                 */
/* -------------------------------------------------------------------------- */

/** The calling thread's error record. Never NULL. See nova_error_info. */
NOVA_API const nova_error_info *nova_error_last(void);

/** Shorthand for nova_error_last()->status. */
NOVA_API nova_status nova_error_last_status(void);

/** Shorthand for nova_error_last()->message. Never NULL ("" when no error). */
NOVA_API const char *nova_error_last_message(void);

/** Reset the calling thread's record to "no error". */
NOVA_API void nova_error_clear(void);

/** Flags for nova_error_format() / nova_error_print(). */
typedef enum nova_error_format_flags {
    NOVA_ERROR_FORMAT_MESSAGE = 0,     /**< "NOVA_ERR_X: message" only. */
    NOVA_ERROR_FORMAT_LOCATION = 1u << 0, /**< Append origin "(at file:line in func)". */
    NOVA_ERROR_FORMAT_TRACE = 1u << 1, /**< Append propagation frames, one per line. */
    NOVA_ERROR_FORMAT_STACK = 1u << 2, /**< Append the native stack, one frame per line. */
    NOVA_ERROR_FORMAT_ALL = 0x7u
} nova_error_format_flags;

/**
 * Format the calling thread's error record.
 *
 * Follows snprintf semantics: writes at most @p size bytes including the
 * terminating NUL (buf may be NULL when size is 0) and returns the length the
 * full text would have, so callers can size a buffer exactly.
 */
NOVA_API size_t nova_error_format(char *buf, size_t size, unsigned flags);

/** Write nova_error_format() output plus a newline to @p stream (NULL = stderr). */
NOVA_API void nova_error_print(FILE *stream, unsigned flags);

/* -------------------------------------------------------------------------- */
/* Stack traces                                                               */
/* -------------------------------------------------------------------------- */

/** @return true if this build can capture native stack traces. */
NOVA_API bool nova_stacktrace_supported(void);

/**
 * Enable or disable stack capture when errors are raised in the CALLING
 * THREAD (default: disabled, because capturing costs a few microseconds).
 * The initial value for every thread is taken from the NOVA_STACKTRACE
 * environment variable ("1", "true", "yes" or "on" enables it).
 * @return NOVA_ERR_UNSUPPORTED if enabling is requested but not supported.
 */
NOVA_API nova_status nova_error_set_stack_capture(bool enabled);

/** @return whether stack capture is enabled for the calling thread. */
NOVA_API bool nova_error_stack_capture(void);

/**
 * Capture the calling thread's stack.
 * @param frames  Output array of return addresses.
 * @param max     Capacity of @p frames.
 * @param skip    Number of innermost frames to omit (the call to this
 *                function itself is always omitted).
 * @return Number of frames stored (0 when unsupported).
 */
NOVA_API size_t nova_stacktrace_capture(void **frames, size_t max, size_t skip);

/**
 * Describe a code address as "symbol+0xoff (module)" where possible.
 * On Windows the form is "module+0xoffset", which can be resolved offline
 * against the module's PDB. Formatting follows snprintf semantics.
 * @return NOVA_ERR_NOT_FOUND if nothing is known about the address (buf
 *         then contains the raw address), NOVA_ERR_BUFFER_TOO_SMALL if
 *         output was truncated, NOVA_ERR_INVALID_ARGUMENT for buf==NULL/size==0.
 */
NOVA_API nova_status nova_stacktrace_describe(const void *address, char *buf, size_t size);

/* -------------------------------------------------------------------------- */
/* Fatal errors                                                               */
/* -------------------------------------------------------------------------- */

#if defined(__cplusplus) && __cplusplus >= 201103L
#  define NOVA_NORETURN [[noreturn]]
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
#  define NOVA_NORETURN _Noreturn
#elif defined(_MSC_VER)
#  define NOVA_NORETURN __declspec(noreturn)
#else
#  define NOVA_NORETURN
#endif

/**
 * Print a diagnostic (message, location and, where supported, the current
 * stack) to stderr and abort the process. For unrecoverable programming
 * errors only; never called by the library for recoverable conditions.
 */
NOVA_NORETURN NOVA_API void nova_panic(const char *file, uint32_t line, const char *func, const char *fmt, ...)
    NOVA_PRINTF(4, 5);

/* -------------------------------------------------------------------------- */
/* Convenience macros                                                         */
/* -------------------------------------------------------------------------- */

#define NOVA_LINE_ ((uint32_t)__LINE__)

/** Raise an error with a printf-style message: return NOVA_ERROR(NOVA_ERR_PARSE, "bad token '%c'", c); */
#define NOVA_ERROR(status, ...) nova_error_set((status), __FILE__, NOVA_LINE_, NOVA_FUNC, __VA_ARGS__)

/** Raise an error from an errno value: return NOVA_ERROR_ERRNO(errno, "open '%s'", path); */
#define NOVA_ERROR_ERRNO(errnum, ...) nova_error_set_errno((errnum), __FILE__, NOVA_LINE_, NOVA_FUNC, __VA_ARGS__)

/** Raise an error from a Windows error code. */
#define NOVA_ERROR_WIN32(code, ...) nova_error_set_win32((code), __FILE__, NOVA_LINE_, NOVA_FUNC, __VA_ARGS__)

/** Evaluate a nova_status expression and return it from the current function on failure. */
#define NOVA_TRY(expr)                                                                \
    do {                                                                              \
        nova_status nova_try_status_ = (expr);                                        \
        if (NOVA_UNLIKELY(nova_try_status_ != NOVA_OK)) {                             \
            return nova_error_trace(nova_try_status_, __FILE__, NOVA_LINE_, NOVA_FUNC); \
        }                                                                             \
    } while (0)

/** Like NOVA_TRY but adds a printf-style context message on failure. */
#define NOVA_TRY_CTX(expr, ...)                                                                    \
    do {                                                                                           \
        nova_status nova_try_status_ = (expr);                                                     \
        if (NOVA_UNLIKELY(nova_try_status_ != NOVA_OK)) {                                          \
            return nova_error_context(nova_try_status_, __FILE__, NOVA_LINE_, NOVA_FUNC, __VA_ARGS__); \
        }                                                                                          \
    } while (0)

/** Return NOVA_ERR_INVALID_ARGUMENT (with the failed condition as message) unless cond holds. */
#define NOVA_CHECK_ARG(cond)                                                                        \
    do {                                                                                            \
        if (NOVA_UNLIKELY(!(cond))) {                                                               \
            return nova_error_set(NOVA_ERR_INVALID_ARGUMENT, __FILE__, NOVA_LINE_, NOVA_FUNC,       \
                                  "invalid argument: %s", #cond);                                   \
        }                                                                                           \
    } while (0)

/** Abort with a diagnostic unless cond holds. Always enabled (also with NDEBUG). */
#define NOVA_ASSERT(cond)                                                              \
    do {                                                                               \
        if (NOVA_UNLIKELY(!(cond))) {                                                  \
            nova_panic(__FILE__, NOVA_LINE_, NOVA_FUNC, "assertion failed: %s", #cond); \
        }                                                                              \
    } while (0)

/** Like NOVA_ASSERT, but compiled out when NDEBUG is defined. */
#if defined(NDEBUG)
#  define NOVA_DEBUG_ASSERT(cond) ((void)0)
#else
#  define NOVA_DEBUG_ASSERT(cond) NOVA_ASSERT(cond)
#endif

NOVA_END_DECLS

#endif /* NOVADEV_ERRORS_H */
