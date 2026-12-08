/*
 * Tests: nova_config - storage, typed accessors, INI parsing, files,
 * environment import, invalid input and out-of-memory behaviour.
 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#  define _POSIX_C_SOURCE 200809L /* setenv, unsetenv, pthreads under -std=c11 */
#endif
#include "nova_test.h"

#include <float.h>
#include <locale.h>
#include <stdint.h>

#if defined(_WIN32)
#  include <stdlib.h> /* _putenv_s */
#endif

static nova_config *nt_cfg(void)
{
    nova_config *cfg = NULL;
    if (nova_config_create(&cfg, NULL) != NOVA_OK) {
        fprintf(stderr, "cannot create config\n");
        abort();
    }
    return cfg;
}

static const char *nt_get(const nova_config *cfg, const char *key)
{
    const char *v = NULL;
    return nova_config_get(cfg, key, &v) == NOVA_OK ? v : NULL;
}

/* ------------------------------------------------------------- basic store */

NOVA_TEST(create_destroy_and_arguments)
{
    nova_config *cfg = NULL;
    nova_allocator bad = {NULL, NULL, NULL, NULL};
    NT_CHECK_STATUS(nova_config_create(NULL, NULL), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_STATUS(nova_config_create(&cfg, &bad), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK(cfg == NULL);
    NT_REQUIRE_OK(nova_config_create(&cfg, NULL));
    NT_CHECK_INT(nova_config_count(cfg), 0);
    NT_CHECK_INT(nova_config_count(NULL), 0);
    NT_CHECK_STATUS(nova_config_set(NULL, "a", "b"), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_STATUS(nova_config_set(cfg, NULL, "b"), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_STATUS(nova_config_set(cfg, "a", NULL), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_STATUS(nova_config_set_n(cfg, "a", NULL, 3), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_OK(nova_config_set_n(cfg, "empty", NULL, 0));
    NT_CHECK_STR(nt_get(cfg, "empty"), "");
    NT_CHECK_STATUS(nova_config_remove(NULL, "a"), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_STATUS(nova_config_get(cfg, "empty", NULL), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_STATUS(nova_config_get(NULL, "empty", NULL), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK(!nova_config_has(NULL, "x"));
    NT_CHECK(!nova_config_has(cfg, NULL));
    nova_config_foreach(NULL, NULL, NULL); /* no-op */
    nova_config_clear(NULL);
    nova_config_destroy(cfg);
    nova_config_destroy(NULL);
}

NOVA_TEST(key_validation)
{
    nova_config *cfg = nt_cfg();
    NT_CHECK(nova_config_key_valid("a"));
    NT_CHECK(nova_config_key_valid("log.level"));
    NT_CHECK(nova_config_key_valid("Server-1.max_conn"));
    NT_CHECK(!nova_config_key_valid(""));
    NT_CHECK(!nova_config_key_valid(NULL));
    NT_CHECK(!nova_config_key_valid("has space"));
    NT_CHECK(!nova_config_key_valid("a=b"));
    NT_CHECK(!nova_config_key_valid("caf\xc3\xa9"));
    NT_CHECK_STATUS(nova_config_set(cfg, "", "x"), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_STATUS(nova_config_set(cfg, "a b", "x"), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK(strstr(nova_error_last_message(), "a b") != NULL);
    NT_CHECK_INT(nova_config_count(cfg), 0);
    nova_config_destroy(cfg);
}

NOVA_TEST(set_get_replace_remove_order)
{
    nova_config *cfg = nt_cfg();
    const char *k = NULL, *v = NULL;
    NT_CHECK_OK(nova_config_set(cfg, "a", "1"));
    NT_CHECK_OK(nova_config_set(cfg, "b", "2"));
    NT_CHECK_OK(nova_config_set(cfg, "c", "3"));
    NT_CHECK_INT(nova_config_count(cfg), 3);
    NT_CHECK_STR(nt_get(cfg, "b"), "2");
    NT_CHECK(nova_config_has(cfg, "c"));
    NT_CHECK(!nova_config_has(cfg, "C")); /* case-sensitive */

    /* Replace keeps position. */
    NT_CHECK_OK(nova_config_set(cfg, "a", "one"));
    NT_CHECK_INT(nova_config_count(cfg), 3);
    NT_CHECK_OK(nova_config_entry_at(cfg, 0, &k, &v));
    NT_CHECK_STR(k, "a");
    NT_CHECK_STR(v, "one");

    NT_CHECK_STATUS(nova_config_get(cfg, "zzz", &v), NOVA_ERR_NOT_FOUND);
    NT_CHECK(strstr(nova_error_last_message(), "zzz") != NULL);

    NT_CHECK_OK(nova_config_remove(cfg, "b"));
    NT_CHECK_STATUS(nova_config_remove(cfg, "b"), NOVA_ERR_NOT_FOUND);
    NT_CHECK_INT(nova_config_count(cfg), 2);
    NT_CHECK_OK(nova_config_entry_at(cfg, 1, &k, &v));
    NT_CHECK_STR(k, "c");
    NT_CHECK_STR(nt_get(cfg, "c"), "3");
    NT_CHECK(nt_get(cfg, "b") == NULL);
    NT_CHECK_STATUS(nova_config_entry_at(cfg, 2, &k, &v), NOVA_ERR_OUT_OF_RANGE);
    NT_CHECK_STATUS(nova_config_entry_at(NULL, 0, &k, &v), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_OK(nova_config_entry_at(cfg, 0, NULL, NULL));

    nova_config_clear(cfg);
    NT_CHECK_INT(nova_config_count(cfg), 0);
    NT_CHECK(!nova_config_has(cfg, "a"));
    NT_CHECK_OK(nova_config_set(cfg, "after.clear", "ok"));
    NT_CHECK_STR(nt_get(cfg, "after.clear"), "ok");
    nova_config_destroy(cfg);
}

NOVA_TEST(set_n_and_value_validation)
{
    nova_config *cfg = nt_cfg();
    NT_CHECK_OK(nova_config_set_n(cfg, "k", "hello world", 5));
    NT_CHECK_STR(nt_get(cfg, "k"), "hello");
    NT_CHECK_STATUS(nova_config_set_n(cfg, "k", "a\0b", 3), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_STATUS(nova_config_set(cfg, "k", "bad \xff utf8"), NOVA_ERR_ENCODING);
    NT_CHECK_STATUS(nova_config_set(cfg, "k", "\xc0\x80"), NOVA_ERR_ENCODING);      /* overlong NUL */
    NT_CHECK_STATUS(nova_config_set(cfg, "k", "\xed\xa0\x80"), NOVA_ERR_ENCODING);  /* surrogate */
    NT_CHECK_STATUS(nova_config_set(cfg, "k", "\xf4\x90\x80\x80"), NOVA_ERR_ENCODING); /* > U+10FFFF */
    NT_CHECK_STATUS(nova_config_set(cfg, "k", "\xe2\x82"), NOVA_ERR_ENCODING);      /* truncated */
    NT_CHECK_STR(nt_get(cfg, "k"), "hello"); /* failed sets leave the old value */
    NT_CHECK_OK(nova_config_set(cfg, "k", "caf\xc3\xa9 \xf0\x9f\x98\x80"));
    NT_CHECK_STR(nt_get(cfg, "k"), "caf\xc3\xa9 \xf0\x9f\x98\x80");
    nova_config_destroy(cfg);
}

static bool nt_collect(void *ud, const char *key, const char *value)
{
    char *out = (char *)ud;
    strcat(out, key);
    strcat(out, "=");
    strcat(out, value);
    strcat(out, ";");
    return strcmp(key, "stop") != 0;
}

NOVA_TEST(foreach_order_and_early_stop)
{
    nova_config *cfg = nt_cfg();
    char out[256] = "";
    NT_CHECK_OK(nova_config_set(cfg, "z", "1"));
    NT_CHECK_OK(nova_config_set(cfg, "a", "2"));
    NT_CHECK_OK(nova_config_set(cfg, "stop", "3"));
    NT_CHECK_OK(nova_config_set(cfg, "never", "4"));
    nova_config_foreach(cfg, nt_collect, out);
    NT_CHECK_STR(out, "z=1;a=2;stop=3;");
    nova_config_destroy(cfg);
}

NOVA_TEST(many_keys_grow_and_remove)
{
    nova_config *cfg = nt_cfg();
    char key[32], val[32];
    int i;
    for (i = 0; i < 5000; i++) {
        snprintf(key, sizeof key, "key.%d", i);
        snprintf(val, sizeof val, "%d", i * 7);
        NT_REQUIRE_OK(nova_config_set(cfg, key, val));
    }
    NT_CHECK_INT(nova_config_count(cfg), 5000);
    for (i = 0; i < 5000; i += 2) {
        snprintf(key, sizeof key, "key.%d", i);
        NT_REQUIRE_OK(nova_config_remove(cfg, key));
    }
    NT_CHECK_INT(nova_config_count(cfg), 2500);
    for (i = 0; i < 5000; i++) {
        int64_t v = -1;
        snprintf(key, sizeof key, "key.%d", i);
        if (i % 2 == 0) {
            NT_CHECK(!nova_config_has(cfg, key));
        } else {
            NT_CHECK_OK(nova_config_get_int(cfg, key, &v));
            NT_CHECK_INT(v, i * 7);
        }
    }
    /* Order of the survivors is preserved. */
    {
        const char *k = NULL;
        NT_CHECK_OK(nova_config_entry_at(cfg, 0, &k, NULL));
        NT_CHECK_STR(k, "key.1");
        NT_CHECK_OK(nova_config_entry_at(cfg, 2499, &k, NULL));
        NT_CHECK_STR(k, "key.4999");
    }
    nova_config_destroy(cfg);
}

/* ---------------------------------------------------------- typed accessors */

NOVA_TEST(integers)
{
    nova_config *cfg = nt_cfg();
    int64_t v = 0;
    static const struct {
        const char *text;
        nova_status st;
        int64_t value;
    } cases[] = {
        {"0", NOVA_OK, 0},
        {"42", NOVA_OK, 42},
        {"-42", NOVA_OK, -42},
        {"+7", NOVA_OK, 7},
        {"1_000_000", NOVA_OK, 1000000},
        {"0x1F", NOVA_OK, 31},
        {"0XfF", NOVA_OK, 255},
        {"-0x10", NOVA_OK, -16},
        {"0o17", NOVA_OK, 15},
        {"0b1011", NOVA_OK, 11},
        {"007", NOVA_OK, 7},
        {"9223372036854775807", NOVA_OK, INT64_MAX},
        {"-9223372036854775808", NOVA_OK, INT64_MIN},
        {"0x7fffffffffffffff", NOVA_OK, INT64_MAX},
        {"-0x8000000000000000", NOVA_OK, INT64_MIN},
        {"9223372036854775808", NOVA_ERR_OUT_OF_RANGE, 0},
        {"-9223372036854775809", NOVA_ERR_OUT_OF_RANGE, 0},
        {"99999999999999999999999", NOVA_ERR_OUT_OF_RANGE, 0},
        {"", NOVA_ERR_PARSE, 0},
        {"-", NOVA_ERR_PARSE, 0},
        {"0x", NOVA_ERR_PARSE, 0},
        {" 1", NOVA_ERR_PARSE, 0},
        {"1 ", NOVA_ERR_PARSE, 0},
        {"1.5", NOVA_ERR_PARSE, 0},
        {"12abc", NOVA_ERR_PARSE, 0},
        {"_1", NOVA_ERR_PARSE, 0},
        {"1_", NOVA_ERR_PARSE, 0},
        {"1__0", NOVA_ERR_PARSE, 0},
        {"0b102", NOVA_ERR_PARSE, 0},
        {"0o8", NOVA_ERR_PARSE, 0},
        {"--1", NOVA_ERR_PARSE, 0},
    };
    size_t i;
    for (i = 0; i < NOVA_ARRAY_SIZE(cases); i++) {
        nova_status st;
        NT_REQUIRE_OK(nova_config_set(cfg, "n", cases[i].text));
        v = 12345;
        st = nova_config_get_int(cfg, "n", &v);
        if (st != cases[i].st) {
            fprintf(stderr, "    case '%s'\n", cases[i].text);
        }
        NT_CHECK_STATUS(st, cases[i].st);
        if (cases[i].st == NOVA_OK) {
            NT_CHECK_INT(v, cases[i].value);
        } else {
            NT_CHECK_INT(v, 12345); /* untouched on failure */
        }
    }
    NT_CHECK_OK(nova_config_set_int(cfg, "min", INT64_MIN));
    NT_CHECK_STR(nt_get(cfg, "min"), "-9223372036854775808");
    NT_CHECK_OK(nova_config_get_int(cfg, "min", &v));
    NT_CHECK(v == INT64_MIN);
    NT_CHECK_STATUS(nova_config_get_int(cfg, "missing", &v), NOVA_ERR_NOT_FOUND);
    NT_CHECK_STATUS(nova_config_get_int(cfg, "min", NULL), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_INT(nova_config_get_int_or(cfg, "missing", 9), 9);
    NT_CHECK_OK(nova_config_set(cfg, "bad", "x"));
    NT_CHECK_INT(nova_config_get_int_or(cfg, "bad", 9), 9);
    NT_CHECK(nova_config_get_int_or(cfg, "min", 9) == INT64_MIN);
    nova_config_destroy(cfg);
}

NOVA_TEST(booleans)
{
    nova_config *cfg = nt_cfg();
    static const char *const yes[] = {"true", "TRUE", "True", "yes", "YES", "on", "On", "1"};
    static const char *const no[] = {"false", "FALSE", "no", "No", "off", "OFF", "0"};
    static const char *const bad[] = {"", "2", "tru", "truee", "yes!", " true", "y", "n", "-1"};
    size_t i;
    bool b;
    for (i = 0; i < NOVA_ARRAY_SIZE(yes); i++) {
        NT_REQUIRE_OK(nova_config_set(cfg, "b", yes[i]));
        b = false;
        NT_CHECK_OK(nova_config_get_bool(cfg, "b", &b));
        NT_CHECK(b == true);
    }
    for (i = 0; i < NOVA_ARRAY_SIZE(no); i++) {
        NT_REQUIRE_OK(nova_config_set(cfg, "b", no[i]));
        b = true;
        NT_CHECK_OK(nova_config_get_bool(cfg, "b", &b));
        NT_CHECK(b == false);
    }
    for (i = 0; i < NOVA_ARRAY_SIZE(bad); i++) {
        NT_REQUIRE_OK(nova_config_set(cfg, "b", bad[i]));
        NT_CHECK_STATUS(nova_config_get_bool(cfg, "b", &b), NOVA_ERR_PARSE);
        NT_CHECK(nova_config_get_bool_or(cfg, "b", true) == true);
    }
    NT_CHECK_OK(nova_config_set_bool(cfg, "t", true));
    NT_CHECK_STR(nt_get(cfg, "t"), "true");
    NT_CHECK_OK(nova_config_set_bool(cfg, "f", false));
    NT_CHECK_STR(nt_get(cfg, "f"), "false");
    NT_CHECK(nova_config_get_bool_or(cfg, "t", false) == true);
    NT_CHECK(nova_config_get_bool_or(cfg, "missing", true) == true);

    /* *_or accessors never touch the thread's error record. */
    nova_error_clear();
    (void)nova_config_get_bool_or(cfg, "b", false);
    (void)nova_config_get_int_or(cfg, "b", 0);
    (void)nova_config_get_double_or(cfg, "b", 0.0);
    (void)nova_config_get_string_or(cfg, "missing", NULL);
    NT_CHECK_INT(nova_error_last_status(), NOVA_OK);
    nova_config_destroy(cfg);
}

NOVA_TEST(doubles)
{
    nova_config *cfg = nt_cfg();
    double d = 0.0;
    static const struct {
        const char *text;
        nova_status st;
        double value;
    } cases[] = {
        {"0", NOVA_OK, 0.0},
        {"1.5", NOVA_OK, 1.5},
        {"-2.25", NOVA_OK, -2.25},
        {"+3", NOVA_OK, 3.0},
        {"1e3", NOVA_OK, 1000.0},
        {"1E-2", NOVA_OK, 0.01},
        {".5", NOVA_OK, 0.5},
        {"5.", NOVA_OK, 5.0},
        {"1e-400", NOVA_OK, 0.0}, /* underflow: nearest value */
        {"1e400", NOVA_ERR_OUT_OF_RANGE, 0.0},
        {"-1e400", NOVA_ERR_OUT_OF_RANGE, 0.0},
        {"", NOVA_ERR_PARSE, 0.0},
        {"abc", NOVA_ERR_PARSE, 0.0},
        {"nan", NOVA_ERR_PARSE, 0.0},
        {"inf", NOVA_ERR_PARSE, 0.0},
        {"0x1p3", NOVA_ERR_PARSE, 0.0},
        {"1,5", NOVA_ERR_PARSE, 0.0},
        {" 1", NOVA_ERR_PARSE, 0.0},
        {"1.5.5", NOVA_ERR_PARSE, 0.0},
        {"e5", NOVA_ERR_PARSE, 0.0},
    };
    size_t i;
    for (i = 0; i < NOVA_ARRAY_SIZE(cases); i++) {
        nova_status st;
        NT_REQUIRE_OK(nova_config_set(cfg, "d", cases[i].text));
        d = 777.0;
        st = nova_config_get_double(cfg, "d", &d);
        if (st != cases[i].st) {
            fprintf(stderr, "    case '%s'\n", cases[i].text);
        }
        NT_CHECK_STATUS(st, cases[i].st);
        if (st == NOVA_OK) {
            NT_CHECK(d == cases[i].value);
        } else {
            NT_CHECK(d == 777.0);
        }
    }
    NT_CHECK(nova_config_get_double_or(cfg, "missing", 2.5) == 2.5);
    nova_config_destroy(cfg);
}

NOVA_TEST(doubles_round_trip_shortest)
{
    nova_config *cfg = nt_cfg();
    static const double values[] = {0.1, 1.0 / 3.0, 1e-300, 1e300, -0.0, 123456789.125, DBL_MAX, DBL_MIN,
                                    4.9406564584124654e-324, 2.5, 100.0};
    size_t i;
    for (i = 0; i < NOVA_ARRAY_SIZE(values); i++) {
        double back = 0.0;
        NT_REQUIRE_OK(nova_config_set_double(cfg, "d", values[i]));
        NT_CHECK_OK(nova_config_get_double(cfg, "d", &back));
        NT_CHECK(back == values[i]);
        NT_CHECK(memcmp(&back, &values[i], sizeof back) == 0); /* also sign of zero */
    }
    NT_CHECK_OK(nova_config_set_double(cfg, "d", 0.1));
    NT_CHECK_STR(nt_get(cfg, "d"), "0.1");
    NT_CHECK_OK(nova_config_set_double(cfg, "d", 2.5));
    NT_CHECK_STR(nt_get(cfg, "d"), "2.5");
    NT_CHECK_STATUS(nova_config_set_double(cfg, "d", HUGE_VAL), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_STATUS(nova_config_set_double(cfg, "d", -HUGE_VAL), NOVA_ERR_INVALID_ARGUMENT);
    {
        volatile double zero = 0.0;
        NT_CHECK_STATUS(nova_config_set_double(cfg, "d", zero / zero), NOVA_ERR_INVALID_ARGUMENT);
    }
    nova_config_destroy(cfg);
}

NOVA_TEST(doubles_ignore_c_locale)
{
    /* A locale with ',' as decimal separator must not affect parsing or
     * formatting. Try a few common names; skip silently if none exist. */
    static const char *const names[] = {"de_DE.UTF-8", "de_DE.utf8", "fr_FR.UTF-8", "de_DE", "German_Germany.1252",
                                        "de-DE"};
    const char *old = setlocale(LC_NUMERIC, NULL);
    char saved[128];
    size_t i;
    bool switched = false;
    snprintf(saved, sizeof saved, "%s", old != NULL ? old : "C");
    for (i = 0; i < NOVA_ARRAY_SIZE(names) && !switched; i++) {
        switched = setlocale(LC_NUMERIC, names[i]) != NULL;
    }
    if (!switched) {
        fprintf(stdout, "    (no comma-decimal locale installed; locale check skipped)\n");
        return;
    }
    {
        nova_config *cfg = nt_cfg();
        double d = 0.0;
        NT_CHECK_OK(nova_config_set_double(cfg, "d", 1.5));
        NT_CHECK_STR(nt_get(cfg, "d"), "1.5");
        NT_CHECK_OK(nova_config_set(cfg, "d", "2.75"));
        NT_CHECK_OK(nova_config_get_double(cfg, "d", &d));
        NT_CHECK(d == 2.75);
        NT_CHECK_OK(nova_config_set(cfg, "d", "2,75"));
        NT_CHECK_STATUS(nova_config_get_double(cfg, "d", &d), NOVA_ERR_PARSE);
        nova_config_destroy(cfg);
    }
    setlocale(LC_NUMERIC, saved);
}

/* -------------------------------------------------------------- INI parser */

static nova_status nt_parse(nova_config *cfg, const char *text, nova_config_parse_error *err)
{
    return nova_config_parse(cfg, text, strlen(text), err);
}

NOVA_TEST(ini_full_grammar)
{
    nova_config *cfg = nt_cfg();
    nova_config_parse_error err = {99, 99};
    const char *text =
        "\xEF\xBB\xBF"                     /* BOM */
        "# comment\n"
        "; another comment\n"
        "\n"
        "top = level\r\n"
        "  indented=value with spaces   \n"
        "empty =\n"
        "url = http://example.com/a#frag\n"  /* '#' not preceded by blank */
        "inline = value # trailing comment\n"
        "inline2 = value\t; semicolon comment\n"
        "[server]\n"
        "host = localhost\n"
        "port = 8080\n"
        "[ log.file ]   # section comment\n"
        "path = \"/var/log/app.log\"\n"
        "quoted = \"  keep  spaces  \"   ; comment\n"
        "escapes = \"q\\\" b\\\\ n\\n t\\t r\\r u\\u00e9\\u20AC\"\n"
        "hash_in_quotes = \"a # b ; c\"\n"
        "[]\n"
        "again = top\n"
        "top = replaced\n";
    NT_REQUIRE_OK(nt_parse(cfg, text, &err));
    NT_CHECK_INT(err.line, 0);
    NT_CHECK_STR(nt_get(cfg, "top"), "replaced");
    NT_CHECK_STR(nt_get(cfg, "indented"), "value with spaces");
    NT_CHECK_STR(nt_get(cfg, "empty"), "");
    NT_CHECK_STR(nt_get(cfg, "url"), "http://example.com/a#frag");
    NT_CHECK_STR(nt_get(cfg, "inline"), "value");
    NT_CHECK_STR(nt_get(cfg, "inline2"), "value");
    NT_CHECK_STR(nt_get(cfg, "server.host"), "localhost");
    NT_CHECK_INT(nova_config_get_int_or(cfg, "server.port", 0), 8080);
    NT_CHECK_STR(nt_get(cfg, "log.file.path"), "/var/log/app.log");
    NT_CHECK_STR(nt_get(cfg, "log.file.quoted"), "  keep  spaces  ");
    NT_CHECK_STR(nt_get(cfg, "log.file.escapes"), "q\" b\\ n\n t\t r\r u\xc3\xa9\xe2\x82\xac");
    NT_CHECK_STR(nt_get(cfg, "log.file.hash_in_quotes"), "a # b ; c");
    NT_CHECK_STR(nt_get(cfg, "again"), "top");
    NT_CHECK_INT(nova_config_count(cfg), 13);
    {
        const char *k = NULL;
        NT_CHECK_OK(nova_config_entry_at(cfg, 0, &k, NULL));
        NT_CHECK_STR(k, "top");
    }
    nova_config_destroy(cfg);
}

NOVA_TEST(ini_edge_cases)
{
    nova_config *cfg = nt_cfg();
    NT_CHECK_OK(nova_config_parse(cfg, NULL, 0, NULL));
    NT_CHECK_OK(nova_config_parse(cfg, "", 0, NULL));
    NT_CHECK_OK(nt_parse(cfg, "\n\n\r\n   \n\t\n", NULL));
    NT_CHECK_OK(nt_parse(cfg, "no_newline_at_end=1", NULL));
    NT_CHECK_STR(nt_get(cfg, "no_newline_at_end"), "1");
    NT_CHECK_OK(nt_parse(cfg, "a=b=c", NULL));
    NT_CHECK_STR(nt_get(cfg, "a"), "b=c");
    NT_CHECK_OK(nt_parse(cfg, "q=\"\"", NULL));
    NT_CHECK_STR(nt_get(cfg, "q"), "");
    NT_CHECK_OK(nt_parse(cfg, "u=caf\xc3\xa9", NULL));
    NT_CHECK_STR(nt_get(cfg, "u"), "caf\xc3\xa9");
    NT_CHECK_OK(nt_parse(cfg, "c=#notacomment", NULL));
    NT_CHECK_STR(nt_get(cfg, "c"), "#notacomment");
    /* Text passed with an explicit length is not required to be NUL-terminated. */
    NT_CHECK_OK(nova_config_parse(cfg, "len=12345", 7, NULL));
    NT_CHECK_STR(nt_get(cfg, "len"), "123");
    /* Long section + key exercise heap paths for the composed key. */
    {
        char text[700];
        char key[700];
        memset(text, 0, sizeof text);
        strcpy(text, "[");
        memset(text + 1, 's', 300);
        strcat(text, "]\n");
        memset(text + strlen(text), 'k', 300);
        strcat(text, " = v\n");
        NT_CHECK_OK(nt_parse(cfg, text, NULL));
        memset(key, 's', 300);
        key[300] = '.';
        memset(key + 301, 'k', 300);
        key[601] = '\0';
        NT_CHECK_STR(nt_get(cfg, key), "v");
    }
    nova_config_destroy(cfg);
}

NOVA_TEST(ini_syntax_errors)
{
    static const struct {
        const char *text;
        nova_status st;
        size_t line, column;
    } cases[] = {
        {"novalue\n", NOVA_ERR_PARSE, 1, 8},
        {"a = 1\nb 2\n", NOVA_ERR_PARSE, 2, 3},
        {"= value\n", NOVA_ERR_PARSE, 1, 1},
        {"bad key = 1\n", NOVA_ERR_PARSE, 1, 5},
        {"k\xc3\xa9y = 1\n", NOVA_ERR_PARSE, 1, 1},
        {"[unterminated\n", NOVA_ERR_PARSE, 1, 1},
        {"[bad name]\n", NOVA_ERR_PARSE, 1, 2},
        {"[ok] junk\n", NOVA_ERR_PARSE, 1, 5},
        {"x = \"unterminated\n", NOVA_ERR_PARSE, 1, 5},
        {"x = \"ends with backslash\\", NOVA_ERR_PARSE, 1, 5},
        {"x = \"a\" junk\n", NOVA_ERR_PARSE, 1, 8},
        {"x = \"\\q\"\n", NOVA_ERR_PARSE, 1, 6},
        {"x = \"\\u12\"\n", NOVA_ERR_PARSE, 1, 6},
        {"x = \"\\u12G4\"\n", NOVA_ERR_PARSE, 1, 6},
        {"x = \"\\u0000\"\n", NOVA_ERR_PARSE, 1, 6},
        {"x = \"\\uD800\"\n", NOVA_ERR_PARSE, 1, 6},
        {"ok = 1\n\nx = \xff\n", NOVA_ERR_ENCODING, 3, 5},
        {"\xEF\xBB\xBFnovalue", NOVA_ERR_PARSE, 1, 8},
    };
    size_t i;
    for (i = 0; i < NOVA_ARRAY_SIZE(cases); i++) {
        nova_config *cfg = nt_cfg();
        nova_config_parse_error err = {0, 0};
        nova_status st = nt_parse(cfg, cases[i].text, &err);
        if (st != cases[i].st || err.line != cases[i].line || err.column != cases[i].column) {
            fprintf(stderr, "    case %zu: got %s at %zu:%zu (%s)\n", i, nova_status_name(st), err.line, err.column,
                    nova_error_last_message());
        }
        NT_CHECK_STATUS(st, cases[i].st);
        NT_CHECK_INT(err.line, cases[i].line);
        NT_CHECK_INT(err.column, cases[i].column);
        NT_CHECK(strstr(nova_error_last_message(), "line") != NULL);
        nova_config_destroy(cfg);
    }
    /* Entries before the error remain. */
    {
        nova_config *cfg = nt_cfg();
        NT_CHECK_STATUS(nt_parse(cfg, "a=1\nb=2\nbroken\nc=3\n", NULL), NOVA_ERR_PARSE);
        NT_CHECK_STR(nt_get(cfg, "a"), "1");
        NT_CHECK_STR(nt_get(cfg, "b"), "2");
        NT_CHECK(!nova_config_has(cfg, "c"));
        nova_config_destroy(cfg);
    }
    /* Embedded NUL. */
    {
        nova_config *cfg = nt_cfg();
        nova_config_parse_error err = {0, 0};
        NT_CHECK_STATUS(nova_config_parse(cfg, "a=1\nb=\0x\n", 9, &err), NOVA_ERR_PARSE);
        NT_CHECK_INT(err.line, 2);
        NT_CHECK_INT(err.column, 3);
        NT_CHECK_STATUS(nova_config_parse(NULL, "", 0, NULL), NOVA_ERR_INVALID_ARGUMENT);
        NT_CHECK_STATUS(nova_config_parse(cfg, NULL, 3, NULL), NOVA_ERR_INVALID_ARGUMENT);
        nova_config_destroy(cfg);
    }
}

/* ------------------------------------------------------------------- files */

static void nt_temp_path(char *buf, size_t size, const char *name)
{
    const char *dir = getenv("NOVA_TEST_TMPDIR");
    if (dir == NULL || dir[0] == '\0') {
        dir = ".";
    }
    snprintf(buf, size, "%s/%s", dir, name);
}

NOVA_TEST(load_file)
{
    nova_config *cfg = nt_cfg();
    char path[1024];
    FILE *f;
    nova_config_parse_error err = {0, 0};
    nt_temp_path(path, sizeof path, "nova_test_config.ini");
    f = fopen(path, "wb");
    NT_REQUIRE(f != NULL);
    fputs("[db]\nname = test\nport = 5432\n", f);
    fclose(f);
    NT_CHECK_OK(nova_config_load_file(cfg, path, &err));
    NT_CHECK_STR(nt_get(cfg, "db.name"), "test");
    NT_CHECK_INT(nova_config_get_int_or(cfg, "db.port", 0), 5432);

    /* Syntax error reported with the file name as context. */
    f = fopen(path, "wb");
    NT_REQUIRE(f != NULL);
    fputs("ok = 1\noops\n", f);
    fclose(f);
    NT_CHECK_STATUS(nova_config_load_file(cfg, path, &err), NOVA_ERR_PARSE);
    NT_CHECK_INT(err.line, 2);
    NT_CHECK(strstr(nova_error_last_message(), "nova_test_config.ini") != NULL);
    NT_CHECK(strstr(nova_error_last_message(), "line 2") != NULL);
    remove(path);

    /* Large file (> internal read chunk) */
    f = fopen(path, "wb");
    NT_REQUIRE(f != NULL);
    {
        int i;
        for (i = 0; i < 3000; i++) fprintf(f, "key%d = value number %d\n", i, i);
    }
    fclose(f);
    nova_config_clear(cfg);
    NT_CHECK_OK(nova_config_load_file(cfg, path, NULL));
    NT_CHECK_INT(nova_config_count(cfg), 3000);
    NT_CHECK_STR(nt_get(cfg, "key2999"), "value number 2999");
    remove(path);

    NT_CHECK_STATUS(nova_config_load_file(cfg, path, &err), NOVA_ERR_NOT_FOUND);
    NT_CHECK(nova_error_last()->sys_code != 0);
    NT_CHECK_STATUS(nova_config_load_file(cfg, NULL, NULL), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_STATUS(nova_config_load_file(NULL, path, NULL), NOVA_ERR_INVALID_ARGUMENT);
    nova_config_destroy(cfg);
}

/* ------------------------------------------------------------- environment */

static void nt_setenv(const char *name, const char *value)
{
#if defined(_WIN32)
    _putenv_s(name, value);
#else
    setenv(name, value, 1);
#endif
}

static void nt_unsetenv(const char *name)
{
#if defined(_WIN32)
    _putenv_s(name, "");
#else
    unsetenv(name);
#endif
}

NOVA_TEST(load_env)
{
    nova_config *cfg = nt_cfg();
    size_t n = 99;
    nt_setenv("NOVATEST_LOG__LEVEL", "debug");
    nt_setenv("NOVATEST_PORT", "8080");
    nt_setenv("NOVATEST_FILE_PATH", "/tmp/x");
    nt_setenv("NOVATEST_BAD NAME", "skip");
    nt_setenv("NOVATESTX", "notmatched-but-prefix-is-NOVATEST_");
    NT_CHECK_OK(nova_config_load_env(cfg, "NOVATEST_", &n));
    NT_CHECK_INT(n, 3);
    NT_CHECK_STR(nt_get(cfg, "log.level"), "debug");
    NT_CHECK_INT(nova_config_get_int_or(cfg, "port", 0), 8080);
    NT_CHECK_STR(nt_get(cfg, "file_path"), "/tmp/x");
    NT_CHECK(!nova_config_has(cfg, "x"));
    NT_CHECK_STATUS(nova_config_load_env(cfg, "", &n), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_STATUS(nova_config_load_env(cfg, NULL, &n), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_STATUS(nova_config_load_env(NULL, "X", &n), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_OK(nova_config_load_env(cfg, "NOVATEST_NO_SUCH_PREFIX_", NULL));
    nt_unsetenv("NOVATEST_LOG__LEVEL");
    nt_unsetenv("NOVATEST_PORT");
    nt_unsetenv("NOVATEST_FILE_PATH");
    nt_unsetenv("NOVATEST_BAD NAME");
    nt_unsetenv("NOVATESTX");
    nova_config_destroy(cfg);
}

/* ------------------------------------------------------- allocator / OOM */

/* Run a scenario with allocation failure injected at every possible point:
 * each run must fail cleanly with OUT_OF_MEMORY (or succeed once enough
 * allocations are allowed) and must never leak. */
static nova_status nt_oom_scenario(const nova_allocator *a)
{
    nova_config *cfg = NULL;
    nova_status st;
    char key[32];
    int i;
    static const char text[] = "[section.with.a.long.name.that.needs.heap.space.for.the.composed.keys.1234567890"
                               "abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz]\n"
                               "a = 1\nb = \"quoted \\u00e9 value\"\nc = 3\n";
    NOVA_TRY(nova_config_create(&cfg, a));
    for (i = 0; i < 40; i++) {
        snprintf(key, sizeof key, "k%d", i);
        st = nova_config_set_int(cfg, key, i);
        if (st != NOVA_OK) {
            nova_config_destroy(cfg);
            return st;
        }
    }
    st = nova_config_set(cfg, "k3", "replaced");
    if (st == NOVA_OK) st = nova_config_parse(cfg, text, sizeof text - 1, NULL);
    if (st == NOVA_OK) st = nova_config_remove(cfg, "k0");
    if (st == NOVA_OK && nova_config_count(cfg) != 42) st = NOVA_ERR_UNKNOWN;
    nova_config_destroy(cfg);
    return st;
}

NOVA_TEST(out_of_memory_every_allocation)
{
    long fail_at;
    bool succeeded = false;
    for (fail_at = 0; fail_at < 1000 && !succeeded; fail_at++) {
        nt_fail_alloc fa;
        nova_allocator a = nt_fail_allocator(&fa, fail_at);
        nova_status st = nt_oom_scenario(&a);
        if (st == NOVA_OK) {
            succeeded = true;
        } else {
            NT_CHECK_STATUS(st, NOVA_ERR_OUT_OF_MEMORY);
        }
        NT_CHECK_INT(fa.live_bytes, 0);
        NT_CHECK_INT(fa.allocations, fa.frees);
    }
    NT_CHECK(succeeded);
}

NOVA_TEST(oom_on_replace_keeps_old_value)
{
    nt_fail_alloc fa;
    nova_allocator a = nt_fail_allocator(&fa, -1);
    nova_config *cfg = NULL;
    NT_REQUIRE_OK(nova_config_create(&cfg, &a));
    NT_REQUIRE_OK(nova_config_set(cfg, "k", "original"));
    fa.remaining = 0;
    NT_CHECK_STATUS(nova_config_set(cfg, "k", "new"), NOVA_ERR_OUT_OF_MEMORY);
    NT_CHECK_STR(nt_get(cfg, "k"), "original");
    NT_CHECK_STATUS(nova_config_set(cfg, "other", "x"), NOVA_ERR_OUT_OF_MEMORY);
    NT_CHECK(!nova_config_has(cfg, "other"));
    NT_CHECK_INT(nova_config_count(cfg), 1);
    fa.remaining = -1;
    nova_config_destroy(cfg);
    NT_CHECK_INT(fa.live_bytes, 0);
}

NOVA_TEST_MAIN(
    NT_ENTRY(create_destroy_and_arguments),
    NT_ENTRY(key_validation),
    NT_ENTRY(set_get_replace_remove_order),
    NT_ENTRY(set_n_and_value_validation),
    NT_ENTRY(foreach_order_and_early_stop),
    NT_ENTRY(many_keys_grow_and_remove),
    NT_ENTRY(integers),
    NT_ENTRY(booleans),
    NT_ENTRY(doubles),
    NT_ENTRY(doubles_round_trip_shortest),
    NT_ENTRY(doubles_ignore_c_locale),
    NT_ENTRY(ini_full_grammar),
    NT_ENTRY(ini_edge_cases),
    NT_ENTRY(ini_syntax_errors),
    NT_ENTRY(load_file),
    NT_ENTRY(load_env),
    NT_ENTRY(out_of_memory_every_allocation),
    NT_ENTRY(oom_on_replace_keeps_old_value))
