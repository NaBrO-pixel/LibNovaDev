/*
 * libNovaDev - configuration store (nova_config).
 *
 * Layout: entries live in a dense array in insertion order; a separate
 * open-addressing hash index (linear probing, load factor <= 1/2) maps keys
 * to entry positions. Removal is O(n) (the array is compacted and the index
 * rebuilt) which keeps lookups and iteration simple and fast; configuration
 * stores are read far more often than keys are removed.
 *
 * SPDX-License-Identifier: MIT
 */
#include "../internal/nova_internal.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#if defined(NOVA_OS_DARWIN)
#  include <crt_externs.h>
#elif defined(NOVA_OS_POSIX)
extern char **environ;
#endif

typedef struct nova_config_entry {
    char *key;
    size_t key_len;
    char *value;
    size_t value_len;
    uint64_t hash;
} nova_config_entry;

struct nova_config {
    const nova_allocator *alloc;
    nova_config_entry *entries;
    size_t count;
    size_t capacity;
    size_t *index;      /* slot -> entry position + 1; 0 = empty */
    size_t index_cap;   /* power of two, or 0 */
};

/* ========================================================================== */
/* Helpers                                                                    */
/* ========================================================================== */

static uint64_t nova_config_hash(const char *s, size_t n)
{
    /* FNV-1a, 64 bit. */
    uint64_t h = 14695981039346656037ull;
    size_t i;
    for (i = 0; i < n; i++) {
        h ^= (unsigned char)s[i];
        h *= 1099511628211ull;
    }
    return h;
}

static bool nova_config_key_char(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.' ||
           c == '-';
}

static bool nova_config_key_valid_n(const char *key, size_t n)
{
    size_t i;
    if (n == 0) {
        return false;
    }
    for (i = 0; i < n; i++) {
        if (!nova_config_key_char(key[i])) {
            return false;
        }
    }
    return true;
}

bool nova_config_key_valid(const char *key)
{
    return key != NULL && nova_config_key_valid_n(key, strlen(key));
}

/* Find the entry position for a key, or SIZE_MAX. */
static size_t nova_config_find(const nova_config *cfg, const char *key, size_t key_len, uint64_t hash)
{
    size_t mask, slot;
    if (cfg->index_cap == 0) {
        return SIZE_MAX;
    }
    mask = cfg->index_cap - 1;
    slot = (size_t)hash & mask;
    for (;;) {
        size_t ref = cfg->index[slot];
        const nova_config_entry *e;
        if (ref == 0) {
            return SIZE_MAX;
        }
        e = &cfg->entries[ref - 1];
        if (e->hash == hash && e->key_len == key_len && memcmp(e->key, key, key_len) == 0) {
            return ref - 1;
        }
        slot = (slot + 1) & mask;
    }
}

static void nova_config_index_insert(size_t *index, size_t cap, uint64_t hash, size_t pos)
{
    size_t mask = cap - 1;
    size_t slot = (size_t)hash & mask;
    while (index[slot] != 0) {
        slot = (slot + 1) & mask;
    }
    index[slot] = pos + 1;
}

static void nova_config_reindex(nova_config *cfg)
{
    size_t i;
    if (cfg->index_cap == 0) {
        return;
    }
    memset(cfg->index, 0, cfg->index_cap * sizeof(size_t));
    for (i = 0; i < cfg->count; i++) {
        nova_config_index_insert(cfg->index, cfg->index_cap, cfg->entries[i].hash, i);
    }
}

/* Ensure room for one more entry in both the array and the index. */
static nova_status nova_config_reserve_one(nova_config *cfg)
{
    size_t need = cfg->count + 1;
    if (need > cfg->capacity) {
        size_t new_cap = cfg->capacity == 0 ? 8 : cfg->capacity;
        size_t old_bytes, new_bytes;
        nova_config_entry *ne;
        if (cfg->capacity != 0 && nova_size_mul_overflow(cfg->capacity, 2, &new_cap)) {
            return NOVA_ERROR(NOVA_ERR_OVERFLOW, "configuration too large");
        }
        if (nova_size_mul_overflow(new_cap, sizeof(nova_config_entry), &new_bytes)) {
            return NOVA_ERROR(NOVA_ERR_OVERFLOW, "configuration too large");
        }
        old_bytes = cfg->capacity * sizeof(nova_config_entry);
        ne = (nova_config_entry *)nova_allocator_realloc(cfg->alloc, cfg->entries, old_bytes, new_bytes,
                                                         NOVA_ALIGNOF(nova_config_entry));
        if (ne == NULL) {
            return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "growing configuration");
        }
        cfg->entries = ne;
        cfg->capacity = new_cap;
    }
    {
        size_t min_index;
        if (nova_size_mul_overflow(need, 2, &min_index)) {
            return NOVA_ERROR(NOVA_ERR_OVERFLOW, "configuration too large");
        }
        if (min_index > cfg->index_cap) {
            size_t new_cap = cfg->index_cap == 0 ? 16 : cfg->index_cap * 2;
            size_t bytes;
            size_t *ni;
            while (new_cap < min_index) {
                new_cap *= 2;
            }
            if (nova_size_mul_overflow(new_cap, sizeof(size_t), &bytes)) {
                return NOVA_ERROR(NOVA_ERR_OVERFLOW, "configuration too large");
            }
            ni = (size_t *)nova_allocator_calloc(cfg->alloc, new_cap, sizeof(size_t), NOVA_ALIGNOF(size_t));
            if (ni == NULL) {
                return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "growing configuration index");
            }
            nova_allocator_free(cfg->alloc, cfg->index, cfg->index_cap * sizeof(size_t), NOVA_ALIGNOF(size_t));
            cfg->index = ni;
            cfg->index_cap = new_cap;
            nova_config_reindex(cfg);
        }
    }
    return NOVA_OK;
}

static void nova_config_entry_free(const nova_config *cfg, nova_config_entry *e)
{
    nova_allocator_free(cfg->alloc, e->key, e->key_len + 1, 1);
    nova_allocator_free(cfg->alloc, e->value, e->value_len + 1, 1);
}

/* Core setter: key[0..key_len) already validated; value[0..len) validated. */
static nova_status nova_config_put(nova_config *cfg, const char *key, size_t key_len, const char *value, size_t len)
{
    uint64_t hash = nova_config_hash(key, key_len);
    size_t pos = nova_config_find(cfg, key, key_len, hash);
    char *vcopy;

    vcopy = nova__strndup(cfg->alloc, value, len);
    if (vcopy == NULL) {
        return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "copying value of '%.*s'", (int)key_len, key);
    }
    if (pos != SIZE_MAX) {
        nova_config_entry *e = &cfg->entries[pos];
        nova_allocator_free(cfg->alloc, e->value, e->value_len + 1, 1);
        e->value = vcopy;
        e->value_len = len;
        return NOVA_OK;
    }
    {
        nova_status st = nova_config_reserve_one(cfg);
        char *kcopy;
        nova_config_entry *e;
        if (st != NOVA_OK) {
            nova_allocator_free(cfg->alloc, vcopy, len + 1, 1);
            return st;
        }
        kcopy = nova__strndup(cfg->alloc, key, key_len);
        if (kcopy == NULL) {
            nova_allocator_free(cfg->alloc, vcopy, len + 1, 1);
            return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "copying key '%.*s'", (int)key_len, key);
        }
        e = &cfg->entries[cfg->count];
        e->key = kcopy;
        e->key_len = key_len;
        e->value = vcopy;
        e->value_len = len;
        e->hash = hash;
        nova_config_index_insert(cfg->index, cfg->index_cap, hash, cfg->count);
        cfg->count++;
    }
    return NOVA_OK;
}

static nova_status nova_config_check_value(const char *key, size_t key_len, const char *value, size_t len)
{
    if (len > 0 && memchr(value, '\0', len) != NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "value of '%.*s' contains a NUL byte", (int)key_len, key);
    }
    if (!nova__utf8_validate(value, len, NULL)) {
        return NOVA_ERROR(NOVA_ERR_ENCODING, "value of '%.*s' is not valid UTF-8", (int)key_len, key);
    }
    return NOVA_OK;
}

/* ========================================================================== */
/* Lifecycle                                                                  */
/* ========================================================================== */

nova_status nova_config_create(nova_config **out, const nova_allocator *alloc)
{
    nova_config *cfg;
    if (out == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "out must not be NULL");
    }
    if (alloc == NULL) {
        alloc = nova_allocator_system();
    }
    if (alloc->alloc == NULL || alloc->free == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "allocator must provide alloc and free");
    }
    cfg = (nova_config *)nova_allocator_alloc(alloc, sizeof(*cfg), NOVA_ALIGNOF(nova_config));
    if (cfg == NULL) {
        return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "allocating configuration");
    }
    memset(cfg, 0, sizeof(*cfg));
    cfg->alloc = alloc;
    *out = cfg;
    return NOVA_OK;
}

void nova_config_clear(nova_config *cfg)
{
    size_t i;
    if (cfg == NULL) {
        return;
    }
    for (i = 0; i < cfg->count; i++) {
        nova_config_entry_free(cfg, &cfg->entries[i]);
    }
    cfg->count = 0;
    if (cfg->index_cap != 0) {
        memset(cfg->index, 0, cfg->index_cap * sizeof(size_t));
    }
}

void nova_config_destroy(nova_config *cfg)
{
    const nova_allocator *a;
    if (cfg == NULL) {
        return;
    }
    nova_config_clear(cfg);
    a = cfg->alloc;
    nova_allocator_free(a, cfg->entries, cfg->capacity * sizeof(nova_config_entry), NOVA_ALIGNOF(nova_config_entry));
    nova_allocator_free(a, cfg->index, cfg->index_cap * sizeof(size_t), NOVA_ALIGNOF(size_t));
    nova_allocator_free(a, cfg, sizeof(*cfg), NOVA_ALIGNOF(nova_config));
}

size_t nova_config_count(const nova_config *cfg)
{
    return cfg != NULL ? cfg->count : 0;
}

/* ========================================================================== */
/* Setters                                                                    */
/* ========================================================================== */

nova_status nova_config_set_n(nova_config *cfg, const char *key, const char *value, size_t len)
{
    size_t key_len;
    if (cfg == NULL || key == NULL || (value == NULL && len != 0)) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "cfg, key and value must not be NULL");
    }
    key_len = strlen(key);
    if (!nova_config_key_valid_n(key, key_len)) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "invalid configuration key '%s'", key);
    }
    if (value == NULL) {
        value = "";
    }
    NOVA_TRY(nova_config_check_value(key, key_len, value, len));
    return nova_config_put(cfg, key, key_len, value, len);
}

nova_status nova_config_set(nova_config *cfg, const char *key, const char *value)
{
    if (value == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "value must not be NULL");
    }
    return nova_config_set_n(cfg, key, value, strlen(value));
}

nova_status nova_config_set_int(nova_config *cfg, const char *key, int64_t value)
{
    char buf[32];
    int n = snprintf(buf, sizeof(buf), "%lld", (long long)value);
    return nova_config_set_n(cfg, key, buf, (size_t)n);
}

nova_status nova_config_set_bool(nova_config *cfg, const char *key, bool value)
{
    return nova_config_set(cfg, key, value ? "true" : "false");
}

nova_status nova_config_set_double(nova_config *cfg, const char *key, double value)
{
    char buf[40];
    int n = nova__format_double(buf, sizeof(buf), value);
    if (n < 0 || (size_t)n >= sizeof(buf)) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "value for '%s' is not a finite number",
                          key != NULL ? key : "(null)");
    }
    return nova_config_set_n(cfg, key, buf, (size_t)n);
}

nova_status nova_config_remove(nova_config *cfg, const char *key)
{
    size_t key_len, pos;
    if (cfg == NULL || key == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "cfg and key must not be NULL");
    }
    key_len = strlen(key);
    pos = nova_config_find(cfg, key, key_len, nova_config_hash(key, key_len));
    if (pos == SIZE_MAX) {
        return NOVA_ERROR(NOVA_ERR_NOT_FOUND, "no configuration key '%s'", key);
    }
    nova_config_entry_free(cfg, &cfg->entries[pos]);
    memmove(&cfg->entries[pos], &cfg->entries[pos + 1], (cfg->count - pos - 1) * sizeof(nova_config_entry));
    cfg->count--;
    nova_config_reindex(cfg);
    return NOVA_OK;
}

/* ========================================================================== */
/* Getters                                                                    */
/* ========================================================================== */

static const nova_config_entry *nova_config_lookup(const nova_config *cfg, const char *key)
{
    size_t key_len, pos;
    if (cfg == NULL || key == NULL) {
        return NULL;
    }
    key_len = strlen(key);
    pos = nova_config_find(cfg, key, key_len, nova_config_hash(key, key_len));
    return pos == SIZE_MAX ? NULL : &cfg->entries[pos];
}

bool nova_config_has(const nova_config *cfg, const char *key)
{
    return nova_config_lookup(cfg, key) != NULL;
}

/* Look up an existing key, recording NOT_FOUND / INVALID_ARGUMENT on failure.
 * Returns NULL on failure with *st set. */
static const nova_config_entry *nova_config_require(const nova_config *cfg, const char *key, nova_status *st)
{
    const nova_config_entry *e;
    if (cfg == NULL || key == NULL) {
        *st = NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "cfg and key must not be NULL");
        return NULL;
    }
    e = nova_config_lookup(cfg, key);
    if (e == NULL) {
        *st = NOVA_ERROR(NOVA_ERR_NOT_FOUND, "no configuration key '%s'", key);
        return NULL;
    }
    *st = NOVA_OK;
    return e;
}

nova_status nova_config_get(const nova_config *cfg, const char *key, const char **out)
{
    const nova_config_entry *e;
    nova_status st;
    if (out == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "out must not be NULL");
    }
    e = nova_config_require(cfg, key, &st);
    if (e == NULL) {
        return st;
    }
    *out = e->value;
    return NOVA_OK;
}

static int nova_digit_value(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'z') return c - 'a' + 10;
    if (c >= 'A' && c <= 'Z') return c - 'A' + 10;
    return 99;
}

static nova_status nova_parse_int64(const char *s, size_t n, int64_t *out)
{
    size_t i = 0;
    bool neg = false;
    unsigned base = 10;
    uint64_t acc = 0, limit;
    bool any = false, last_was_digit = false;

    if (i < n && (s[i] == '+' || s[i] == '-')) {
        neg = s[i] == '-';
        i++;
    }
    if (n - i >= 2 && s[i] == '0') {
        char p = nova__ascii_lower(s[i + 1]);
        if (p == 'x') base = 16;
        else if (p == 'o') base = 8;
        else if (p == 'b') base = 2;
        if (base != 10) {
            i += 2;
        }
    }
    limit = neg ? (uint64_t)INT64_MAX + 1u : (uint64_t)INT64_MAX;
    for (; i < n; i++) {
        int d;
        if (s[i] == '_') {
            /* Separators only between digits. */
            if (!last_was_digit || i + 1 >= n) {
                return NOVA_ERR_PARSE;
            }
            last_was_digit = false;
            continue;
        }
        d = nova_digit_value(s[i]);
        if (d >= (int)base) {
            return NOVA_ERR_PARSE;
        }
        if (acc > (limit - (uint64_t)d) / base) {
            return NOVA_ERR_OUT_OF_RANGE;
        }
        acc = acc * base + (uint64_t)d;
        any = true;
        last_was_digit = true;
    }
    if (!any || !last_was_digit) {
        return NOVA_ERR_PARSE;
    }
    if (neg) {
        /* acc <= 2^63; compute -acc without signed overflow. */
        *out = acc == (uint64_t)INT64_MAX + 1u ? INT64_MIN : -(int64_t)acc;
    } else {
        *out = (int64_t)acc;
    }
    return NOVA_OK;
}

nova_status nova_config_get_int(const nova_config *cfg, const char *key, int64_t *out)
{
    const nova_config_entry *e;
    nova_status st;
    int64_t v = 0;
    if (out == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "out must not be NULL");
    }
    e = nova_config_require(cfg, key, &st);
    if (e == NULL) {
        return st;
    }
    st = nova_parse_int64(e->value, e->value_len, &v);
    if (st == NOVA_ERR_PARSE) {
        return NOVA_ERROR(st, "value of '%s' is not an integer: '%s'", key, e->value);
    }
    if (st != NOVA_OK) {
        return NOVA_ERROR(st, "value of '%s' does not fit in 64 bits: '%s'", key, e->value);
    }
    *out = v;
    return NOVA_OK;
}

static bool nova_parse_bool(const char *s, size_t n, bool *out)
{
    static const char *const truthy[] = {"true", "yes", "on", "1"};
    static const char *const falsy[] = {"false", "no", "off", "0"};
    size_t i;
    for (i = 0; i < NOVA_ARRAY_SIZE(truthy); i++) {
        if (nova__ascii_ieq(s, n, truthy[i])) {
            *out = true;
            return true;
        }
        if (nova__ascii_ieq(s, n, falsy[i])) {
            *out = false;
            return true;
        }
    }
    return false;
}

nova_status nova_config_get_bool(const nova_config *cfg, const char *key, bool *out)
{
    const nova_config_entry *e;
    nova_status st;
    if (out == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "out must not be NULL");
    }
    e = nova_config_require(cfg, key, &st);
    if (e == NULL) {
        return st;
    }
    if (!nova_parse_bool(e->value, e->value_len, out)) {
        return NOVA_ERROR(NOVA_ERR_PARSE, "value of '%s' is not a boolean: '%s'", key, e->value);
    }
    return NOVA_OK;
}

nova_status nova_config_get_double(const nova_config *cfg, const char *key, double *out)
{
    const nova_config_entry *e;
    nova_status st;
    double v = 0.0;
    if (out == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "out must not be NULL");
    }
    e = nova_config_require(cfg, key, &st);
    if (e == NULL) {
        return st;
    }
    st = nova__parse_double(e->value, e->value_len, &v);
    if (st != NOVA_OK) {
        return NOVA_ERROR(st, "value of '%s' is not a valid number: '%s'", key, e->value);
    }
    *out = v;
    return NOVA_OK;
}

const char *nova_config_get_string_or(const nova_config *cfg, const char *key, const char *fallback)
{
    const nova_config_entry *e = nova_config_lookup(cfg, key);
    return e != NULL ? e->value : fallback;
}

int64_t nova_config_get_int_or(const nova_config *cfg, const char *key, int64_t fallback)
{
    const nova_config_entry *e = nova_config_lookup(cfg, key);
    int64_t v;
    if (e == NULL || nova_parse_int64(e->value, e->value_len, &v) != NOVA_OK) {
        return fallback;
    }
    return v;
}

bool nova_config_get_bool_or(const nova_config *cfg, const char *key, bool fallback)
{
    const nova_config_entry *e = nova_config_lookup(cfg, key);
    bool v;
    if (e == NULL || !nova_parse_bool(e->value, e->value_len, &v)) {
        return fallback;
    }
    return v;
}

double nova_config_get_double_or(const nova_config *cfg, const char *key, double fallback)
{
    const nova_config_entry *e = nova_config_lookup(cfg, key);
    double v;
    if (e == NULL || nova__parse_double(e->value, e->value_len, &v) != NOVA_OK) {
        return fallback;
    }
    return v;
}

void nova_config_foreach(const nova_config *cfg, nova_config_visit_fn fn, void *user_data)
{
    size_t i;
    if (cfg == NULL || fn == NULL) {
        return;
    }
    for (i = 0; i < cfg->count; i++) {
        if (!fn(user_data, cfg->entries[i].key, cfg->entries[i].value)) {
            return;
        }
    }
}

nova_status nova_config_entry_at(const nova_config *cfg, size_t index, const char **key, const char **value)
{
    if (cfg == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "cfg must not be NULL");
    }
    if (index >= cfg->count) {
        return NOVA_ERROR(NOVA_ERR_OUT_OF_RANGE, "entry index %zu >= count %zu", index, cfg->count);
    }
    if (key != NULL) {
        *key = cfg->entries[index].key;
    }
    if (value != NULL) {
        *value = cfg->entries[index].value;
    }
    return NOVA_OK;
}

/* ========================================================================== */
/* INI parser                                                                 */
/* ========================================================================== */

typedef struct nova_ini {
    nova_config *cfg;
    const char *text;
    size_t len;
    size_t line;       /* 1-based */
    size_t line_start; /* offset of the current line */
    char *section;     /* current section prefix, owned, or NULL */
    size_t section_len;
    nova_config_parse_error *err;
} nova_ini;

static nova_status nova_ini_fail(nova_ini *p, nova_status st, size_t offset, const char *what)
{
    size_t column = offset - p->line_start + 1;
    if (p->err != NULL) {
        p->err->line = p->line;
        p->err->column = column;
    }
    return NOVA_ERROR(st, "line %zu, column %zu: %s", p->line, column, what);
}

static bool nova_ini_is_blank(char c)
{
    return c == ' ' || c == '\t';
}

/* Is the remainder [i, end) only blanks and an optional comment? */
static bool nova_ini_rest_is_empty(const char *s, size_t i, size_t end)
{
    while (i < end && nova_ini_is_blank(s[i])) {
        i++;
    }
    return i == end || s[i] == '#' || s[i] == ';';
}

static int nova_hex_value(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static nova_status nova_ini_set_section(nova_ini *p, const char *name, size_t n)
{
    char *copy = NULL;
    if (n > 0) {
        copy = nova__strndup(p->cfg->alloc, name, n);
        if (copy == NULL) {
            return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "copying section name");
        }
    }
    if (p->section != NULL) {
        nova_allocator_free(p->cfg->alloc, p->section, p->section_len + 1, 1);
    }
    p->section = copy;
    p->section_len = n;
    return NOVA_OK;
}

static nova_status nova_ini_section(nova_ini *p, size_t i, size_t end)
{
    size_t open = i, name_start, name_end;
    i++; /* '[' */
    while (i < end && nova_ini_is_blank(p->text[i])) i++;
    name_start = i;
    while (i < end && p->text[i] != ']') i++;
    if (i == end) {
        return nova_ini_fail(p, NOVA_ERR_PARSE, open, "unterminated section header (missing ']')");
    }
    name_end = i;
    while (name_end > name_start && nova_ini_is_blank(p->text[name_end - 1])) name_end--;
    if (!nova_ini_rest_is_empty(p->text, i + 1, end)) {
        return nova_ini_fail(p, NOVA_ERR_PARSE, i + 1, "unexpected text after section header");
    }
    if (name_end > name_start && !nova_config_key_valid_n(p->text + name_start, name_end - name_start)) {
        return nova_ini_fail(p, NOVA_ERR_PARSE, name_start, "invalid section name");
    }
    return nova_ini_set_section(p, p->text + name_start, name_end - name_start);
}

/* Parse a quoted value starting at the opening quote. Writes the decoded
 * value into a freshly allocated buffer (*out, *out_len, capacity *out_cap). */
static nova_status nova_ini_quoted(nova_ini *p, size_t i, size_t end, char **out, size_t *out_len,
                                   size_t *out_cap, size_t *after)
{
    const char *s = p->text;
    size_t cap = end - i; /* decoded length never exceeds the source length */
    char *buf;
    size_t o = 0;
    size_t q = i;
    i++; /* opening quote */
    buf = (char *)nova_allocator_alloc(p->cfg->alloc, cap, 1);
    if (buf == NULL) {
        return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "decoding quoted value");
    }
    while (i < end && s[i] != '"') {
        if (s[i] != '\\') {
            buf[o++] = s[i++];
            continue;
        }
        if (i + 1 >= end) {
            nova_allocator_free(p->cfg->alloc, buf, cap, 1);
            return nova_ini_fail(p, NOVA_ERR_PARSE, q, "unterminated quoted value");
        }
        switch (s[i + 1]) {
        case '"': buf[o++] = '"'; i += 2; break;
        case '\\': buf[o++] = '\\'; i += 2; break;
        case 'n': buf[o++] = '\n'; i += 2; break;
        case 't': buf[o++] = '\t'; i += 2; break;
        case 'r': buf[o++] = '\r'; i += 2; break;
        case 'u': {
            uint32_t cp = 0;
            size_t k;
            if (end - i < 6) {
                nova_allocator_free(p->cfg->alloc, buf, cap, 1);
                return nova_ini_fail(p, NOVA_ERR_PARSE, i, "truncated \\u escape");
            }
            for (k = 0; k < 4; k++) {
                int h = nova_hex_value(s[i + 2 + k]);
                if (h < 0) {
                    nova_allocator_free(p->cfg->alloc, buf, cap, 1);
                    return nova_ini_fail(p, NOVA_ERR_PARSE, i, "invalid hex digit in \\u escape");
                }
                cp = (cp << 4) | (uint32_t)h;
            }
            if (cp == 0 || (cp >= 0xD800 && cp <= 0xDFFF)) {
                nova_allocator_free(p->cfg->alloc, buf, cap, 1);
                return nova_ini_fail(p, NOVA_ERR_PARSE, i, "\\u escape must not encode NUL or a surrogate");
            }
            /* A 6-byte escape decodes to at most 3 UTF-8 bytes: fits. */
            o += nova__utf8_encode(cp, buf + o);
            i += 6;
            break;
        }
        default:
            nova_allocator_free(p->cfg->alloc, buf, cap, 1);
            return nova_ini_fail(p, NOVA_ERR_PARSE, i, "unknown escape sequence");
        }
    }
    if (i >= end) {
        nova_allocator_free(p->cfg->alloc, buf, cap, 1);
        return nova_ini_fail(p, NOVA_ERR_PARSE, q, "unterminated quoted value");
    }
    *out = buf;
    *out_len = o;
    *out_cap = cap;
    *after = i + 1;
    return NOVA_OK;
}

static nova_status nova_ini_assignment(nova_ini *p, size_t i, size_t end)
{
    const char *s = p->text;
    size_t key_start = i, key_end, v_start, v_end;
    nova_status st;
    char stack_key[128];
    char *full_key = stack_key;
    size_t full_len, full_cap = sizeof(stack_key);

    while (i < end && s[i] != '=' && !nova_ini_is_blank(s[i])) i++;
    key_end = i;
    while (i < end && nova_ini_is_blank(s[i])) i++;
    if (i == end || s[i] != '=') {
        return nova_ini_fail(p, NOVA_ERR_PARSE, i, "expected '=' after key");
    }
    if (!nova_config_key_valid_n(s + key_start, key_end - key_start)) {
        return nova_ini_fail(p, NOVA_ERR_PARSE, key_start, "invalid key");
    }
    i++; /* '=' */
    while (i < end && nova_ini_is_blank(s[i])) i++;

    /* Build the full key: "section.key" or "key". */
    full_len = key_end - key_start;
    if (p->section_len > 0) {
        full_len += p->section_len + 1;
    }
    if (full_len + 1 > sizeof(stack_key)) {
        full_cap = full_len + 1;
        full_key = (char *)nova_allocator_alloc(p->cfg->alloc, full_cap, 1);
        if (full_key == NULL) {
            return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "building key");
        }
    }
    {
        size_t o = 0;
        if (p->section_len > 0) {
            memcpy(full_key, p->section, p->section_len);
            o = p->section_len;
            full_key[o++] = '.';
        }
        memcpy(full_key + o, s + key_start, key_end - key_start);
        full_key[full_len] = '\0';
    }

    if (i < end && s[i] == '"') {
        char *val = NULL;
        size_t vlen = 0, vcap = 0, after = 0;
        st = nova_ini_quoted(p, i, end, &val, &vlen, &vcap, &after);
        if (st == NOVA_OK && !nova_ini_rest_is_empty(s, after, end)) {
            st = nova_ini_fail(p, NOVA_ERR_PARSE, after, "unexpected text after quoted value");
        }
        if (st == NOVA_OK) {
            st = nova_config_put(p->cfg, full_key, full_len, val, vlen);
        }
        if (val != NULL) {
            nova_allocator_free(p->cfg->alloc, val, vcap, 1);
        }
    } else {
        v_start = i;
        v_end = i;
        /* Unquoted: the value ends at end of line or at blank + '#'/';'. */
        while (i < end) {
            if ((s[i] == '#' || s[i] == ';') && i > v_start && nova_ini_is_blank(s[i - 1])) {
                break;
            }
            i++;
            v_end = i;
        }
        while (v_end > v_start && nova_ini_is_blank(s[v_end - 1])) v_end--;
        st = nova_config_put(p->cfg, full_key, full_len, s + v_start, v_end - v_start);
    }
    if (full_key != stack_key) {
        nova_allocator_free(p->cfg->alloc, full_key, full_cap, 1);
    }
    return st;
}

nova_status nova_config_parse(nova_config *cfg, const char *text, size_t len, nova_config_parse_error *err)
{
    nova_ini p;
    size_t pos = 0;
    nova_status st = NOVA_OK;

    if (err != NULL) {
        err->line = 0;
        err->column = 0;
    }
    if (cfg == NULL || (text == NULL && len != 0)) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "cfg and text must not be NULL");
    }
    memset(&p, 0, sizeof(p));
    p.cfg = cfg;
    p.text = text;
    p.len = len;
    p.err = err;
    p.line = 1;

    /* Validate encoding up front so later stages can assume clean UTF-8. */
    {
        size_t bad = 0;
        const char *nul = len > 0 ? (const char *)memchr(text, '\0', len) : NULL;
        bool utf8_ok = nova__utf8_validate(text, len, &bad);
        if (nul != NULL || !utf8_ok) {
            size_t off = nul != NULL ? (size_t)(nul - text) : bad;
            size_t k;
            if (!utf8_ok && nul != NULL && bad < off) {
                off = bad;
            }
            for (k = 0; k < off; k++) {
                if (text[k] == '\n') {
                    p.line++;
                    p.line_start = k + 1;
                }
            }
            if (nul != NULL && off == (size_t)(nul - text)) {
                return nova_ini_fail(&p, NOVA_ERR_PARSE, off, "NUL byte in input");
            }
            return nova_ini_fail(&p, NOVA_ERR_ENCODING, off, "invalid UTF-8");
        }
    }
    if (len >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB &&
        (unsigned char)text[2] == 0xBF) {
        pos = 3;
    }

    while (pos < len && st == NOVA_OK) {
        size_t eol = pos, end, i;
        while (eol < len && text[eol] != '\n') eol++;
        end = eol;
        if (end > pos && text[end - 1] == '\r') {
            end--;
        }
        if (pos == 3 && p.line == 1) {
            p.line_start = 3; /* columns count from after the BOM */
        }
        i = pos;
        while (i < end && nova_ini_is_blank(text[i])) i++;
        if (i < end && text[i] != '#' && text[i] != ';') {
            if (text[i] == '[') {
                st = nova_ini_section(&p, i, end);
            } else {
                st = nova_ini_assignment(&p, i, end);
            }
        }
        if (st != NOVA_OK) {
            break;
        }
        pos = eol + 1;
        p.line++;
        p.line_start = pos;
    }
    if (p.section != NULL) {
        nova_allocator_free(cfg->alloc, p.section, p.section_len + 1, 1);
    }
    return st;
}

nova_status nova_config_load_file(nova_config *cfg, const char *path, nova_config_parse_error *err)
{
    char *data = NULL;
    size_t len = 0;
    nova_status st;
    if (err != NULL) {
        err->line = 0;
        err->column = 0;
    }
    if (cfg == NULL || path == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "cfg and path must not be NULL");
    }
    NOVA_TRY(nova__read_file(cfg->alloc, path, &data, &len));
    st = nova_config_parse(cfg, data, len, err);
    nova_allocator_free(cfg->alloc, data, len + 1, 1);
    if (st != NOVA_OK) {
        return nova_error_context(st, __FILE__, NOVA_LINE_, NOVA_FUNC, "%s", path);
    }
    return NOVA_OK;
}

/* ========================================================================== */
/* Environment                                                                */
/* ========================================================================== */

/* Convert NAME (after prefix) to a key: lowercase, "__" -> '.'.
 * Returns the key length or 0 if the result is not a valid key. */
static size_t nova_env_name_to_key(const char *name, size_t n, char *out)
{
    size_t i, o = 0;
    for (i = 0; i < n; i++) {
        if (name[i] == '_' && i + 1 < n && name[i + 1] == '_') {
            out[o++] = '.';
            i++;
        } else {
            out[o++] = nova__ascii_lower(name[i]);
        }
    }
    out[o] = '\0';
    return nova_config_key_valid_n(out, o) ? o : 0;
}

static bool nova_env_prefix_match(const char *name, size_t name_len, const char *prefix, size_t prefix_len)
{
    size_t i;
    if (name_len < prefix_len) {
        return false;
    }
    for (i = 0; i < prefix_len; i++) {
#if defined(NOVA_OS_WINDOWS)
        if (nova__ascii_lower(name[i]) != nova__ascii_lower(prefix[i])) return false;
#else
        if (name[i] != prefix[i]) return false;
#endif
    }
    return true;
}

/* Import one "NAME=value" entry. Returns NOVA_OK also when skipped. */
static nova_status nova_env_import(nova_config *cfg, const char *entry, size_t entry_len, const char *prefix,
                                   size_t prefix_len, size_t *imported)
{
    const char *eq = (const char *)memchr(entry, '=', entry_len);
    size_t name_len, rest_len, key_len;
    const char *value;
    size_t value_len;
    char stack_key[128];
    char *key = stack_key;
    nova_status st = NOVA_OK;

    /* Windows has hidden per-drive entries like "=C:=C:\\"; eq at 0 is skipped. */
    if (eq == NULL || eq == entry) {
        return NOVA_OK;
    }
    name_len = (size_t)(eq - entry);
    if (!nova_env_prefix_match(entry, name_len, prefix, prefix_len) || name_len == prefix_len) {
        return NOVA_OK;
    }
    value = eq + 1;
    value_len = entry_len - name_len - 1;
    if (!nova__utf8_validate(value, value_len, NULL)) {
        return NOVA_OK;
    }
    rest_len = name_len - prefix_len;
    if (rest_len + 1 > sizeof(stack_key)) {
        key = (char *)nova_allocator_alloc(cfg->alloc, rest_len + 1, 1);
        if (key == NULL) {
            return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "importing environment");
        }
    }
    key_len = nova_env_name_to_key(entry + prefix_len, rest_len, key);
    if (key_len > 0) {
        st = nova_config_put(cfg, key, key_len, value, value_len);
        if (st == NOVA_OK) {
            (*imported)++;
        }
    }
    if (key != stack_key) {
        nova_allocator_free(cfg->alloc, key, rest_len + 1, 1);
    }
    return st;
}

nova_status nova_config_load_env(nova_config *cfg, const char *prefix, size_t *imported)
{
    size_t count = 0, prefix_len;
    nova_status st = NOVA_OK;

    if (imported != NULL) {
        *imported = 0;
    }
    if (cfg == NULL || prefix == NULL || prefix[0] == '\0') {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "cfg must not be NULL and prefix must be non-empty");
    }
    prefix_len = strlen(prefix);

#if defined(NOVA_OS_WINDOWS)
    {
        wchar_t *block = GetEnvironmentStringsW();
        const wchar_t *w;
        if (block == NULL) {
            return NOVA_ERROR_WIN32((uint32_t)GetLastError(), "GetEnvironmentStringsW");
        }
        for (w = block; *w != L'\0' && st == NOVA_OK; w += wcslen(w) + 1) {
            size_t ulen = 0;
            char *u = nova__wide_to_utf8(w, -1, &ulen);
            if (u == NULL) {
                continue; /* not representable as UTF-8 (unpaired surrogate) */
            }
            st = nova_env_import(cfg, u, ulen, prefix, prefix_len, &count);
            free(u);
        }
        FreeEnvironmentStringsW(block);
    }
#else
    {
#  if defined(NOVA_OS_DARWIN)
        char **env = *_NSGetEnviron();
#  else
        char **env = environ;
#  endif
        size_t k;
        for (k = 0; env != NULL && env[k] != NULL && st == NOVA_OK; k++) {
            st = nova_env_import(cfg, env[k], strlen(env[k]), prefix, prefix_len, &count);
        }
    }
#endif
    if (imported != NULL) {
        *imported = count;
    }
    return st;
}
