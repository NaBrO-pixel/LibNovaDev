# Module: core (`<novadev/core.h>`)

The foundation of the library. Always built.

Contents: [version](#version) · [platform detection](#platform-and-compiler-detection) ·
[macros](#language-helpers) · [checked arithmetic](#checked-arithmetic) ·
[status codes](#status-codes) · [platform query](#runtime-platform-information) ·
[allocators](#allocators) · [configuration](#configuration)

---

## Version

| Macro / function | Description |
|---|---|
| `NOVA_VERSION_MAJOR`, `_MINOR`, `_PATCH` | Version of the headers. |
| `NOVA_VERSION` | Encoded header version, `NOVA_VERSION_ENCODE(maj, min, patch)` = `0xMMmmpppp`; comparable with `<`. |
| `NOVA_VERSION_STRING` | `"MAJOR.MINOR.PATCH"` literal. |
| `uint32_t nova_version(void)` | Encoded version of the **linked** library. |
| `const char *nova_version_string(void)` | Version string of the linked library (static storage). |
| `bool nova_version_compatible(uint32_t header_version)` | Call as `nova_version_compatible(NOVA_VERSION)` at start-up to detect a header/library mismatch. Pre-1.0 requires equal major and minor; from 1.0, equal major and library ≥ headers. |

## Platform and compiler detection

Exactly one OS family macro is defined to 1:

| Macro | Target | `NOVA_OS_NAME` |
|---|---|---|
| `NOVA_OS_WINDOWS` | Windows (MSVC, MinGW, clang-cl) | `"windows"` |
| `NOVA_OS_DARWIN` (+ `NOVA_OS_MACOS` on macOS) | Apple platforms | `"macos"` / `"darwin"` |
| `NOVA_OS_LINUX` | Linux | `"linux"` |
| `NOVA_OS_FREEBSD`, `NOVA_OS_NETBSD`, `NOVA_OS_OPENBSD` | BSDs | `"freebsd"`, ... |
| `NOVA_OS_UNIX_OTHER` | other Unix | `"unix"` |

Also: `NOVA_OS_POSIX` (every non-Windows target), `NOVA_OS_BSD_FAMILY`.

Compilers: `NOVA_COMPILER_CLANG`, `NOVA_COMPILER_GCC`, `NOVA_COMPILER_MSVC`
(checked in that order, since Clang also defines `__GNUC__` and clang-cl
defines `_MSC_VER`), `NOVA_COMPILER_NAME`, `NOVA_COMPILER_VERSION`
(`major*10000 + minor*100 + patch`), `NOVA_COMPILER_GNUC_COMPATIBLE`.

Architecture: `NOVA_ARCH_X86_64`, `NOVA_ARCH_X86`, `NOVA_ARCH_ARM64`,
`NOVA_ARCH_ARM`, `NOVA_ARCH_RISCV64`, `NOVA_ARCH_PPC64`, `NOVA_ARCH_S390X`,
`NOVA_ARCH_WASM`, `NOVA_ARCH_NAME`, `NOVA_POINTER_BITS` (32/64),
`NOVA_LITTLE_ENDIAN` or `NOVA_BIG_ENDIAN`.

## Language helpers

| Macro | Purpose |
|---|---|
| `NOVA_API` | Export/import annotation (handled for you; define `NOVA_STATIC` when consuming the static library on Windows — the CMake target and `novadev-static.pc` do it). |
| `NOVA_BEGIN_DECLS` / `NOVA_END_DECLS` | `extern "C"` wrappers. |
| `NOVA_NODISCARD` | Warn if the return value is ignored. |
| `NOVA_PRINTF(fmt, args)` | printf format checking. |
| `NOVA_DEPRECATED(msg)` | Deprecation attribute. |
| `NOVA_LIKELY(x)` / `NOVA_UNLIKELY(x)` | Branch hints. |
| `NOVA_INLINE` | `static inline` in C, `inline` in C++. |
| `NOVA_UNUSED(x)` | Silence unused warnings. |
| `NOVA_STATIC_ASSERT(cond, msg)` | Compile-time assertion (C and C++). |
| `NOVA_ALIGNOF(type)` | Alignment of a type. |
| `NOVA_ARRAY_SIZE(a)` | Element count of a true array. |
| `NOVA_MIN`, `NOVA_MAX`, `NOVA_CLAMP` | (arguments may be evaluated twice) |
| `NOVA_CONTAINER_OF(ptr, type, member)` | Enclosing struct from a member pointer. |
| `NOVA_STRINGIFY(x)` | Stringify after expansion. |
| `NOVA_FUNC` | Current function name. |

## Checked arithmetic

Header-inline, return `true` **on overflow**:

```c
bool nova_size_add_overflow(size_t a, size_t b, size_t *out);
bool nova_size_mul_overflow(size_t a, size_t b, size_t *out);
bool nova_size_align_up(size_t x, size_t align /* power of two */, size_t *out);
bool nova_is_power_of_two(size_t x);   /* false for 0 */
```

## Status codes

`nova_status` is an enum; `NOVA_OK == 0`, errors are positive and grouped:

| Range | Group | Codes |
|---|---|---|
| 1–15 | generic | `UNKNOWN`, `INVALID_ARGUMENT`, `OUT_OF_MEMORY`, `OUT_OF_RANGE`, `OVERFLOW`, `NOT_FOUND`, `ALREADY_EXISTS`, `PERMISSION_DENIED`, `UNSUPPORTED`, `INVALID_STATE`, `BUFFER_TOO_SMALL`, `PARSE`, `ENCODING`, `LIMIT_EXCEEDED`, `INTEGRITY` |
| 20–26 | flow control | `END_OF_STREAM`, `TIMEOUT`, `WOULD_BLOCK`, `INTERRUPTED`, `CANCELLED`, `BUSY`, `DEADLOCK` |
| 40–49 | I/O | `IO`, `IS_DIRECTORY`, `NOT_DIRECTORY`, `NOT_EMPTY`, `NO_SPACE`, `READ_ONLY`, `TOO_MANY_OPEN_FILES`, `NAME_TOO_LONG`, `CROSS_DEVICE`, `BROKEN_PIPE` |
| 60–70 | network | `CONNECTION_REFUSED`, `CONNECTION_RESET`, `CONNECTION_ABORTED`, `NOT_CONNECTED`, `ADDRESS_IN_USE`, `ADDRESS_UNAVAILABLE`, `NETWORK_UNREACHABLE`, `HOST_UNREACHABLE`, `HOST_NOT_FOUND`, `PROTOCOL`, `TLS` |
| 80 | security | `CRYPTO` |

(all prefixed `NOVA_ERR_`). The numbers are a stable part of the ABI.

| Function | Description |
|---|---|
| `const char *nova_status_name(nova_status)` | `"NOVA_ERR_NOT_FOUND"`; `"NOVA_ERR_UNRECOGNIZED"` for unknown values. Never NULL. |
| `const char *nova_status_describe(nova_status)` | `"not found"`. Never NULL. |
| `bool nova_status_is_valid(nova_status)` | Defined by this library version? |
| `bool nova_status_is_retryable(nova_status)` | `TIMEOUT`, `WOULD_BLOCK`, `INTERRUPTED`, `BUSY`. |
| `nova_status nova_status_from_errno(int)` | Map errno (0 → `NOVA_OK`, unknown → `NOVA_ERR_UNKNOWN`). |
| `nova_status nova_status_from_win32(uint32_t)` | Map `GetLastError()` / WSA codes; available on all platforms. |

## Runtime platform information

```c
typedef struct nova_platform_info {
    const char *os_name, *arch_name, *compiler_name;
    uint32_t compiler_version, pointer_bits;
    bool little_endian;
    uint32_t cpu_count;   /* online logical CPUs, >= 1 */
    size_t page_size;
    uint32_t features;    /* NOVA_FEATURE_STACKTRACE | NOVA_FEATURE_THREADS | NOVA_FEATURE_DEBUG */
} nova_platform_info;

nova_status nova_platform_query(nova_platform_info *out);
```

## Allocators

```c
typedef struct nova_allocator {
    void *(*alloc)(void *ctx, size_t size, size_t align);
    void *(*realloc)(void *ctx, void *ptr, size_t old_size, size_t new_size, size_t align); /* optional */
    void  (*free)(void *ctx, void *ptr, size_t size, size_t align);
    void  *ctx;
} nova_allocator;
```

Contract for implementers: `alloc` returns memory aligned to `align` (power of
two) or NULL, and is never called with size 0. `realloc` may be NULL; the
library then allocates, copies and frees. `free` receives exactly the size and
alignment the block was obtained with, which lets arena and pool allocators
avoid headers. The allocator must outlive every object using it.

| Function | Description |
|---|---|
| `const nova_allocator *nova_allocator_system(void)` | Thread-safe malloc-family allocator (immutable). Alignments above `NOVA_DEFAULT_ALIGNMENT` use `posix_memalign` / `_aligned_malloc`. |
| `void *nova_allocator_alloc(a, size, align)` | `a` NULL = system; `align` 0 = `NOVA_DEFAULT_ALIGNMENT`. NULL for size 0, non-power-of-two alignment, or failure. |
| `void *nova_allocator_calloc(a, count, size, align)` | Zeroed; overflow-checked. |
| `void *nova_allocator_realloc(a, ptr, old_size, new_size, align)` | `ptr` NULL → alloc; `new_size` 0 → free + NULL; failure → NULL, `ptr` still valid. |
| `void nova_allocator_free(a, ptr, size, align)` | NULL `ptr` is a no-op. |

Example — a counting allocator:

```c
typedef struct { size_t live; } counter;
static void *c_alloc(void *ctx, size_t n, size_t al) {
    void *p = nova_allocator_alloc(NULL, n, al);
    if (p) ((counter *)ctx)->live += n;
    return p;
}
static void c_free(void *ctx, void *p, size_t n, size_t al) {
    ((counter *)ctx)->live -= n;
    nova_allocator_free(NULL, p, n, al);
}
counter c = {0};
nova_allocator a = {c_alloc, NULL, c_free, &c};
nova_config *cfg;
nova_config_create(&cfg, &a);   /* every allocation of cfg goes through `a` */
```

## Configuration

`nova_config` is an ordered key/value store for application settings with
typed, validated access, INI parsing and environment import.

**Keys**: non-empty, characters `[A-Za-z0-9_.-]`, case-sensitive.
**Values**: valid UTF-8 without NUL bytes. Insertion order is preserved;
replacing a value keeps the key's position. Lookups are O(1) average
(hash index); removal is O(n).

**Thread safety**: concurrent reads are safe; modification needs external
synchronisation.

### Lifecycle

| Function | |
|---|---|
| `nova_config_create(nova_config **out, const nova_allocator *alloc)` | Create (alloc may be NULL). |
| `nova_config_destroy(cfg)` | Free everything. NULL-safe. |
| `nova_config_clear(cfg)` / `nova_config_count(cfg)` | |
| `nova_config_key_valid(key)` | Syntax check. |

### Setting

| Function | Notes |
|---|---|
| `nova_config_set(cfg, key, value)` | Copies key and value. |
| `nova_config_set_n(cfg, key, value, len)` | Value need not be NUL-terminated. |
| `nova_config_set_int(cfg, key, int64_t)` | Stored as decimal text. |
| `nova_config_set_bool(cfg, key, bool)` | `"true"` / `"false"`. |
| `nova_config_set_double(cfg, key, double)` | Shortest round-trip form (`0.1` → `"0.1"`); rejects NaN/∞. Locale-independent. |
| `nova_config_remove(cfg, key)` | `NOVA_ERR_NOT_FOUND` if absent. |

Errors: `INVALID_ARGUMENT` (NULL, bad key, NUL in value), `ENCODING`
(invalid UTF-8), `OUT_OF_MEMORY`. A failed set leaves any previous value
intact.

### Getting

| Function | Accepted syntax / errors |
|---|---|
| `nova_config_get(cfg, key, const char **out)` | Borrowed pointer, valid until the key changes or cfg is destroyed. `NOT_FOUND`. |
| `nova_config_get_int(cfg, key, int64_t *out)` | `[+-]` then decimal, `0x`, `0o`, `0b`; `_` between digits. No whitespace. `PARSE`, `OUT_OF_RANGE`. |
| `nova_config_get_bool(cfg, key, bool *out)` | `true/yes/on/1`, `false/no/off/0`, ASCII case-insensitive. `PARSE`. |
| `nova_config_get_double(cfg, key, double *out)` | Decimal/exponent notation with `.`; no hex, `inf`, `nan`, whitespace. Overflow → `OUT_OF_RANGE`; underflow rounds to nearest. |
| `nova_config_get_string_or/int_or/bool_or/double_or(cfg, key, fallback)` | Fallback if absent or invalid; never touch the error record. |
| `nova_config_has(cfg, key)` | |
| `nova_config_foreach(cfg, fn, user_data)` | Insertion order; return `false` to stop. |
| `nova_config_entry_at(cfg, index, &key, &value)` | Index-based iteration. |

### INI parsing

```c
nova_status nova_config_parse(nova_config *cfg, const char *text, size_t len, nova_config_parse_error *err);
nova_status nova_config_load_file(nova_config *cfg, const char *utf8_path, nova_config_parse_error *err);
```

```ini
# comment            ; also a comment
name = value         # inline comment needs whitespace before '#' or ';'
url = http://x/a#b   # '#' not preceded by whitespace is part of the value
[server]             # keys below become server.<key>
port = 8080
[log.file]
path = "C:\\logs\\app.log"      # quoted: \" \\ \n \t \r \uXXXX
banner = "  spaces kept  "
[]                   # back to no prefix
```

Rules: LF or CRLF line endings; a UTF-8 BOM is skipped; input must be valid
UTF-8 without NUL; later duplicates replace earlier values. On error the
function returns `NOVA_ERR_PARSE` (or `ENCODING`), fills `err->line` /
`err->column` (1-based; columns are bytes) and records a message such as
`"line 3, column 5: expected '=' after key"`. Entries parsed before the error
remain set. `nova_config_load_file` adds the path as error context.

### Environment import

```c
nova_status nova_config_load_env(nova_config *cfg, const char *prefix, size_t *imported);
```

`MYAPP_LOG__FILE_PATH=/x` with prefix `"MYAPP_"` becomes `log.file_path =
/x` (prefix stripped, lower-cased, `__` → `.`). Invalid keys and non-UTF-8
values are skipped. Prefix matching is case-sensitive except on Windows.
Must not race with `setenv`/`putenv` in other threads (a C library
limitation).

### Typical layering

```c
nova_config_set_int(cfg, "server.port", 8080);               /* defaults   */
st = nova_config_load_file(cfg, "app.ini", &where);           /* file       */
if (st != NOVA_OK && st != NOVA_ERR_NOT_FOUND) { /* report */ }
nova_config_load_env(cfg, "MYAPP_", NULL);                    /* overrides  */
```

See `examples/configuration.c`.
