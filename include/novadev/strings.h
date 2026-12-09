/*
 * libNovaDev - strings.h
 *
 * Text handling:
 *
 *   - nova_strview: non-owning (pointer, length) views with comparison,
 *     searching, trimming, tokenising and number parsing;
 *   - nova_string:  owning, growable, always NUL-terminated byte strings that
 *     allocate through a nova_allocator;
 *   - bounded C-string helpers (copy/concat/format into fixed buffers that
 *     report truncation instead of hiding it);
 *   - UTF-8 validation, decoding, encoding, counting and UTF-16 conversion.
 *
 * Strings are byte sequences. Functions that interpret text say so: case
 * conversion and case-insensitive comparison are ASCII-only and
 * locale-independent; whitespace means the six ASCII space characters;
 * UTF-8 functions follow RFC 3629 (no overlongs, no surrogates,
 * <= U+10FFFF). Embedded NUL bytes are allowed in views and nova_string.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef NOVADEV_STRINGS_H
#define NOVADEV_STRINGS_H

#include <stdarg.h>

#include "core.h"

NOVA_BEGIN_DECLS

/** "Not found" result of the search functions. */
#define NOVA_NPOS ((size_t)-1)

/* ========================================================================== */
/* String views                                                               */
/* ========================================================================== */

/**
 * A read-only view of length bytes at data. data may be NULL only when
 * length is 0. A view does not own its bytes and is not NUL-terminated in
 * general: use the length, or print it with "%.*s" and NOVA_SV_ARG().
 */
typedef struct nova_strview {
    const char *data;
    size_t length;
} nova_strview;

/** View of a string literal (length computed at compile time). C only;
 *  in C++ use nova_sv_n(lit, sizeof(lit) - 1). */
#define NOVA_SV_LIT(lit) ((nova_strview){"" lit, sizeof(lit) - 1})

/** printf helper: printf("%.*s", NOVA_SV_ARG(v)). Views longer than INT_MAX
 *  are not printable this way. */
#define NOVA_SV_ARG(v) ((int)(v).length), ((v).data != NULL ? (v).data : "")

/** View of a NUL-terminated string (NULL gives the empty view). */
NOVA_API nova_strview nova_sv(const char *cstr);

/** View of n bytes at data (data NULL gives the empty view). */
NOVA_API nova_strview nova_sv_n(const char *data, size_t n);

NOVA_API bool nova_sv_is_empty(nova_strview v);

/** Byte-wise equality. */
NOVA_API bool nova_sv_equals(nova_strview a, nova_strview b);

/** ASCII case-insensitive equality. */
NOVA_API bool nova_sv_equals_icase(nova_strview a, nova_strview b);

/** Lexicographic byte comparison (memcmp order, shorter prefix first): <0, 0, >0. */
NOVA_API int nova_sv_compare(nova_strview a, nova_strview b);

/** Like nova_sv_compare() after ASCII lowercasing. */
NOVA_API int nova_sv_compare_icase(nova_strview a, nova_strview b);

NOVA_API bool nova_sv_starts_with(nova_strview v, nova_strview prefix);
NOVA_API bool nova_sv_ends_with(nova_strview v, nova_strview suffix);

/** Offset of the first occurrence of needle at or after from, or NOVA_NPOS.
 *  An empty needle matches at from (if from <= length). */
NOVA_API size_t nova_sv_find(nova_strview v, nova_strview needle, size_t from);

/** Offset of the last occurrence of needle, or NOVA_NPOS. */
NOVA_API size_t nova_sv_rfind(nova_strview v, nova_strview needle);

/** Offset of the first byte c at or after from, or NOVA_NPOS. */
NOVA_API size_t nova_sv_find_char(nova_strview v, char c, size_t from);

/** Offset of the last byte c, or NOVA_NPOS. */
NOVA_API size_t nova_sv_rfind_char(nova_strview v, char c);

/** Offset of the first byte that is one of the bytes in set, or NOVA_NPOS. */
NOVA_API size_t nova_sv_find_any(nova_strview v, nova_strview set, size_t from);

NOVA_API bool nova_sv_contains(nova_strview v, nova_strview needle);

/** Sub-view [pos, pos + len), clamped to the view (never out of bounds). */
NOVA_API nova_strview nova_sv_substr(nova_strview v, size_t pos, size_t len);

/** Remove leading and/or trailing ASCII whitespace. */
NOVA_API nova_strview nova_sv_trim(nova_strview v);
NOVA_API nova_strview nova_sv_trim_left(nova_strview v);
NOVA_API nova_strview nova_sv_trim_right(nova_strview v);

/** Remove prefix/suffix if present (returns v unchanged otherwise). */
NOVA_API nova_strview nova_sv_strip_prefix(nova_strview v, nova_strview prefix);
NOVA_API nova_strview nova_sv_strip_suffix(nova_strview v, nova_strview suffix);

/**
 * Tokeniser. Splits *rest at the first occurrence of delim: *token receives
 * the part before it and *rest the part after. When delim does not occur the
 * whole remainder becomes the token and *rest becomes NULL/0 (exhausted).
 * Empty tokens are reported (",a,,b" gives "", "a", "", "b").
 *
 *     nova_strview rest = nova_sv("a,b,c"), tok;
 *     while (nova_sv_split_next(&rest, NOVA_SV_LIT(","), &tok)) { ... }
 *
 * @return false once *rest is exhausted (no token produced). An empty delim
 *         yields the whole remainder as one token.
 */
NOVA_API bool nova_sv_split_next(nova_strview *rest, nova_strview delim, nova_strview *token);

/** Like nova_sv_split_next() with a single-byte delimiter. */
NOVA_API bool nova_sv_split_char_next(nova_strview *rest, char delim, nova_strview *token);

/**
 * Parse the whole view as a number. Integers accept an optional sign, a
 * 0x/0o/0b prefix and '_' between digits; doubles use the "C" locale
 * regardless of the process locale. No surrounding whitespace is allowed
 * (trim first). Booleans accept true/false, yes/no, on/off, 1/0
 * (case-insensitive).
 * @return NOVA_OK, NOVA_ERR_PARSE or NOVA_ERR_OUT_OF_RANGE (with an error
 *         recorded); *out is untouched on failure.
 */
NOVA_NODISCARD NOVA_API nova_status nova_sv_parse_int64(nova_strview v, int64_t *out);
NOVA_NODISCARD NOVA_API nova_status nova_sv_parse_uint64(nova_strview v, uint64_t *out);
NOVA_NODISCARD NOVA_API nova_status nova_sv_parse_double(nova_strview v, double *out);
NOVA_NODISCARD NOVA_API nova_status nova_sv_parse_bool(nova_strview v, bool *out);

/** Seeded 64-bit non-cryptographic hash of the bytes (stable within one
 *  library version; not guaranteed stable across versions). */
NOVA_API uint64_t nova_sv_hash(nova_strview v, uint64_t seed);

/* ========================================================================== */
/* Owning strings                                                             */
/* ========================================================================== */

/**
 * A growable byte string. The struct is public so it can live on the stack
 * or inside other structs; treat the fields as read-only and modify the
 * string only through the functions below.
 *
 * Invariants: length < capacity when data != NULL, and data[length] == 0.
 * data is NULL only while nothing has been allocated (capacity 0); use
 * nova_string_cstr() to obtain a pointer that is never NULL.
 *
 * A zero-initialised nova_string (or NOVA_STRING_INIT) is a valid empty
 * string using the system allocator. Not thread-safe.
 */
typedef struct nova_string {
    char *data;
    size_t length;
    size_t capacity; /**< Bytes allocated (including room for the NUL). */
    const nova_allocator *allocator; /**< NULL = system allocator. */
} nova_string;

#define NOVA_STRING_INIT {NULL, 0, 0, NULL}

/** Largest length a nova_string may reach. */
#define NOVA_STRING_MAX_LENGTH (SIZE_MAX / 2)

/** Initialise an empty string that will allocate through alloc (NULL = system). */
NOVA_API void nova_string_init(nova_string *s, const nova_allocator *alloc);

/** Release the buffer; the string becomes empty (allocator kept). NULL is a no-op. */
NOVA_API void nova_string_deinit(nova_string *s);

/** Set length to 0, keeping the buffer. */
NOVA_API void nova_string_clear(nova_string *s);

/** Ensure room for at least min_length bytes plus the NUL terminator. */
NOVA_NODISCARD NOVA_API nova_status nova_string_reserve(nova_string *s, size_t min_length);

/** Reduce the buffer to length + 1 bytes (or release it when empty). */
NOVA_NODISCARD NOVA_API nova_status nova_string_shrink_to_fit(nova_string *s);

/** Never NULL: the contents, or "" when nothing is allocated. */
NOVA_API const char *nova_string_cstr(const nova_string *s);

/** View of the contents (valid until the string is next modified). */
NOVA_API nova_strview nova_string_view(const nova_string *s);

/*
 * Mutators. On failure (NOVA_ERR_OUT_OF_MEMORY, NOVA_ERR_LIMIT_EXCEEDED for
 * lengths above NOVA_STRING_MAX_LENGTH, NOVA_ERR_INVALID_ARGUMENT, ...) an
 * error is recorded and the string is left unchanged. Arguments may alias
 * the string's own contents (e.g. appending a view of the string itself).
 */
NOVA_NODISCARD NOVA_API nova_status nova_string_assign(nova_string *s, nova_strview v);
NOVA_NODISCARD NOVA_API nova_status nova_string_assign_cstr(nova_string *s, const char *cstr);
NOVA_NODISCARD NOVA_API nova_status nova_string_append(nova_string *s, nova_strview v);
NOVA_NODISCARD NOVA_API nova_status nova_string_append_cstr(nova_string *s, const char *cstr);
NOVA_NODISCARD NOVA_API nova_status nova_string_append_char(nova_string *s, char c);
/** Append c count times. */
NOVA_NODISCARD NOVA_API nova_status nova_string_append_repeat(nova_string *s, char c, size_t count);
/** Append the UTF-8 encoding of a code point (NOVA_ERR_ENCODING for surrogates or > U+10FFFF). */
NOVA_NODISCARD NOVA_API nova_status nova_string_append_codepoint(nova_string *s, uint32_t cp);
/** Append printf-formatted text. */
NOVA_NODISCARD NOVA_API nova_status nova_string_appendf(nova_string *s, const char *fmt, ...) NOVA_PRINTF(2, 3);
NOVA_NODISCARD NOVA_API nova_status nova_string_vappendf(nova_string *s, const char *fmt, va_list ap)
    NOVA_PRINTF(2, 0);
/** Insert v before byte offset pos (pos <= length, else NOVA_ERR_OUT_OF_RANGE). */
NOVA_NODISCARD NOVA_API nova_status nova_string_insert(nova_string *s, size_t pos, nova_strview v);
/** Remove up to n bytes starting at pos (pos <= length, else NOVA_ERR_OUT_OF_RANGE). */
NOVA_NODISCARD NOVA_API nova_status nova_string_erase(nova_string *s, size_t pos, size_t n);
/** Shorten to new_length bytes (no-op if already shorter). */
NOVA_API void nova_string_truncate(nova_string *s, size_t new_length);
/**
 * Replace every non-overlapping occurrence of from (non-empty) by to,
 * scanning left to right. *count (optional) receives the number replaced.
 */
NOVA_NODISCARD NOVA_API nova_status nova_string_replace_all(nova_string *s, nova_strview from, nova_strview to,
                                                            size_t *count);
/** Append parts[0], sep, parts[1], sep, ..., parts[n-1]. */
NOVA_NODISCARD NOVA_API nova_status nova_string_join(nova_string *s, const nova_strview *parts, size_t n,
                                                     nova_strview sep);

/** Trim ASCII whitespace in place. */
NOVA_API void nova_string_trim(nova_string *s);
/** ASCII case conversion in place (other bytes, including UTF-8, unchanged). */
NOVA_API void nova_string_to_lower(nova_string *s);
NOVA_API void nova_string_to_upper(nova_string *s);

/** dst = copy of src using dst's allocator. */
NOVA_NODISCARD NOVA_API nova_status nova_string_copy(nova_string *dst, const nova_string *src);

/**
 * Take ownership of the buffer. Returns a NUL-terminated buffer of exactly
 * length + 1 bytes allocated with s->allocator (release it with
 * nova_allocator_free(allocator, p, length + 1, 1)), or NULL on OOM. The
 * string becomes empty. An empty string still yields an allocated "".
 */
NOVA_NODISCARD NOVA_API char *nova_string_detach(nova_string *s, size_t *length);

/* ========================================================================== */
/* Bounded C-string helpers                                                   */
/* ========================================================================== */

/*
 * These write into a caller-supplied buffer of size bytes, always
 * NUL-terminate it (when size > 0) and report truncation explicitly.
 * @return NOVA_OK, NOVA_ERR_BUFFER_TOO_SMALL (truncated output written), or
 *         NOVA_ERR_INVALID_ARGUMENT (dst NULL or size 0). No error record is
 *         set for truncation, which callers frequently expect.
 */
NOVA_API nova_status nova_str_copy(char *dst, size_t size, const char *src);
NOVA_API nova_status nova_str_concat(char *dst, size_t size, const char *src);
NOVA_API nova_status nova_str_format(char *dst, size_t size, const char *fmt, ...) NOVA_PRINTF(3, 4);
NOVA_API nova_status nova_str_vformat(char *dst, size_t size, const char *fmt, va_list ap) NOVA_PRINTF(3, 0);

/** Allocate a NUL-terminated copy of s with alloc (NULL = system); free with
 *  nova_allocator_free(alloc, p, strlen(p) + 1, 1). NULL on OOM or s NULL. */
NOVA_NODISCARD NOVA_API char *nova_str_dup(const nova_allocator *alloc, const char *s);

/* ========================================================================== */
/* UTF-8 / UTF-16                                                             */
/* ========================================================================== */

/** Replacement character used by lossy conversions. */
#define NOVA_UNICODE_REPLACEMENT 0xFFFDu

/** @return true if data[0..len) is valid UTF-8. */
NOVA_API bool nova_utf8_valid(const char *data, size_t len);

/**
 * Validate UTF-8. On failure returns NOVA_ERR_ENCODING (error recorded,
 * message names the offset) and *error_offset (optional) receives the
 * offset of the first invalid byte.
 */
NOVA_NODISCARD NOVA_API nova_status nova_utf8_validate(const char *data, size_t len, size_t *error_offset);

/**
 * Decode the code point starting at data[0].
 * @return Bytes consumed (1-4), or 0 if len is 0 or the sequence is invalid
 *         or truncated (then *cp is NOVA_UNICODE_REPLACEMENT).
 */
NOVA_API size_t nova_utf8_decode(const char *data, size_t len, uint32_t *cp);

/** Encode cp into out (room for 4 bytes). @return Bytes written, 0 if cp is
 *  a surrogate or above U+10FFFF. */
NOVA_API size_t nova_utf8_encode(uint32_t cp, char out[4]);

/** Number of code points in valid UTF-8 (NOVA_ERR_ENCODING if invalid). */
NOVA_NODISCARD NOVA_API nova_status nova_utf8_count(const char *data, size_t len, size_t *count);

/**
 * Start of the code point that precedes byte offset pos (pos <= len): steps
 * back over continuation bytes, at most 3. Returns 0 when pos is 0.
 */
NOVA_API size_t nova_utf8_prev(const char *data, size_t pos);

/**
 * Convert UTF-8 to UTF-16 (native byte order, surrogate pairs for code
 * points above U+FFFF). Call with out NULL to compute the required number of
 * code units in *out_len.
 * @return NOVA_OK; NOVA_ERR_ENCODING for invalid input; or
 *         NOVA_ERR_BUFFER_TOO_SMALL when out_cap is insufficient (*out_len
 *         then holds the required count). No terminator is written.
 */
NOVA_NODISCARD NOVA_API nova_status nova_utf8_to_utf16(const char *data, size_t len, uint16_t *out, size_t out_cap,
                                                       size_t *out_len);

/** Convert UTF-16 to UTF-8 (unpaired surrogates are NOVA_ERR_ENCODING).
 *  Same buffer protocol as nova_utf8_to_utf16(). */
NOVA_NODISCARD NOVA_API nova_status nova_utf16_to_utf8(const uint16_t *data, size_t len, char *out, size_t out_cap,
                                                       size_t *out_len);

/** Append data as UTF-8, replacing each invalid sequence by U+FFFD. */
NOVA_NODISCARD NOVA_API nova_status nova_string_append_utf8_lossy(nova_string *s, const char *data, size_t len);

NOVA_END_DECLS

#endif /* NOVADEV_STRINGS_H */
