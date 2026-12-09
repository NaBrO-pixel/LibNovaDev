/*
 * Tests: strings.h - views, owning strings, bounded C-string helpers,
 * UTF-8/UTF-16, aliasing, invalid input and out-of-memory behaviour.
 */
#include "nova_test.h"

#include <locale.h>
#include <stdint.h>

#define SV(lit) nova_sv_n(lit, sizeof(lit) - 1)

/* ------------------------------------------------------------------- views */

NOVA_TEST(sv_basics_and_compare)
{
    nova_strview e = nova_sv(NULL), a = nova_sv("abc"), b = SV("abd");
    nova_strview nul = nova_sv_n("a\0b", 3);
    NT_CHECK(nova_sv_is_empty(e));
    NT_CHECK(nova_sv_is_empty(nova_sv_n(NULL, 5)));
    NT_CHECK_INT(a.length, 3);
    NT_CHECK(nova_sv_equals(a, SV("abc")));
    NT_CHECK(!nova_sv_equals(a, b));
    NT_CHECK(nova_sv_equals(e, SV("")));
    NT_CHECK(nova_sv_compare(a, b) < 0);
    NT_CHECK(nova_sv_compare(b, a) > 0);
    NT_CHECK(nova_sv_compare(SV("ab"), a) < 0);
    NT_CHECK(nova_sv_compare(a, a) == 0);
    NT_CHECK(nova_sv_compare(e, e) == 0);
    NT_CHECK(nova_sv_compare(SV("\xff"), SV("a")) > 0); /* unsigned bytes */
    NT_CHECK(nova_sv_equals_icase(SV("HeLLo"), SV("hello")));
    NT_CHECK(!nova_sv_equals_icase(SV("hello"), SV("hellO!")));
    NT_CHECK(nova_sv_compare_icase(SV("ABC"), SV("abd")) < 0);
    NT_CHECK(nova_sv_compare_icase(SV("abc"), SV("AB")) > 0);
    NT_CHECK_INT(nul.length, 3);
    NT_CHECK(!nova_sv_equals(nul, SV("a")));
    NT_CHECK(nova_sv_starts_with(a, SV("ab")));
    NT_CHECK(nova_sv_starts_with(a, e));
    NT_CHECK(!nova_sv_starts_with(SV("a"), SV("ab")));
    NT_CHECK(nova_sv_ends_with(a, SV("bc")));
    NT_CHECK(!nova_sv_ends_with(a, SV("ab")));
}

NOVA_TEST(sv_search)
{
    nova_strview h = SV("the cat sat on the mat");
    NT_CHECK_INT(nova_sv_find(h, SV("the"), 0), 0);
    NT_CHECK_INT(nova_sv_find(h, SV("the"), 1), 15);
    NT_CHECK_INT(nova_sv_find(h, SV("at"), 0), 5);
    NT_CHECK(nova_sv_find(h, SV("dog"), 0) == NOVA_NPOS);
    NT_CHECK(nova_sv_find(h, SV("mat!"), 0) == NOVA_NPOS);
    NT_CHECK_INT(nova_sv_find(h, SV(""), 4), 4);
    NT_CHECK(nova_sv_find(h, SV("a"), 100) == NOVA_NPOS);
    NT_CHECK_INT(nova_sv_rfind(h, SV("the")), 15);
    NT_CHECK_INT(nova_sv_rfind(h, SV("at")), 20);
    NT_CHECK(nova_sv_rfind(h, SV("xyz")) == NOVA_NPOS);
    NT_CHECK_INT(nova_sv_rfind(h, SV("")), h.length);
    NT_CHECK_INT(nova_sv_find_char(h, 'c', 0), 4);
    NT_CHECK(nova_sv_find_char(h, 'z', 0) == NOVA_NPOS);
    NT_CHECK(nova_sv_find_char(h, 't', 100) == NOVA_NPOS);
    NT_CHECK_INT(nova_sv_rfind_char(h, 't'), 21);
    NT_CHECK(nova_sv_rfind_char(SV(""), 't') == NOVA_NPOS);
    NT_CHECK_INT(nova_sv_find_any(h, SV("mso"), 0), 8);
    NT_CHECK(nova_sv_find_any(h, SV(""), 0) == NOVA_NPOS);
    NT_CHECK(nova_sv_contains(h, SV("sat on")));
    NT_CHECK(!nova_sv_contains(SV(""), SV("a")));
    /* Binary data with embedded NULs. */
    NT_CHECK_INT(nova_sv_find(nova_sv_n("a\0b\0c", 5), nova_sv_n("\0c", 2), 0), 3);
}

NOVA_TEST(sv_substr_trim_strip)
{
    nova_strview v = SV("  hello world \t\n");
    nova_strview t = nova_sv_trim(v);
    NT_CHECK(nova_sv_equals(t, SV("hello world")));
    NT_CHECK(nova_sv_equals(nova_sv_trim_left(v), SV("hello world \t\n")));
    NT_CHECK(nova_sv_equals(nova_sv_trim_right(v), SV("  hello world")));
    NT_CHECK(nova_sv_equals(nova_sv_trim(SV(" \t ")), SV("")));
    NT_CHECK(nova_sv_equals(nova_sv_substr(t, 6, 5), SV("world")));
    NT_CHECK(nova_sv_equals(nova_sv_substr(t, 6, 100), SV("world")));
    NT_CHECK(nova_sv_equals(nova_sv_substr(t, 100, 5), SV("")));
    NT_CHECK(nova_sv_equals(nova_sv_substr(t, 0, NOVA_NPOS), t));
    NT_CHECK(nova_sv_equals(nova_sv_strip_prefix(SV("file.txt"), SV("file")), SV(".txt")));
    NT_CHECK(nova_sv_equals(nova_sv_strip_prefix(SV("file.txt"), SV("x")), SV("file.txt")));
    NT_CHECK(nova_sv_equals(nova_sv_strip_suffix(SV("file.txt"), SV(".txt")), SV("file")));
}

NOVA_TEST(sv_split)
{
    nova_strview rest = SV(",a,,bb,"), tok;
    const char *expect[] = {"", "a", "", "bb", ""};
    size_t n = 0;
    while (nova_sv_split_char_next(&rest, ',', &tok)) {
        NT_REQUIRE(n < 5);
        NT_CHECK(nova_sv_equals(tok, nova_sv(expect[n])));
        n++;
    }
    NT_CHECK_INT(n, 5);
    rest = SV("k1 := v1 := v2");
    NT_CHECK(nova_sv_split_next(&rest, SV(" := "), &tok));
    NT_CHECK(nova_sv_equals(tok, SV("k1")));
    NT_CHECK(nova_sv_equals(rest, SV("v1 := v2")));
    /* Empty input yields one empty token. */
    rest = SV("");
    n = 0;
    while (nova_sv_split_char_next(&rest, ',', &tok)) n++;
    NT_CHECK_INT(n, 1);
    /* Empty delimiter: whole remainder. */
    rest = SV("abc");
    NT_CHECK(nova_sv_split_next(&rest, SV(""), &tok));
    NT_CHECK(nova_sv_equals(tok, SV("abc")));
    NT_CHECK(!nova_sv_split_next(&rest, SV(""), &tok));
    NT_CHECK(!nova_sv_split_next(NULL, SV(","), &tok));
}

NOVA_TEST(sv_parse_numbers)
{
    int64_t i = 0;
    uint64_t u = 0;
    double d = 0;
    bool b = false;
    NT_CHECK_OK(nova_sv_parse_int64(SV("-42"), &i));
    NT_CHECK_INT(i, -42);
    NT_CHECK_OK(nova_sv_parse_int64(SV("0x7fff_ffff_ffff_ffff"), &i));
    NT_CHECK(i == INT64_MAX);
    NT_CHECK_OK(nova_sv_parse_int64(SV("-9223372036854775808"), &i));
    NT_CHECK(i == INT64_MIN);
    NT_CHECK_STATUS(nova_sv_parse_int64(SV("9223372036854775808"), &i), NOVA_ERR_OUT_OF_RANGE);
    NT_CHECK(i == INT64_MIN); /* untouched */
    NT_CHECK_STATUS(nova_sv_parse_int64(SV(" 1"), &i), NOVA_ERR_PARSE);
    NT_CHECK_STATUS(nova_sv_parse_int64(SV(""), &i), NOVA_ERR_PARSE);
    NT_CHECK_STATUS(nova_sv_parse_int64(nova_sv(NULL), &i), NOVA_ERR_PARSE);
    NT_CHECK_STATUS(nova_sv_parse_int64(SV("12abc"), &i), NOVA_ERR_PARSE);
    NT_CHECK(strstr(nova_error_last_message(), "12abc") != NULL);
    /* The view is bounded: digits after it are not read. */
    NT_CHECK_OK(nova_sv_parse_int64(nova_sv_n("123456", 3), &i));
    NT_CHECK_INT(i, 123);
    NT_CHECK_OK(nova_sv_parse_uint64(SV("18446744073709551615"), &u));
    NT_CHECK(u == UINT64_MAX);
    NT_CHECK_OK(nova_sv_parse_uint64(SV("0b1010"), &u));
    NT_CHECK_INT(u, 10);
    NT_CHECK_STATUS(nova_sv_parse_uint64(SV("-1"), &u), NOVA_ERR_PARSE);
    NT_CHECK_OK(nova_sv_parse_double(SV("2.5e3"), &d));
    NT_CHECK(d == 2500.0);
    NT_CHECK_OK(nova_sv_parse_double(nova_sv_n("1.25xyz", 4), &d));
    NT_CHECK(d == 1.25);
    NT_CHECK_STATUS(nova_sv_parse_double(SV("1e999"), &d), NOVA_ERR_OUT_OF_RANGE);
    NT_CHECK_STATUS(nova_sv_parse_double(SV("nan"), &d), NOVA_ERR_PARSE);
    NT_CHECK_STATUS(nova_sv_parse_double(SV("1,5"), &d), NOVA_ERR_PARSE);
    NT_CHECK_OK(nova_sv_parse_bool(SV("YES"), &b));
    NT_CHECK(b);
    NT_CHECK_OK(nova_sv_parse_bool(SV("off"), &b));
    NT_CHECK(!b);
    NT_CHECK_STATUS(nova_sv_parse_bool(SV("yes!"), &b), NOVA_ERR_PARSE);
    NT_CHECK_STATUS(nova_sv_parse_int64(SV("1"), NULL), NOVA_ERR_INVALID_ARGUMENT);
    /* Very long invalid input produces a bounded message. */
    {
        char longbuf[300];
        memset(longbuf, '9', sizeof longbuf);
        longbuf[150] = 'x';
        NT_CHECK_STATUS(nova_sv_parse_int64(nova_sv_n(longbuf, sizeof longbuf), &i), NOVA_ERR_PARSE);
    }
}

NOVA_TEST(sv_parse_double_ignores_locale)
{
    double d = 0;
    const char *loc = setlocale(LC_NUMERIC, "de_DE.UTF-8");
    if (loc == NULL) loc = setlocale(LC_NUMERIC, "de_DE");
    if (loc == NULL) loc = setlocale(LC_NUMERIC, "German_Germany.1252");
    NT_CHECK_OK(nova_sv_parse_double(SV("3.75"), &d));
    NT_CHECK(d == 3.75);
    setlocale(LC_NUMERIC, "C");
}

NOVA_TEST(sv_hash)
{
    NT_CHECK(nova_sv_hash(SV("abc"), 1) == nova_sv_hash(nova_sv("abc"), 1));
    NT_CHECK(nova_sv_hash(SV("abc"), 1) != nova_sv_hash(SV("abd"), 1));
    NT_CHECK(nova_sv_hash(SV("abc"), 1) != nova_sv_hash(SV("abc"), 2));
    (void)nova_sv_hash(nova_sv(NULL), 0);
}

/* ---------------------------------------------------------------- nova_string */

NOVA_TEST(string_zero_init_and_basics)
{
    nova_string s = NOVA_STRING_INIT;
    NT_CHECK_STR(nova_string_cstr(&s), "");
    NT_CHECK_STR(nova_string_cstr(NULL), "");
    NT_CHECK(s.data == NULL);
    NT_REQUIRE_OK(nova_string_append_cstr(&s, "hello"));
    NT_REQUIRE_OK(nova_string_append_char(&s, ' '));
    NT_REQUIRE_OK(nova_string_append(&s, SV("world")));
    NT_CHECK_STR(s.data, "hello world");
    NT_CHECK_INT(s.length, 11);
    NT_CHECK(s.capacity > s.length);
    NT_REQUIRE_OK(nova_string_assign_cstr(&s, "x"));
    NT_CHECK_STR(nova_string_cstr(&s), "x");
    nova_string_clear(&s);
    NT_CHECK_STR(nova_string_cstr(&s), "");
    NT_CHECK(s.capacity > 0);
    NT_REQUIRE_OK(nova_string_shrink_to_fit(&s));
    NT_CHECK(s.data == NULL && s.capacity == 0);
    NT_REQUIRE_OK(nova_string_append_repeat(&s, '-', 5));
    NT_CHECK_STR(s.data, "-----");
    NT_REQUIRE_OK(nova_string_shrink_to_fit(&s));
    NT_CHECK_INT(s.capacity, 6);
    NT_REQUIRE_OK(nova_string_reserve(&s, 1000));
    NT_CHECK(s.capacity >= 1001);
    NT_CHECK_STR(s.data, "-----");
    nova_string_deinit(&s);
    nova_string_deinit(&s); /* idempotent */
    nova_string_deinit(NULL);
    NT_CHECK_STATUS(nova_string_append_cstr(&s, NULL), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_STATUS(nova_string_append(NULL, SV("x")), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_STATUS(nova_string_append(&s, nova_sv_n(NULL, 0)), NOVA_OK);
    NT_CHECK(s.data == NULL);
}

NOVA_TEST(string_embedded_nul_and_growth)
{
    nova_string s;
    size_t i;
    nova_string_init(&s, NULL);
    NT_REQUIRE_OK(nova_string_append(&s, nova_sv_n("a\0b", 3)));
    NT_CHECK_INT(s.length, 3);
    NT_CHECK(memcmp(s.data, "a\0b", 4) == 0);
    for (i = 0; i < 10000; i++) {
        NT_REQUIRE_OK(nova_string_append_char(&s, (char)('a' + (char)(i % 26))));
    }
    NT_CHECK_INT(s.length, 10003);
    NT_CHECK(s.data[s.length] == '\0');
    NT_CHECK(s.data[3] == 'a' && s.data[10002] == (char)('a' + 9999 % 26));
    nova_string_deinit(&s);
}

NOVA_TEST(string_appendf)
{
    nova_string s = NOVA_STRING_INIT;
    char big[500];
    NT_REQUIRE_OK(nova_string_appendf(&s, "%d-%s", 42, "x"));
    NT_CHECK_STR(s.data, "42-x");
    memset(big, 'z', sizeof big - 1);
    big[sizeof big - 1] = '\0';
    NT_REQUIRE_OK(nova_string_appendf(&s, "[%s]", big)); /* forces a grow */
    NT_CHECK_INT(s.length, 4 + 2 + 499);
    NT_CHECK(s.data[s.length - 1] == ']');
    NT_CHECK(s.data[5] == 'z');
    NT_REQUIRE_OK(nova_string_appendf(&s, "%s", ""));
    NT_CHECK_INT(s.length, 505);
    NT_CHECK_STATUS(nova_string_appendf(&s, NULL), NOVA_ERR_INVALID_ARGUMENT);
    nova_string_deinit(&s);
}

NOVA_TEST(string_insert_erase_truncate)
{
    nova_string s = NOVA_STRING_INIT;
    NT_REQUIRE_OK(nova_string_assign(&s, SV("hello world")));
    NT_REQUIRE_OK(nova_string_insert(&s, 5, SV(",")));
    NT_CHECK_STR(s.data, "hello, world");
    NT_REQUIRE_OK(nova_string_insert(&s, 0, SV(">> ")));
    NT_REQUIRE_OK(nova_string_insert(&s, s.length, SV("!")));
    NT_CHECK_STR(s.data, ">> hello, world!");
    NT_CHECK_STATUS(nova_string_insert(&s, 100, SV("x")), NOVA_ERR_OUT_OF_RANGE);
    NT_REQUIRE_OK(nova_string_erase(&s, 0, 3));
    NT_REQUIRE_OK(nova_string_erase(&s, 5, 1));
    NT_CHECK_STR(s.data, "hello world!");
    NT_REQUIRE_OK(nova_string_erase(&s, 5, NOVA_NPOS));
    NT_CHECK_STR(s.data, "hello");
    NT_CHECK_STATUS(nova_string_erase(&s, 6, 1), NOVA_ERR_OUT_OF_RANGE);
    NT_CHECK_OK(nova_string_erase(&s, 5, 10));
    nova_string_truncate(&s, 2);
    NT_CHECK_STR(s.data, "he");
    nova_string_truncate(&s, 10);
    NT_CHECK_STR(s.data, "he");
    nova_string_deinit(&s);
}

NOVA_TEST(string_aliasing)
{
    nova_string s = NOVA_STRING_INIT;
    size_t i;
    NT_REQUIRE_OK(nova_string_assign(&s, SV("abc")));
    NT_REQUIRE_OK(nova_string_shrink_to_fit(&s));
    /* Append itself while the buffer must grow. */
    NT_REQUIRE_OK(nova_string_append(&s, nova_string_view(&s)));
    NT_CHECK_STR(s.data, "abcabc");
    /* Insert part of itself in the middle. */
    NT_REQUIRE_OK(nova_string_insert(&s, 3, nova_sv_substr(nova_string_view(&s), 1, 4)));
    NT_CHECK_STR(s.data, "abcbcababc");
    /* Assign a sub-view of itself. */
    NT_REQUIRE_OK(nova_string_assign(&s, nova_sv_substr(nova_string_view(&s), 3, 4)));
    NT_CHECK_STR(s.data, "bcab");
    /* Large self-append uses a heap temporary. */
    for (i = 0; i < 9; i++) NT_REQUIRE_OK(nova_string_append(&s, nova_string_view(&s)));
    NT_CHECK_INT(s.length, 4u << 9);
    NT_CHECK(memcmp(s.data + s.length - 4, "bcab", 4) == 0);
    nova_string_deinit(&s);
}

NOVA_TEST(string_replace_join_case_trim)
{
    nova_string s = NOVA_STRING_INIT;
    nova_strview parts[3];
    size_t count = 99;
    NT_REQUIRE_OK(nova_string_assign(&s, SV("a-b--c")));
    NT_REQUIRE_OK(nova_string_replace_all(&s, SV("-"), SV("+="), &count));
    NT_CHECK_STR(s.data, "a+=b+=+=c");
    NT_CHECK_INT(count, 3);
    NT_REQUIRE_OK(nova_string_replace_all(&s, SV("+="), SV(""), &count));
    NT_CHECK_STR(s.data, "abc");
    NT_REQUIRE_OK(nova_string_replace_all(&s, SV("zz"), SV("y"), &count));
    NT_CHECK_INT(count, 0);
    NT_REQUIRE_OK(nova_string_replace_all(&s, SV("aaa"), SV("b"), NULL));
    NT_CHECK_STATUS(nova_string_replace_all(&s, SV(""), SV("x"), NULL), NOVA_ERR_INVALID_ARGUMENT);
    /* Replacement aliases the string itself. */
    NT_REQUIRE_OK(nova_string_replace_all(&s, SV("b"), nova_string_view(&s), &count));
    NT_CHECK_STR(s.data, "aabcc");
    NT_REQUIRE_OK(nova_string_replace_all(&s, SV("aa"), SV("a"), NULL)); /* non-overlapping, left to right */
    NT_CHECK_STR(s.data, "abcc");

    nova_string_clear(&s);
    parts[0] = SV("usr");
    parts[1] = SV("local");
    parts[2] = SV("bin");
    NT_REQUIRE_OK(nova_string_append_char(&s, '/'));
    NT_REQUIRE_OK(nova_string_join(&s, parts, 3, SV("/")));
    NT_CHECK_STR(s.data, "/usr/local/bin");
    NT_REQUIRE_OK(nova_string_join(&s, parts, 0, SV("/")));
    NT_CHECK_STR(s.data, "/usr/local/bin");
    NT_CHECK_STATUS(nova_string_join(&s, NULL, 1, SV("/")), NOVA_ERR_INVALID_ARGUMENT);

    NT_REQUIRE_OK(nova_string_assign(&s, SV("  MiXeD ÄÖ case\t")));
    nova_string_trim(&s);
    NT_CHECK_STR(s.data, "MiXeD ÄÖ case");
    nova_string_to_lower(&s);
    NT_CHECK_STR(s.data, "mixed ÄÖ case"); /* ASCII only */
    nova_string_to_upper(&s);
    NT_CHECK_STR(s.data, "MIXED ÄÖ CASE");
    nova_string_deinit(&s);
}

NOVA_TEST(string_copy_detach_codepoints)
{
    nova_string a = NOVA_STRING_INIT, b = NOVA_STRING_INIT;
    char *raw;
    size_t len = 0;
    NT_REQUIRE_OK(nova_string_assign(&a, SV("copy me")));
    NT_REQUIRE_OK(nova_string_copy(&b, &a));
    NT_CHECK_STR(b.data, "copy me");
    NT_CHECK(a.data != b.data);
    NT_CHECK_OK(nova_string_copy(&a, &a));
    raw = nova_string_detach(&a, &len);
    NT_REQUIRE(raw != NULL);
    NT_CHECK_STR(raw, "copy me");
    NT_CHECK_INT(len, 7);
    NT_CHECK(a.data == NULL && a.length == 0);
    nova_allocator_free(NULL, raw, len + 1, 1);
    raw = nova_string_detach(&a, &len); /* empty string still yields "" */
    NT_REQUIRE(raw != NULL);
    NT_CHECK_STR(raw, "");
    NT_CHECK_INT(len, 0);
    nova_allocator_free(NULL, raw, 1, 1);

    nova_string_clear(&b);
    NT_REQUIRE_OK(nova_string_append_codepoint(&b, 'A'));
    NT_REQUIRE_OK(nova_string_append_codepoint(&b, 0xE9));
    NT_REQUIRE_OK(nova_string_append_codepoint(&b, 0x20AC));
    NT_REQUIRE_OK(nova_string_append_codepoint(&b, 0x1F600));
    NT_CHECK_STR(b.data, "A\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80");
    NT_CHECK_STATUS(nova_string_append_codepoint(&b, 0xD800), NOVA_ERR_ENCODING);
    NT_CHECK_STATUS(nova_string_append_codepoint(&b, 0x110000), NOVA_ERR_ENCODING);
    NT_CHECK_INT(b.length, 10);
    nova_string_deinit(&b);
}

NOVA_TEST(string_out_of_memory)
{
    nt_fail_alloc fa;
    nova_allocator al;
    nova_string s;
    long n;
    /* Every operation either succeeds or leaves the string unchanged. */
    for (n = 0; n < 8; n++) {
        nova_status st = NOVA_OK;
        int step;
        al = nt_fail_allocator(&fa, n);
        nova_string_init(&s, &al);
        for (step = 0; step < 6 && st == NOVA_OK; step++) {
            static char before[8192];
            size_t before_len = s.length;
            NT_REQUIRE(before_len < sizeof before);
            memcpy(before, nova_string_cstr(&s), before_len + 1);
            switch (step) {
            case 0: st = nova_string_append(&s, SV("0123456789")); break;
            case 1: st = nova_string_appendf(&s, "%040d", 7); break;
            case 2: st = nova_string_insert(&s, 0, nova_string_view(&s)); break;
            case 3: st = nova_string_replace_all(&s, SV("0"), SV("zero"), NULL); break;
            case 4: st = nova_string_shrink_to_fit(&s); break;
            default: st = nova_string_append_repeat(&s, 'x', 4096); break;
            }
            if (st != NOVA_OK) {
                NT_CHECK_INT(st, NOVA_ERR_OUT_OF_MEMORY);
                NT_CHECK_INT(s.length, before_len);
                NT_CHECK(memcmp(nova_string_cstr(&s), before, before_len + 1) == 0);
            }
        }
        nova_string_deinit(&s);
        NT_CHECK(fa.live_bytes == 0);
    }
    /* Limit checks do not allocate. */
    nova_string_init(&s, NULL);
    NT_CHECK_STATUS(nova_string_reserve(&s, NOVA_STRING_MAX_LENGTH + 1), NOVA_ERR_LIMIT_EXCEEDED);
    NT_CHECK_STATUS(nova_string_append_repeat(&s, 'x', SIZE_MAX), NOVA_ERR_LIMIT_EXCEEDED);
    nova_string_deinit(&s);
}

NOVA_TEST(string_with_tracker)
{
    nova_tracker *t = NULL;
    nova_string s;
    nova_memory_stats st;
    int i;
    NT_REQUIRE_OK(nova_tracker_create(&t, NULL, NOVA_TRACKER_LEAKS | NOVA_TRACKER_GUARDS));
    nova_string_init(&s, nova_tracker_allocator(t));
    for (i = 0; i < 200; i++) {
        NT_REQUIRE_OK(nova_string_appendf(&s, "%d,", i));
        if (i % 50 == 0) NT_REQUIRE_OK(nova_string_shrink_to_fit(&s));
    }
    NT_REQUIRE_OK(nova_string_replace_all(&s, SV(","), SV(";;"), NULL));
    NT_CHECK_OK(nova_tracker_check(t));
    nova_string_deinit(&s);
    nova_tracker_stats(t, &st);
    NT_CHECK_INT(st.blocks_in_use, 0);
    NT_CHECK_INT(st.invalid_frees, 0);
    NT_CHECK_INT(st.corruptions, 0);
    nova_tracker_destroy(t);
}

/* ------------------------------------------------------------ C strings */

NOVA_TEST(cstr_helpers)
{
    char buf[8];
    char *d;
    NT_CHECK_OK(nova_str_copy(buf, sizeof buf, "abc"));
    NT_CHECK_STR(buf, "abc");
    NT_CHECK_OK(nova_str_concat(buf, sizeof buf, "def"));
    NT_CHECK_STR(buf, "abcdef");
    NT_CHECK_STATUS(nova_str_concat(buf, sizeof buf, "gh"), NOVA_ERR_BUFFER_TOO_SMALL);
    NT_CHECK_STR(buf, "abcdefg");
    NT_CHECK_STATUS(nova_str_concat(buf, sizeof buf, "x"), NOVA_ERR_BUFFER_TOO_SMALL);
    NT_CHECK_STR(buf, "abcdefg");
    NT_CHECK_STATUS(nova_str_copy(buf, sizeof buf, "0123456789"), NOVA_ERR_BUFFER_TOO_SMALL);
    NT_CHECK_STR(buf, "0123456");
    NT_CHECK_OK(nova_str_copy(buf, sizeof buf, "0123456"));
    NT_CHECK_STATUS(nova_str_copy(NULL, 4, "x"), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_STATUS(nova_str_copy(buf, 0, "x"), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_STATUS(nova_str_copy(buf, sizeof buf, NULL), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_STR(buf, "");
    memset(buf, 'x', sizeof buf); /* unterminated */
    NT_CHECK_STATUS(nova_str_concat(buf, sizeof buf, "y"), NOVA_ERR_BUFFER_TOO_SMALL);
    NT_CHECK(buf[7] == '\0');
    NT_CHECK_OK(nova_str_format(buf, sizeof buf, "%d/%d", 1, 2));
    NT_CHECK_STR(buf, "1/2");
    NT_CHECK_STATUS(nova_str_format(buf, sizeof buf, "%s", "too long text"), NOVA_ERR_BUFFER_TOO_SMALL);
    NT_CHECK_STR(buf, "too lon");
    NT_CHECK_STATUS(nova_str_format(buf, sizeof buf, NULL), NOVA_ERR_INVALID_ARGUMENT);
    d = nova_str_dup(NULL, "dup");
    NT_REQUIRE(d != NULL);
    NT_CHECK_STR(d, "dup");
    nova_allocator_free(NULL, d, 4, 1);
    NT_CHECK(nova_str_dup(NULL, NULL) == NULL);
}

/* ------------------------------------------------------------------ UTF-8 */

NOVA_TEST(utf8_validate_and_decode)
{
    static const struct {
        const char *s;
        size_t len;
        bool ok;
        size_t bad;
    } cases[] = {
        {"", 0, true, 0},
        {"plain ascii", 11, true, 0},
        {"\xC3\xA9", 2, true, 0},
        {"\xE2\x82\xAC", 3, true, 0},
        {"\xF0\x9F\x98\x80", 4, true, 0},
        {"\xF4\x8F\xBF\xBF", 4, true, 0},       /* U+10FFFF */
        {"a\x80", 2, false, 1},                  /* stray continuation */
        {"\xC0\xAF", 2, false, 0},               /* overlong */
        {"\xE0\x80\xAF", 3, false, 0},           /* overlong */
        {"\xED\xA0\x80", 3, false, 0},           /* surrogate */
        {"\xF4\x90\x80\x80", 4, false, 0},       /* > U+10FFFF */
        {"ok\xE2\x82", 4, false, 2},             /* truncated */
        {"\xFF", 1, false, 0},
    };
    size_t i;
    for (i = 0; i < NOVA_ARRAY_SIZE(cases); i++) {
        size_t off = 999;
        nova_status st = nova_utf8_validate(cases[i].s, cases[i].len, &off);
        NT_CHECK(nova_utf8_valid(cases[i].s, cases[i].len) == cases[i].ok);
        if (cases[i].ok) {
            NT_CHECK_OK(st);
        } else {
            NT_CHECK_INT(st, NOVA_ERR_ENCODING);
            NT_CHECK_INT(off, cases[i].bad);
        }
    }
    {
        uint32_t cp = 0;
        NT_CHECK_INT(nova_utf8_decode("\xE2\x82\xAC!", 4, &cp), 3);
        NT_CHECK_INT(cp, 0x20AC);
        NT_CHECK_INT(nova_utf8_decode("\xE2\x82", 2, &cp), 0);
        NT_CHECK_INT(cp, NOVA_UNICODE_REPLACEMENT);
        NT_CHECK_INT(nova_utf8_decode("", 0, &cp), 0);
        NT_CHECK_INT(nova_utf8_decode("A", 1, NULL), 1);
    }
    NT_CHECK(nova_utf8_valid(NULL, 0));
    NT_CHECK(!nova_utf8_valid(NULL, 1));
}

NOVA_TEST(utf8_encode_count_prev)
{
    char buf[4];
    size_t n = 0;
    const char *s = "a\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80";
    NT_CHECK_INT(nova_utf8_encode(0x7F, buf), 1);
    NT_CHECK_INT(nova_utf8_encode(0x7FF, buf), 2);
    NT_CHECK_INT(nova_utf8_encode(0xFFFF, buf), 3);
    NT_CHECK_INT(nova_utf8_encode(0x10FFFF, buf), 4);
    NT_CHECK_INT(nova_utf8_encode(0xDFFF, buf), 0);
    NT_CHECK_INT(nova_utf8_encode(0x110000, buf), 0);
    NT_CHECK_OK(nova_utf8_count(s, strlen(s), &n));
    NT_CHECK_INT(n, 4);
    NT_CHECK_STATUS(nova_utf8_count("\xC3", 1, &n), NOVA_ERR_ENCODING);
    NT_CHECK_INT(nova_utf8_prev(s, 10), 6);
    NT_CHECK_INT(nova_utf8_prev(s, 6), 3);
    NT_CHECK_INT(nova_utf8_prev(s, 3), 1);
    NT_CHECK_INT(nova_utf8_prev(s, 1), 0);
    NT_CHECK_INT(nova_utf8_prev(s, 0), 0);
    /* Never steps back more than 3 continuation bytes. */
    NT_CHECK_INT(nova_utf8_prev("a\x80\x80\x80\x80\x80", 6), 2);
}

NOVA_TEST(utf16_round_trip)
{
    const char *s = "A\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80";
    uint16_t w[8];
    char back[16];
    size_t n = 0, m = 0;
    NT_CHECK_OK(nova_utf8_to_utf16(s, strlen(s), NULL, 0, &n));
    NT_CHECK_INT(n, 5);
    NT_CHECK_STATUS(nova_utf8_to_utf16(s, strlen(s), w, 4, &n), NOVA_ERR_BUFFER_TOO_SMALL);
    NT_CHECK_INT(n, 5);
    NT_CHECK_OK(nova_utf8_to_utf16(s, strlen(s), w, 8, &n));
    NT_CHECK_INT(w[0], 'A');
    NT_CHECK_INT(w[1], 0xE9);
    NT_CHECK_INT(w[2], 0x20AC);
    NT_CHECK_INT(w[3], 0xD83D);
    NT_CHECK_INT(w[4], 0xDE00);
    NT_CHECK_OK(nova_utf16_to_utf8(w, n, NULL, 0, &m));
    NT_CHECK_INT(m, strlen(s));
    NT_CHECK_STATUS(nova_utf16_to_utf8(w, n, back, 5, &m), NOVA_ERR_BUFFER_TOO_SMALL);
    NT_CHECK_OK(nova_utf16_to_utf8(w, n, back, sizeof back, &m));
    NT_CHECK(memcmp(back, s, m) == 0);
    {
        uint16_t lone_hi[] = {0x41, 0xD800};
        uint16_t lone_lo[] = {0xDC00, 0x41};
        uint16_t hi_hi[] = {0xD800, 0xD800};
        NT_CHECK_STATUS(nova_utf16_to_utf8(lone_hi, 2, NULL, 0, &m), NOVA_ERR_ENCODING);
        NT_CHECK_STATUS(nova_utf16_to_utf8(lone_lo, 2, NULL, 0, &m), NOVA_ERR_ENCODING);
        NT_CHECK_STATUS(nova_utf16_to_utf8(hi_hi, 2, NULL, 0, &m), NOVA_ERR_ENCODING);
    }
    NT_CHECK_STATUS(nova_utf8_to_utf16("\xFF", 1, NULL, 0, &n), NOVA_ERR_ENCODING);
    NT_CHECK_STATUS(nova_utf8_to_utf16("a", 1, NULL, 0, NULL), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_OK(nova_utf8_to_utf16(NULL, 0, NULL, 0, &n));
    NT_CHECK_INT(n, 0);
}

NOVA_TEST(utf8_lossy)
{
    nova_string s = NOVA_STRING_INIT;
    NT_REQUIRE_OK(nova_string_append_utf8_lossy(&s, "a\xFF" "b\xE2\x82" "c\xC3\xA9", 8));
    NT_CHECK_STR(s.data, "a\xEF\xBF\xBD" "b\xEF\xBF\xBD\xEF\xBF\xBD" "c\xC3\xA9");
    NT_CHECK(nova_utf8_valid(s.data, s.length));
    nova_string_deinit(&s);
}

NOVA_TEST_MAIN(
    NT_ENTRY(sv_basics_and_compare),
    NT_ENTRY(sv_search),
    NT_ENTRY(sv_substr_trim_strip),
    NT_ENTRY(sv_split),
    NT_ENTRY(sv_parse_numbers),
    NT_ENTRY(sv_parse_double_ignores_locale),
    NT_ENTRY(sv_hash),
    NT_ENTRY(string_zero_init_and_basics),
    NT_ENTRY(string_embedded_nul_and_growth),
    NT_ENTRY(string_appendf),
    NT_ENTRY(string_insert_erase_truncate),
    NT_ENTRY(string_aliasing),
    NT_ENTRY(string_replace_join_case_trim),
    NT_ENTRY(string_copy_detach_codepoints),
    NT_ENTRY(string_out_of_memory),
    NT_ENTRY(string_with_tracker),
    NT_ENTRY(cstr_helpers),
    NT_ENTRY(utf8_validate_and_decode),
    NT_ENTRY(utf8_encode_count_prev),
    NT_ENTRY(utf16_round_trip),
    NT_ENTRY(utf8_lossy))
