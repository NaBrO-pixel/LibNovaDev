/*
 * libNovaDev - core.h
 *
 * Foundation of the library: version information, platform and compiler
 * detection, common macros and types, standardised status codes, the
 * allocator interface and runtime configuration objects.
 *
 * Every other libNovaDev header includes this one.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef NOVADEV_CORE_H
#define NOVADEV_CORE_H

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ========================================================================== */
/* Version                                                                    */
/* ========================================================================== */

/* The version macros below are the single source of truth for the library
 * version. The build systems read them; scripts/check_version.py verifies
 * that meson.build and CHANGELOG.md agree. */
#define NOVA_VERSION_MAJOR 0
#define NOVA_VERSION_MINOR 1
#define NOVA_VERSION_PATCH 0

#define NOVA_STRINGIFY_(x) #x
/** Turn a macro argument into a string literal after macro expansion. */
#define NOVA_STRINGIFY(x) NOVA_STRINGIFY_(x)

/** Encode a version triple as a single comparable integer (0xMMmmpppp). */
#define NOVA_VERSION_ENCODE(major, minor, patch) \
    ((((uint32_t)(major) & 0xFFu) << 24) | (((uint32_t)(minor) & 0xFFu) << 16) | ((uint32_t)(patch) & 0xFFFFu))

/** Version of the headers being compiled against. */
#define NOVA_VERSION NOVA_VERSION_ENCODE(NOVA_VERSION_MAJOR, NOVA_VERSION_MINOR, NOVA_VERSION_PATCH)

/** "MAJOR.MINOR.PATCH" for the headers being compiled against. */
#define NOVA_VERSION_STRING \
    NOVA_STRINGIFY(NOVA_VERSION_MAJOR) "." NOVA_STRINGIFY(NOVA_VERSION_MINOR) "." NOVA_STRINGIFY(NOVA_VERSION_PATCH)

/* ========================================================================== */
/* Operating system detection                                                 */
/* Exactly one NOVA_OS_* family macro is defined to 1.                        */
/* ========================================================================== */

#if defined(_WIN32)
#  define NOVA_OS_WINDOWS 1
#  define NOVA_OS_NAME "windows"
#elif defined(__APPLE__) && defined(__MACH__)
#  include <TargetConditionals.h>
#  define NOVA_OS_DARWIN 1
#  if defined(TARGET_OS_OSX) && TARGET_OS_OSX
#    define NOVA_OS_MACOS 1
#    define NOVA_OS_NAME "macos"
#  else
#    define NOVA_OS_NAME "darwin"
#  endif
#elif defined(__linux__)
#  define NOVA_OS_LINUX 1
#  define NOVA_OS_NAME "linux"
#elif defined(__FreeBSD__)
#  define NOVA_OS_FREEBSD 1
#  define NOVA_OS_NAME "freebsd"
#elif defined(__NetBSD__)
#  define NOVA_OS_NETBSD 1
#  define NOVA_OS_NAME "netbsd"
#elif defined(__OpenBSD__)
#  define NOVA_OS_OPENBSD 1
#  define NOVA_OS_NAME "openbsd"
#elif defined(__unix__) || defined(__unix)
#  define NOVA_OS_UNIX_OTHER 1
#  define NOVA_OS_NAME "unix"
#else
#  error "libNovaDev: unsupported operating system"
#endif

#if !defined(NOVA_OS_WINDOWS)
/** Defined to 1 on every POSIX-like target (Linux, macOS, BSDs). */
#  define NOVA_OS_POSIX 1
#endif

#if defined(NOVA_OS_FREEBSD) || defined(NOVA_OS_NETBSD) || defined(NOVA_OS_OPENBSD) || defined(NOVA_OS_DARWIN)
#  define NOVA_OS_BSD_FAMILY 1
#endif

/* ========================================================================== */
/* Compiler detection                                                         */
/* NOVA_COMPILER_VERSION is encoded as major*10000 + minor*100 + patch.       */
/* Clang is checked before GCC because Clang also defines __GNUC__.           */
/* ========================================================================== */

#if defined(__clang__)
#  define NOVA_COMPILER_CLANG 1
#  define NOVA_COMPILER_NAME "clang"
#  define NOVA_COMPILER_VERSION (__clang_major__ * 10000 + __clang_minor__ * 100 + __clang_patchlevel__)
#elif defined(_MSC_VER)
#  define NOVA_COMPILER_MSVC 1
#  define NOVA_COMPILER_NAME "msvc"
   /* _MSC_FULL_VER is e.g. 193933523 -> 19.39.33523; keep major.minor. */
#  define NOVA_COMPILER_VERSION ((_MSC_VER / 100) * 10000 + (_MSC_VER % 100) * 100)
#elif defined(__GNUC__)
#  define NOVA_COMPILER_GCC 1
#  define NOVA_COMPILER_NAME "gcc"
#  define NOVA_COMPILER_VERSION (__GNUC__ * 10000 + __GNUC_MINOR__ * 100 + __GNUC_PATCHLEVEL__)
#else
#  define NOVA_COMPILER_UNKNOWN 1
#  define NOVA_COMPILER_NAME "unknown"
#  define NOVA_COMPILER_VERSION 0
#endif

#if defined(__GNUC__) || defined(__clang__)
/** Defined when the compiler understands GNU C extensions (GCC, Clang). */
#  define NOVA_COMPILER_GNUC_COMPATIBLE 1
#endif

/* ========================================================================== */
/* Architecture and data model                                                */
/* ========================================================================== */

#if defined(__x86_64__) || defined(_M_X64) || defined(_M_AMD64)
#  define NOVA_ARCH_X86_64 1
#  define NOVA_ARCH_NAME "x86_64"
#elif defined(__i386__) || defined(_M_IX86)
#  define NOVA_ARCH_X86 1
#  define NOVA_ARCH_NAME "x86"
#elif defined(__aarch64__) || defined(_M_ARM64)
#  define NOVA_ARCH_ARM64 1
#  define NOVA_ARCH_NAME "arm64"
#elif defined(__arm__) || defined(_M_ARM)
#  define NOVA_ARCH_ARM 1
#  define NOVA_ARCH_NAME "arm"
#elif defined(__riscv) && defined(__riscv_xlen) && (__riscv_xlen == 64)
#  define NOVA_ARCH_RISCV64 1
#  define NOVA_ARCH_NAME "riscv64"
#elif defined(__powerpc64__) || defined(__ppc64__)
#  define NOVA_ARCH_PPC64 1
#  define NOVA_ARCH_NAME "ppc64"
#elif defined(__s390x__)
#  define NOVA_ARCH_S390X 1
#  define NOVA_ARCH_NAME "s390x"
#elif defined(__wasm__)
#  define NOVA_ARCH_WASM 1
#  define NOVA_ARCH_NAME "wasm"
#else
#  define NOVA_ARCH_UNKNOWN 1
#  define NOVA_ARCH_NAME "unknown"
#endif

#if UINTPTR_MAX == 0xFFFFFFFFFFFFFFFFu
#  define NOVA_POINTER_BITS 64
#elif UINTPTR_MAX == 0xFFFFFFFFu
#  define NOVA_POINTER_BITS 32
#else
#  error "libNovaDev: unsupported pointer width"
#endif

/* Byte order. NOVA_LITTLE_ENDIAN or NOVA_BIG_ENDIAN is defined to 1. */
#if defined(__BYTE_ORDER__) && defined(__ORDER_LITTLE_ENDIAN__) && (__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__)
#  define NOVA_LITTLE_ENDIAN 1
#elif defined(__BYTE_ORDER__) && defined(__ORDER_BIG_ENDIAN__) && (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
#  define NOVA_BIG_ENDIAN 1
#elif defined(NOVA_OS_WINDOWS) || defined(NOVA_ARCH_X86_64) || defined(NOVA_ARCH_X86)
#  define NOVA_LITTLE_ENDIAN 1
#else
#  error "libNovaDev: cannot determine byte order"
#endif

/* ========================================================================== */
/* Language helpers                                                           */
/* ========================================================================== */

#ifdef __cplusplus
#  define NOVA_BEGIN_DECLS extern "C" {
#  define NOVA_END_DECLS }
#else
#  define NOVA_BEGIN_DECLS
#  define NOVA_END_DECLS
#endif

/* Symbol visibility / export.
 *  - Building the shared library: NOVA_BUILDING_SHARED is defined by the build.
 *  - Consuming the static library on Windows: define NOVA_STATIC (the CMake
 *    target and pkg-config file for the static library do this for you). */
#if defined(NOVA_OS_WINDOWS) || defined(__CYGWIN__)
#  if defined(NOVA_STATIC) || defined(NOVA_BUILDING_STATIC)
#    define NOVA_API
#  elif defined(NOVA_BUILDING_SHARED)
#    define NOVA_API __declspec(dllexport)
#  else
#    define NOVA_API __declspec(dllimport)
#  endif
#elif defined(NOVA_COMPILER_GNUC_COMPATIBLE)
#  define NOVA_API __attribute__((visibility("default")))
#else
#  define NOVA_API
#endif

#if defined(__has_attribute)
#  define NOVA_HAS_ATTRIBUTE(x) __has_attribute(x)
#else
#  define NOVA_HAS_ATTRIBUTE(x) 0
#endif

/** Function attribute: warn when the caller discards the return value. */
#if defined(__cplusplus) && __cplusplus >= 201703L
#  define NOVA_NODISCARD [[nodiscard]]
#elif NOVA_HAS_ATTRIBUTE(warn_unused_result)
#  define NOVA_NODISCARD __attribute__((warn_unused_result))
#elif defined(_MSC_VER) && defined(_Check_return_)
#  define NOVA_NODISCARD _Check_return_
#else
#  define NOVA_NODISCARD
#endif

/** Function attribute: printf-style format checking. The library always
 *  formats with a C99-conforming printf (on MinGW it is built with
 *  __USE_MINGW_ANSI_STDIO), so %zu, %lld etc. are accepted everywhere. */
#if NOVA_HAS_ATTRIBUTE(format) && defined(__MINGW32__) && !defined(__clang__)
#  define NOVA_PRINTF(fmt_index, args_index) __attribute__((format(gnu_printf, fmt_index, args_index)))
#elif NOVA_HAS_ATTRIBUTE(format)
#  define NOVA_PRINTF(fmt_index, args_index) __attribute__((format(printf, fmt_index, args_index)))
#else
#  define NOVA_PRINTF(fmt_index, args_index)
#endif

/** Function attribute: mark an API as deprecated. */
#if defined(_MSC_VER)
#  define NOVA_DEPRECATED(msg) __declspec(deprecated(msg))
#elif NOVA_HAS_ATTRIBUTE(deprecated)
#  define NOVA_DEPRECATED(msg) __attribute__((deprecated(msg)))
#else
#  define NOVA_DEPRECATED(msg)
#endif

/** Branch prediction hints. Use sparingly and only on measured hot paths. */
#if defined(NOVA_COMPILER_GNUC_COMPATIBLE)
#  define NOVA_LIKELY(x) __builtin_expect(!!(x), 1)
#  define NOVA_UNLIKELY(x) __builtin_expect(!!(x), 0)
#else
#  define NOVA_LIKELY(x) (x)
#  define NOVA_UNLIKELY(x) (x)
#endif

/** Inline function definitions in headers. */
#if defined(__cplusplus)
#  define NOVA_INLINE inline
#else
#  define NOVA_INLINE static inline
#endif

/** Silence "unused" warnings for a variable or parameter. */
#define NOVA_UNUSED(x) ((void)(x))

/** Compile-time assertion usable at file and block scope in C and C++. */
#if defined(__cplusplus)
#  define NOVA_STATIC_ASSERT(cond, msg) static_assert(cond, msg)
#else
#  define NOVA_STATIC_ASSERT(cond, msg) _Static_assert(cond, msg)
#endif

/** Alignment of a type. */
#if defined(__cplusplus)
#  define NOVA_ALIGNOF(type) alignof(type)
#else
#  define NOVA_ALIGNOF(type) _Alignof(type)
#endif

/** Number of elements in a true array (not a pointer). */
#define NOVA_ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

/** Minimum / maximum. Arguments may be evaluated twice. */
#define NOVA_MIN(a, b) ((a) < (b) ? (a) : (b))
#define NOVA_MAX(a, b) ((a) > (b) ? (a) : (b))
#define NOVA_CLAMP(x, lo, hi) NOVA_MIN(NOVA_MAX((x), (lo)), (hi))

/** Obtain a pointer to the enclosing structure from a pointer to a member. */
#define NOVA_CONTAINER_OF(ptr, type, member) ((type *)(void *)((char *)(ptr) - offsetof(type, member)))

/** Source location helpers used by error and logging macros. */
#if defined(__cplusplus) || (defined(__STDC_VERSION__) && __STDC_VERSION__ >= 199901L) || defined(_MSC_VER)
#  define NOVA_FUNC __func__
#else
#  define NOVA_FUNC "?"
#endif

/* ========================================================================== */
/* Checked arithmetic                                                         */
/* All return true when the operation OVERFLOWED (result is then unspecified  */
/* but always written, never UB).                                             */
/* ========================================================================== */

/** @return true if a + b overflows size_t; otherwise stores the sum. */
NOVA_INLINE bool nova_size_add_overflow(size_t a, size_t b, size_t *out)
{
#if defined(NOVA_COMPILER_GNUC_COMPATIBLE)
    return __builtin_add_overflow(a, b, out);
#else
    *out = a + b; /* unsigned wrap-around is well defined */
    return *out < a;
#endif
}

/** @return true if a * b overflows size_t; otherwise stores the product. */
NOVA_INLINE bool nova_size_mul_overflow(size_t a, size_t b, size_t *out)
{
#if defined(NOVA_COMPILER_GNUC_COMPATIBLE)
    return __builtin_mul_overflow(a, b, out);
#else
    *out = a * b;
    return a != 0 && *out / a != b;
#endif
}

/** @return true if x is a non-zero power of two. */
NOVA_INLINE bool nova_is_power_of_two(size_t x)
{
    return x != 0 && (x & (x - 1)) == 0;
}

/** "No position" / "not found" result of index-returning functions. */
#define NOVA_NPOS ((size_t)-1)

/** Round x up to a multiple of align (a power of two).
 *  @return true on overflow. */
NOVA_INLINE bool nova_size_align_up(size_t x, size_t align, size_t *out)
{
    size_t tmp;
    if (nova_size_add_overflow(x, align - 1, &tmp)) {
        return true;
    }
    *out = tmp & ~(align - 1);
    return false;
}

NOVA_BEGIN_DECLS

/* ========================================================================== */
/* Status codes                                                               */
/* ========================================================================== */

/**
 * Result of every fallible libNovaDev operation.
 *
 * NOVA_OK is zero; every error is a positive value. Numeric values are part
 * of the stable ABI: they are never renumbered or reused. New codes are only
 * ever appended. Applications may switch on the values directly.
 *
 * Functions that can fail return nova_status and deliver results through
 * out-parameters. Out-parameters are left unmodified on failure unless the
 * function's documentation says otherwise.
 */
typedef enum nova_status {
    NOVA_OK = 0,                       /**< Success. */

    /* Generic */
    NOVA_ERR_UNKNOWN = 1,              /**< Unclassified failure. */
    NOVA_ERR_INVALID_ARGUMENT = 2,     /**< An argument was NULL, malformed or out of its domain. */
    NOVA_ERR_OUT_OF_MEMORY = 3,        /**< Memory allocation failed. */
    NOVA_ERR_OUT_OF_RANGE = 4,         /**< Index or value outside the permitted range. */
    NOVA_ERR_OVERFLOW = 5,             /**< Arithmetic or size overflow. */
    NOVA_ERR_NOT_FOUND = 6,            /**< Requested item does not exist. */
    NOVA_ERR_ALREADY_EXISTS = 7,       /**< Item already exists. */
    NOVA_ERR_PERMISSION_DENIED = 8,    /**< Operation not permitted. */
    NOVA_ERR_UNSUPPORTED = 9,          /**< Not supported on this platform or build. */
    NOVA_ERR_INVALID_STATE = 10,       /**< Object is not in a state that allows the operation. */
    NOVA_ERR_BUFFER_TOO_SMALL = 11,    /**< Caller-supplied buffer is too small. */
    NOVA_ERR_PARSE = 12,               /**< Malformed input / syntax error. */
    NOVA_ERR_ENCODING = 13,            /**< Invalid text encoding (e.g. bad UTF-8). */
    NOVA_ERR_LIMIT_EXCEEDED = 14,      /**< A configured or hard limit was exceeded. */
    NOVA_ERR_INTEGRITY = 15,           /**< Checksum or integrity verification failed. */

    /* Flow control */
    NOVA_ERR_END_OF_STREAM = 20,       /**< No more data. */
    NOVA_ERR_TIMEOUT = 21,             /**< Operation timed out. */
    NOVA_ERR_WOULD_BLOCK = 22,         /**< Non-blocking operation would block; retry later. */
    NOVA_ERR_INTERRUPTED = 23,         /**< Interrupted by a signal; retry. */
    NOVA_ERR_CANCELLED = 24,           /**< Operation was cancelled. */
    NOVA_ERR_BUSY = 25,                /**< Resource busy. */
    NOVA_ERR_DEADLOCK = 26,            /**< Operation would deadlock. */

    /* I/O and filesystem */
    NOVA_ERR_IO = 40,                  /**< Generic input/output error. */
    NOVA_ERR_IS_DIRECTORY = 41,        /**< Path is a directory. */
    NOVA_ERR_NOT_DIRECTORY = 42,       /**< Path component is not a directory. */
    NOVA_ERR_NOT_EMPTY = 43,           /**< Directory not empty. */
    NOVA_ERR_NO_SPACE = 44,            /**< No space left on device. */
    NOVA_ERR_READ_ONLY = 45,           /**< Read-only filesystem or object. */
    NOVA_ERR_TOO_MANY_OPEN_FILES = 46, /**< Per-process or system file limit reached. */
    NOVA_ERR_NAME_TOO_LONG = 47,       /**< Path or name too long. */
    NOVA_ERR_CROSS_DEVICE = 48,        /**< Operation cannot cross filesystems. */
    NOVA_ERR_BROKEN_PIPE = 49,         /**< Write to a pipe or socket with no reader. */

    /* Networking */
    NOVA_ERR_CONNECTION_REFUSED = 60,  /**< Remote host refused the connection. */
    NOVA_ERR_CONNECTION_RESET = 61,    /**< Connection reset by peer. */
    NOVA_ERR_CONNECTION_ABORTED = 62,  /**< Connection aborted locally. */
    NOVA_ERR_NOT_CONNECTED = 63,       /**< Socket is not connected. */
    NOVA_ERR_ADDRESS_IN_USE = 64,      /**< Address already in use. */
    NOVA_ERR_ADDRESS_UNAVAILABLE = 65, /**< Address not available. */
    NOVA_ERR_NETWORK_UNREACHABLE = 66, /**< Network unreachable. */
    NOVA_ERR_HOST_UNREACHABLE = 67,    /**< Host unreachable. */
    NOVA_ERR_HOST_NOT_FOUND = 68,      /**< Name resolution failed. */
    NOVA_ERR_PROTOCOL = 69,            /**< Protocol violation by the peer. */
    NOVA_ERR_TLS = 70,                 /**< TLS negotiation or verification failure. */

    /* Security */
    NOVA_ERR_CRYPTO = 80               /**< Cryptographic backend failure. */
} nova_status;

/**
 * Symbolic name of a status, e.g. "NOVA_ERR_OUT_OF_MEMORY".
 * @return A static string; "NOVA_ERR_UNRECOGNIZED" for unknown values. Never NULL.
 */
NOVA_API const char *nova_status_name(nova_status status);

/**
 * Human-readable description of a status, e.g. "out of memory".
 * @return A static string; never NULL.
 */
NOVA_API const char *nova_status_describe(nova_status status);

/** @return true if @p status is a value defined by this version of the library. */
NOVA_API bool nova_status_is_valid(nova_status status);

/**
 * @return true for transient conditions where retrying the same operation
 *         may succeed (TIMEOUT, WOULD_BLOCK, INTERRUPTED, BUSY).
 */
NOVA_API bool nova_status_is_retryable(nova_status status);

/** Map a C/POSIX errno value to the closest nova_status (0 maps to NOVA_OK). */
NOVA_API nova_status nova_status_from_errno(int errnum);

/**
 * Map a Windows system error code (GetLastError() or a WSA error) to the
 * closest nova_status. Available on every platform so that portable code
 * can call it; on non-Windows platforms only 0 maps to NOVA_OK.
 */
NOVA_API nova_status nova_status_from_win32(uint32_t code);

/* ========================================================================== */
/* Library version                                                            */
/* ========================================================================== */

/** Encoded version of the linked library (see NOVA_VERSION_ENCODE). */
NOVA_API uint32_t nova_version(void);

/** "MAJOR.MINOR.PATCH" of the linked library. Static string. */
NOVA_API const char *nova_version_string(void);

/**
 * Check that the linked library is compatible with the headers the caller
 * was compiled against. Call as nova_version_compatible(NOVA_VERSION).
 *
 * Before 1.0, compatibility requires identical major and minor versions and
 * a library patch level >= the header's. From 1.0 on, identical major
 * versions and a library minor.patch >= the header's.
 */
NOVA_API bool nova_version_compatible(uint32_t header_version);

/* ========================================================================== */
/* Runtime platform information                                               */
/* ========================================================================== */

/** Build features compiled into the library (bit flags). */
typedef enum nova_feature {
    NOVA_FEATURE_STACKTRACE = 1u << 0, /**< Native stack-trace capture. */
    NOVA_FEATURE_THREADS = 1u << 1,    /**< Thread-local error state and thread-safe internals. */
    NOVA_FEATURE_DEBUG = 1u << 2       /**< Library built without NDEBUG. */
} nova_feature;

/** Information about the running platform and how the library was built. */
typedef struct nova_platform_info {
    const char *os_name;       /**< Compile-time OS family, e.g. "linux". */
    const char *arch_name;     /**< Compile-time CPU architecture, e.g. "x86_64". */
    const char *compiler_name; /**< Compiler that built the library, e.g. "gcc". */
    uint32_t compiler_version; /**< major*10000 + minor*100 + patch. */
    uint32_t pointer_bits;     /**< 32 or 64. */
    bool little_endian;        /**< Byte order of the target. */
    uint32_t cpu_count;        /**< Online logical CPUs (>= 1). */
    size_t page_size;          /**< Virtual memory page size in bytes. */
    uint32_t features;         /**< Bitwise OR of nova_feature values. */
} nova_platform_info;

/**
 * Fill @p out with information about the running platform.
 * @return NOVA_ERR_INVALID_ARGUMENT if out is NULL, otherwise NOVA_OK.
 */
NOVA_API nova_status nova_platform_query(nova_platform_info *out);

/* ========================================================================== */
/* Allocator interface                                                        */
/* ========================================================================== */

/**
 * Custom allocator. Every libNovaDev object that allocates memory accepts an
 * optional `const nova_allocator *`; NULL selects the system allocator.
 * The allocator must outlive every object created with it.
 *
 * Contract for implementations:
 *  - alloc:   return a block of at least @p size bytes aligned to @p align
 *             (a power of two), or NULL on failure. size is never 0.
 *  - realloc: optional (may be NULL; the library then uses alloc+copy+free).
 *             Resize @p ptr from old_size to new_size preserving contents.
 *             On failure return NULL and leave the original block intact.
 *  - free:    release a block. ptr is never NULL; size and align are exactly
 *             the values used to obtain it. This lets arena and pool
 *             allocators avoid per-block headers.
 *  - ctx:     opaque pointer passed to every callback.
 *
 * Thread safety is the implementation's responsibility; the system allocator
 * is thread-safe.
 */
typedef struct nova_allocator {
    void *(*alloc)(void *ctx, size_t size, size_t align);
    void *(*realloc)(void *ctx, void *ptr, size_t old_size, size_t new_size, size_t align);
    void (*free)(void *ctx, void *ptr, size_t size, size_t align);
    void *ctx;
} nova_allocator;

/** Default alignment used when callers pass 0: the guaranteed alignment of
 *  malloc() (alignof(max_align_t); MSVC's C mode lacks max_align_t, where
 *  malloc guarantees 2 * sizeof(void *), i.e. 16 on 64-bit targets). */
#if defined(_MSC_VER) && !defined(__clang__) && !defined(__cplusplus)
#  define NOVA_DEFAULT_ALIGNMENT ((size_t)(2 * sizeof(void *)))
#else
#  define NOVA_DEFAULT_ALIGNMENT ((size_t)NOVA_ALIGNOF(max_align_t))
#endif

/** The process-wide system allocator (malloc family). Immutable; never NULL. */
NOVA_API const nova_allocator *nova_allocator_system(void);

/**
 * Allocate through @p a (NULL = system allocator).
 * @param align Power of two, or 0 for NOVA_DEFAULT_ALIGNMENT.
 * @return NULL if size is 0, align is invalid, or allocation fails.
 */
NOVA_NODISCARD NOVA_API void *nova_allocator_alloc(const nova_allocator *a, size_t size, size_t align);

/** Like nova_allocator_alloc() but the memory is zero-filled. */
NOVA_NODISCARD NOVA_API void *nova_allocator_calloc(const nova_allocator *a, size_t count, size_t size, size_t align);

/**
 * Resize a block. ptr == NULL behaves like alloc. new_size == 0 frees the
 * block and returns NULL. On failure returns NULL and @p ptr stays valid.
 */
NOVA_NODISCARD NOVA_API void *nova_allocator_realloc(const nova_allocator *a, void *ptr, size_t old_size,
                                                     size_t new_size, size_t align);

/** Free a block obtained from @p a. NULL ptr is a no-op. */
NOVA_API void nova_allocator_free(const nova_allocator *a, void *ptr, size_t size, size_t align);

/* ========================================================================== */
/* Configuration                                                              */
/* ========================================================================== */

/**
 * An ordered key/value store of configuration settings.
 *
 * Keys are non-empty strings of [A-Za-z0-9_.-]; lookups are case-sensitive.
 * Values are UTF-8 strings; typed accessors convert on access using
 * locale-independent rules. Iteration preserves insertion order; replacing
 * a value keeps the key's position.
 *
 * Settings can be loaded from INI-style text (nova_config_parse), files
 * (nova_config_load_file) and environment variables (nova_config_load_env).
 *
 * A nova_config is not internally synchronised: concurrent reads are safe,
 * but any modification requires external synchronisation.
 */
typedef struct nova_config nova_config;

/** Create an empty configuration. @p alloc may be NULL. Destroy with nova_config_destroy(). */
NOVA_NODISCARD NOVA_API nova_status nova_config_create(nova_config **out, const nova_allocator *alloc);

/** Destroy a configuration and every string it owns. NULL is a no-op. */
NOVA_API void nova_config_destroy(nova_config *cfg);

/** Remove every entry. */
NOVA_API void nova_config_clear(nova_config *cfg);

/** Number of entries. */
NOVA_API size_t nova_config_count(const nova_config *cfg);

/** @return true if @p key is a syntactically valid configuration key. */
NOVA_API bool nova_config_key_valid(const char *key);

/** Set @p key to a copy of the NUL-terminated string @p value (replacing any previous value). */
NOVA_NODISCARD NOVA_API nova_status nova_config_set(nova_config *cfg, const char *key, const char *value);

/** Set @p key to a copy of @p len bytes at @p value (which need not be NUL-terminated and must not contain NUL). */
NOVA_NODISCARD NOVA_API nova_status nova_config_set_n(nova_config *cfg, const char *key, const char *value,
                                                      size_t len);

NOVA_NODISCARD NOVA_API nova_status nova_config_set_int(nova_config *cfg, const char *key, int64_t value);
NOVA_NODISCARD NOVA_API nova_status nova_config_set_bool(nova_config *cfg, const char *key, bool value);
NOVA_NODISCARD NOVA_API nova_status nova_config_set_double(nova_config *cfg, const char *key, double value);

/** Remove @p key. @return NOVA_ERR_NOT_FOUND if absent. */
NOVA_API nova_status nova_config_remove(nova_config *cfg, const char *key);

/** @return true if @p key exists. */
NOVA_API bool nova_config_has(const nova_config *cfg, const char *key);

/**
 * Look up a string value. The returned pointer is owned by the configuration
 * and remains valid until the key is modified or removed or cfg is destroyed.
 * @return NOVA_ERR_NOT_FOUND if absent.
 */
NOVA_API nova_status nova_config_get(const nova_config *cfg, const char *key, const char **out);

/**
 * Parse a value as a signed 64-bit integer. Accepts optional sign, decimal,
 * or 0x/0X hexadecimal, 0o octal and 0b binary prefixes, and '_' digit
 * separators between digits. Surrounding whitespace is not permitted.
 * @return NOVA_ERR_NOT_FOUND, NOVA_ERR_PARSE or NOVA_ERR_OUT_OF_RANGE on failure.
 */
NOVA_API nova_status nova_config_get_int(const nova_config *cfg, const char *key, int64_t *out);

/**
 * Parse a value as a boolean: true/yes/on/1 or false/no/off/0, ASCII
 * case-insensitive. @return NOVA_ERR_NOT_FOUND or NOVA_ERR_PARSE on failure.
 */
NOVA_API nova_status nova_config_get_bool(const nova_config *cfg, const char *key, bool *out);

/**
 * Parse a value as a finite double using '.' as decimal separator regardless
 * of the C locale. @return NOVA_ERR_NOT_FOUND, NOVA_ERR_PARSE or
 * NOVA_ERR_OUT_OF_RANGE (overflow to infinity) on failure.
 */
NOVA_API nova_status nova_config_get_double(const nova_config *cfg, const char *key, double *out);

/** Convenience lookups returning @p fallback if the key is absent or invalid. */
NOVA_API const char *nova_config_get_string_or(const nova_config *cfg, const char *key, const char *fallback);
NOVA_API int64_t nova_config_get_int_or(const nova_config *cfg, const char *key, int64_t fallback);
NOVA_API bool nova_config_get_bool_or(const nova_config *cfg, const char *key, bool fallback);
NOVA_API double nova_config_get_double_or(const nova_config *cfg, const char *key, double fallback);

/**
 * Visit every entry in insertion order. Return false from the callback to
 * stop early. The configuration must not be modified during iteration.
 */
typedef bool (*nova_config_visit_fn)(void *user_data, const char *key, const char *value);
NOVA_API void nova_config_foreach(const nova_config *cfg, nova_config_visit_fn fn, void *user_data);

/**
 * Get the entry at position @p index (insertion order), for index-based
 * iteration. Pointers are valid until the configuration is modified.
 * @return NOVA_ERR_OUT_OF_RANGE if index >= count.
 */
NOVA_API nova_status nova_config_entry_at(const nova_config *cfg, size_t index, const char **key,
                                          const char **value);

/** Parse diagnostics: location of the first syntax error. */
typedef struct nova_config_parse_error {
    size_t line;   /**< 1-based line number, 0 if not applicable. */
    size_t column; /**< 1-based byte column, 0 if not applicable. */
} nova_config_parse_error;

/**
 * Merge INI-style text into @p cfg.
 *
 * Grammar (one statement per line, LF or CRLF line endings):
 *   - blank lines and lines starting with '#' or ';' are ignored
 *   - "[section]" sets a prefix: following keys become "section.key"
 *     ("[]" resets to no prefix); section names follow key rules
 *   - "key = value" (whitespace around key, '=' and value is trimmed)
 *   - a value may be double-quoted: "a \"b\" \\ \n \t \r é"
 *     (escapes: \" \\ \n \t \r and \uXXXX for BMP code points other
 *     than U+0000 and surrogates); text after the closing quote other than
 *     whitespace or a comment is an error
 *   - unquoted values end at an inline comment introduced by whitespace
 *     followed by '#' or ';'
 *   - a UTF-8 byte-order mark at the start is skipped
 *   - input must be valid UTF-8 and must not contain NUL bytes
 *
 * Duplicate keys: later values replace earlier ones. On error, entries parsed
 * before the error remain set, NOVA_ERR_PARSE (or ENCODING / OUT_OF_MEMORY)
 * is returned and @p err (optional) receives the location. The thread's error
 * context (errors.h) also carries a descriptive message.
 */
NOVA_NODISCARD NOVA_API nova_status nova_config_parse(nova_config *cfg, const char *text, size_t len,
                                                      nova_config_parse_error *err);

/** Read a UTF-8 file (path is UTF-8 on every platform) and parse it with nova_config_parse(). */
NOVA_NODISCARD NOVA_API nova_status nova_config_load_file(nova_config *cfg, const char *path,
                                                          nova_config_parse_error *err);

/**
 * Import environment variables whose names start with @p prefix (e.g.
 * "MYAPP_"; must be non-empty). The prefix is stripped, the remainder is
 * lower-cased and each "__" (double underscore) becomes '.', so
 * MYAPP_LOG__FILE_PATH becomes "log.file_path". Variables whose resulting
 * key is invalid, or whose value is not valid UTF-8, are skipped. Name
 * matching is case-sensitive, except on Windows where environment names are
 * case-insensitive. On Windows names and values are converted
 * from UTF-16 to UTF-8.
 *
 * Not safe to call while another thread modifies the environment
 * (setenv/putenv), as is true of the C library itself.
 *
 * @param imported optional; receives the number of variables imported.
 */
NOVA_NODISCARD NOVA_API nova_status nova_config_load_env(nova_config *cfg, const char *prefix, size_t *imported);

NOVA_END_DECLS

#endif /* NOVADEV_CORE_H */
