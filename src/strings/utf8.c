/*
 * libNovaDev - UTF-8 and UTF-16 handling.
 *
 * SPDX-License-Identifier: MIT
 */
#include "../internal/nova_internal.h"

#include "novadev/errors.h"
#include "novadev/strings.h"

bool nova_utf8_valid(const char *data, size_t len)
{
    if (data == NULL) {
        return len == 0;
    }
    return nova__utf8_validate(data, len, NULL);
}

nova_status nova_utf8_validate(const char *data, size_t len, size_t *error_offset)
{
    size_t off = 0;
    if (data == NULL && len != 0) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "data must not be NULL");
    }
    if (len == 0 || nova__utf8_validate(data, len, &off)) {
        return NOVA_OK;
    }
    if (error_offset != NULL) {
        *error_offset = off;
    }
    return NOVA_ERROR(NOVA_ERR_ENCODING, "invalid UTF-8 at byte offset %zu", off);
}

size_t nova_utf8_decode(const char *data, size_t len, uint32_t *cp)
{
    const unsigned char *s = (const unsigned char *)data;
    uint32_t c, min;
    size_t need, k;
    uint32_t dummy;
    if (cp == NULL) {
        cp = &dummy;
    }
    *cp = NOVA_UNICODE_REPLACEMENT;
    if (data == NULL || len == 0) {
        return 0;
    }
    c = s[0];
    if (c < 0x80) {
        *cp = c;
        return 1;
    }
    if (c >= 0xC2 && c <= 0xDF) {
        need = 1;
        c &= 0x1F;
        min = 0x80;
    } else if (c >= 0xE0 && c <= 0xEF) {
        need = 2;
        c &= 0x0F;
        min = 0x800;
    } else if (c >= 0xF0 && c <= 0xF4) {
        need = 3;
        c &= 0x07;
        min = 0x10000;
    } else {
        return 0;
    }
    if (len <= need) {
        return 0;
    }
    for (k = 1; k <= need; k++) {
        if ((s[k] & 0xC0) != 0x80) {
            return 0;
        }
        c = (c << 6) | (s[k] & 0x3Fu);
    }
    if (c < min || c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF)) {
        return 0;
    }
    *cp = c;
    return need + 1;
}

size_t nova_utf8_encode(uint32_t cp, char out[4])
{
    return out != NULL ? nova__utf8_encode(cp, out) : 0;
}

nova_status nova_utf8_count(const char *data, size_t len, size_t *count)
{
    size_t i = 0, n = 0;
    if (count == NULL || (data == NULL && len != 0)) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "count and data must not be NULL");
    }
    while (i < len) {
        unsigned char c = (unsigned char)data[i];
        size_t step;
        if (c < 0x80) {
            i++;
            n++;
            continue;
        }
        step = nova_utf8_decode(data + i, len - i, NULL);
        if (step == 0) {
            return NOVA_ERROR(NOVA_ERR_ENCODING, "invalid UTF-8 at byte offset %zu", i);
        }
        i += step;
        n++;
    }
    *count = n;
    return NOVA_OK;
}

size_t nova_utf8_prev(const char *data, size_t pos)
{
    size_t steps = 0;
    if (data == NULL || pos == 0) {
        return 0;
    }
    pos--;
    while (pos > 0 && steps < 3 && (((unsigned char)data[pos]) & 0xC0) == 0x80) {
        pos--;
        steps++;
    }
    return pos;
}

nova_status nova_utf8_to_utf16(const char *data, size_t len, uint16_t *out, size_t out_cap, size_t *out_len)
{
    size_t i = 0, n = 0;
    if (out_len == NULL || (data == NULL && len != 0)) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "out_len and data must not be NULL");
    }
    while (i < len) {
        uint32_t cp;
        size_t step = nova_utf8_decode(data + i, len - i, &cp);
        if (step == 0) {
            return NOVA_ERROR(NOVA_ERR_ENCODING, "invalid UTF-8 at byte offset %zu", i);
        }
        i += step;
        if (cp >= 0x10000) {
            if (out != NULL && n + 2 <= out_cap) {
                cp -= 0x10000;
                out[n] = (uint16_t)(0xD800 + (cp >> 10));
                out[n + 1] = (uint16_t)(0xDC00 + (cp & 0x3FF));
            }
            n += 2;
        } else {
            if (out != NULL && n < out_cap) {
                out[n] = (uint16_t)cp;
            }
            n++;
        }
    }
    *out_len = n;
    if (out != NULL && n > out_cap) {
        return NOVA_ERR_BUFFER_TOO_SMALL;
    }
    return NOVA_OK;
}

nova_status nova_utf16_to_utf8(const uint16_t *data, size_t len, char *out, size_t out_cap, size_t *out_len)
{
    size_t i = 0, n = 0;
    if (out_len == NULL || (data == NULL && len != 0)) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "out_len and data must not be NULL");
    }
    while (i < len) {
        uint32_t cp = data[i];
        char buf[4];
        size_t k, enc;
        if (cp >= 0xD800 && cp <= 0xDBFF) {
            if (i + 1 >= len || data[i + 1] < 0xDC00 || data[i + 1] > 0xDFFF) {
                return NOVA_ERROR(NOVA_ERR_ENCODING, "unpaired UTF-16 surrogate at index %zu", i);
            }
            cp = 0x10000 + ((cp - 0xD800) << 10) + (uint32_t)(data[i + 1] - 0xDC00);
            i += 2;
        } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
            return NOVA_ERROR(NOVA_ERR_ENCODING, "unpaired UTF-16 surrogate at index %zu", i);
        } else {
            i++;
        }
        enc = nova__utf8_encode(cp, buf);
        for (k = 0; k < enc; k++) {
            if (out != NULL && n + k < out_cap) {
                out[n + k] = buf[k];
            }
        }
        n += enc;
    }
    *out_len = n;
    if (out != NULL && n > out_cap) {
        return NOVA_ERR_BUFFER_TOO_SMALL;
    }
    return NOVA_OK;
}

nova_status nova_string_append_utf8_lossy(nova_string *s, const char *data, size_t len)
{
    size_t i = 0, run = 0;
    nova_status st = NOVA_OK;
    size_t old_len;
    if (s == NULL || (data == NULL && len != 0)) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "string and data must not be NULL");
    }
    old_len = s->length;
    while (i < len && st == NOVA_OK) {
        size_t step = nova_utf8_decode(data + i, len - i, NULL);
        if (step != 0) {
            i += step;
            continue;
        }
        /* Flush the valid run [run, i), then emit U+FFFD for one bad byte. */
        st = nova_string_append(s, nova_sv_n(data + run, i - run));
        if (st == NOVA_OK) {
            st = nova_string_append(s, nova_sv_n("\xEF\xBF\xBD", 3));
        }
        i++;
        run = i;
    }
    if (st == NOVA_OK) {
        st = nova_string_append(s, nova_sv_n(data + run, len - run));
    }
    if (st != NOVA_OK) {
        nova_string_truncate(s, old_len);
    }
    return st;
}
