# API conventions

These rules apply to every libNovaDev module. A new module that does not
follow them is a bug.

## Naming

| Kind | Convention | Example |
|------|------------|---------|
| Functions | `nova_<module>_<verb>[_<object>]` | `nova_config_get_int`, `nova_error_set` |
| Types | `nova_<name>` (lowercase), typedef'd | `nova_status`, `nova_config` |
| Enum constants / macros | `NOVA_<NAME>` | `NOVA_ERR_NOT_FOUND`, `NOVA_TRY` |
| Callback types | `nova_<module>_<what>_fn` | `nova_config_visit_fn` |
| Internal symbols | `nova__<name>` (double underscore) — never part of the API | `nova__strndup` |

Standard verbs: `create`/`destroy` (heap objects the library allocates),
`init`/`deinit` (objects the caller provides storage for), `get`/`set`,
`add`/`remove`, `parse`/`format`, `load`/`save`, `query`, `clear`.

## Return values and out-parameters

* Every function that can fail returns `nova_status`. `NOVA_OK` is `0`;
  errors are positive. Test with `st != NOVA_OK`.
* Results are delivered through out-parameters, which come **after** inputs
  and are **left unmodified on failure** unless documented otherwise.
* Functions that cannot fail return their result directly (`nova_config_count`,
  `nova_status_name`).
* Convenience accessors suffixed `_or` take a fallback, never fail, and never
  touch the thread's error record.
* Fallible functions are annotated `NOVA_NODISCARD` where ignoring the result
  is almost certainly a bug (creation, setters, parsing).

## Errors

* On failure, library functions record a description in the calling thread's
  error record (`errors.h`). Read it with `nova_error_last_message()` or
  `nova_error_print()` **immediately after** the failing call; like `errno`,
  it is not cleared on success.
* Recording an error never changes `errno` or `GetLastError()`.
* `NULL` passed where a valid pointer is required yields
  `NOVA_ERR_INVALID_ARGUMENT` — never a crash — unless the documentation
  explicitly says the argument must not be NULL for performance reasons.
* Programming errors that cannot be reported (corrupted state) use
  `NOVA_ASSERT`, which aborts with a diagnostic. The library never aborts on
  recoverable conditions such as invalid input or allocation failure.

See [modules/errors.md](modules/errors.md) for the full model.

## Ownership

1. **Whoever creates, destroys.** Every `nova_X_create()` has a matching
   `nova_X_destroy()`. Destroy functions accept `NULL` as a no-op.
2. **Inputs are borrowed.** Pointers passed *into* a function are only read
   during the call unless documented otherwise. The library copies what it
   needs to keep (e.g. `nova_config_set` copies key and value).
3. **Returned pointers are borrowed** unless the function name or
   documentation says ownership is transferred. A borrowed pointer's lifetime
   is documented with the function (e.g. "valid until the key is modified or
   `cfg` is destroyed").
4. **Ownership transfers are explicit**: functions that hand over a buffer the
   caller must free say so and name the function to free it with.
5. **Allocators**: objects remember the allocator they were created with and
   use it for every allocation and release. The allocator must outlive them.
6. **No hidden allocations** in functions whose documentation does not mention
   them; allocation failure always surfaces as `NOVA_ERR_OUT_OF_MEMORY` and
   leaves objects in a valid, unchanged state (strong guarantee) unless
   documented otherwise.

## Thread safety

* Functions with no object argument (status names, version, platform query,
  system allocator) are thread-safe.
* Error records are per-thread; there is no shared error state.
* Objects are **not internally synchronised** unless documented: concurrent
  read-only access to one object is safe; any mutation requires external
  synchronisation. Modules whose purpose is concurrency (threading, async,
  logging) document their guarantees individually.

## Strings and text

* All text is UTF-8, including file paths on Windows (converted to UTF-16
  internally).
* String inputs are NUL-terminated unless an explicit length is taken
  (`_n` suffix: `nova_config_set_n`). Length-taking functions never read past
  `len` and never require a terminator.
* Size and length parameters are `size_t` and refer to bytes.
* Text-processing functions that need locale behaviour say so; everything
  else is locale-independent (numbers always use `.`).

## Sizes and arithmetic

* All size computations are overflow-checked (`nova_size_add_overflow`,
  `nova_size_mul_overflow`); overflow is reported as `NOVA_ERR_OVERFLOW` or
  `NOVA_ERR_OUT_OF_MEMORY`, never silently wrapped.

## ABI stability

* Opaque types for objects with invariants; their size is never exposed.
* Public structs that callers allocate (`nova_platform_info`,
  `nova_config_parse_error`, `nova_allocator`) are frozen once 1.0 ships;
  structs the library allocates (`nova_error_info`) may gain fields at the
  end.
* Enum values are explicit and never renumbered.
* Before 1.0, minor releases may break the ABI (`SOVERSION` is
  `MAJOR.MINOR`). From 1.0, only major releases may.
* `nova_version_compatible(NOVA_VERSION)` checks at run time that the linked
  library matches the headers.

## C++ compatibility

Every header is wrapped in `extern "C"`, compiles as C++11 and later, and is
verified by the test suite (`tests/test_cxx.cpp` and per-header compile
checks).
