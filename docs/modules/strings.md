# Module: strings (`<novadev/strings.h>`)

Byte strings, views and Unicode helpers. Optional
(`-DNOVA_MODULE_STRINGS=OFF`); depends on core and errors.

Include it as `<novadev/strings.h>` (never add `include/novadev` itself to the
include path: the name would shadow the POSIX `<strings.h>`).

## Conventions

* Strings are **byte sequences**; embedded NUL bytes are allowed in views and
  `nova_string`.
* Case conversion and case-insensitive comparison are **ASCII-only** and
  locale-independent. Whitespace means the six ASCII space characters.
* Number parsing always uses the "C" locale.
* UTF-8 functions follow RFC 3629 (no overlong forms, no surrogates, nothing
  above U+10FFFF).

## Views: `nova_strview`

A `{data, length}` pair that does not own its bytes:

```c
nova_strview line = nova_sv("  key = value  "), key, rest;
rest = nova_sv_trim(line);
if (nova_sv_split_char_next(&rest, '=', &key)) {
    printf("key '%.*s' value '%.*s'\n", NOVA_SV_ARG(nova_sv_trim(key)), NOVA_SV_ARG(nova_sv_trim(rest)));
}
```

* Comparison (`equals`, `compare` in memcmp order, `_icase` variants),
  `starts_with` / `ends_with`, `find` / `rfind` / `find_char` / `find_any`,
  `substr` (clamped, never out of bounds), `trim*`, `strip_prefix/suffix`.
* Tokenising with `nova_sv_split_next` reports empty tokens (`",a,,b"` gives
  `""`, `"a"`, `""`, `"b"`) and stops when the remainder is exhausted.
* `nova_sv_parse_int64/uint64/double/bool` parse the **whole** view: no
  surrounding whitespace, `0x`/`0o`/`0b` prefixes and `_` separators for
  integers, overflow is `NOVA_ERR_OUT_OF_RANGE`, syntax errors
  `NOVA_ERR_PARSE` (syntax errors win when both apply); `*out` is untouched
  on failure.
* `NOVA_SV_LIT("...")` builds a view of a literal at compile time (C only).

## Owning strings: `nova_string`

```c
nova_string s = NOVA_STRING_INIT;              /* or nova_string_init(&s, allocator) */
NOVA_TRY(nova_string_append_cstr(&s, "id="));
NOVA_TRY(nova_string_appendf(&s, "%d", 42));
NOVA_TRY(nova_string_replace_all(&s, nova_sv("="), nova_sv(": "), NULL));
puts(nova_string_cstr(&s));                    /* "id: 42" */
nova_string_deinit(&s);
```

* Always NUL-terminated; `data` is `NULL` until something is allocated, so
  read through `nova_string_cstr()` (never `NULL`) or check `data`.
* Zero-initialisation is valid (system allocator).
* Every mutator either succeeds or leaves the string **unchanged** and
  returns `NOVA_ERR_OUT_OF_MEMORY`, `NOVA_ERR_LIMIT_EXCEEDED` (lengths above
  `NOVA_STRING_MAX_LENGTH`), `NOVA_ERR_OUT_OF_RANGE` or
  `NOVA_ERR_INVALID_ARGUMENT`.
* Arguments may alias the string itself (append a view of the string to
  itself, insert part of it into itself, replace with itself).
* Growth doubles capacity; `nova_string_shrink_to_fit` releases slack.
* `nova_string_detach` hands the buffer to the caller (exactly
  `length + 1` bytes from the string's allocator).

## Bounded C-string helpers

`nova_str_copy`, `nova_str_concat` and `nova_str_format` write into a fixed
buffer, always NUL-terminate it and return `NOVA_ERR_BUFFER_TOO_SMALL` when
the output was truncated (instead of silently truncating like `strncpy`, or
returning a length like `snprintf` that callers forget to check). Truncation
is not recorded as an error because callers often expect it.

## Unicode

| Function | Purpose |
|---|---|
| `nova_utf8_valid` / `nova_utf8_validate` | validation, with the offset of the first bad byte |
| `nova_utf8_decode` / `nova_utf8_encode` | one code point |
| `nova_utf8_count` | code points in a valid string |
| `nova_utf8_prev` | step back to the previous code point boundary |
| `nova_utf8_to_utf16` / `nova_utf16_to_utf8` | conversion (call with `out == NULL` to size the buffer) |
| `nova_string_append_utf8_lossy` | repair invalid input with U+FFFD |
| `nova_string_append_codepoint` | append an encoded code point |

Grapheme clusters, normalisation and Unicode-aware case mapping are out of
scope (they need the Unicode character database).

## Performance (see [benchmarks](../benchmarks.md))

Appending is within ~35% of `std::string`; `appendf` matches
`snprintf` + `std::string::append`; search runs at `memchr` speed for
non-pathological inputs (worst case O(n·m)); UTF-8 validation processes
about 1 byte/ns.
