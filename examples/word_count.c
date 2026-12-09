/*
 * Example: count words in a text with string views, a string-keyed hash map
 * and an array, then print the most frequent words.
 *
 * Usage: example_word_count [file]   (without a file, a built-in text is used)
 */
#include <novadev/novadev.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct word_count {
    const char *word; /* owned by the map */
    int count;
} word_count;

static int by_count_desc(const void *a, const void *b)
{
    const word_count *x = (const word_count *)a, *y = (const word_count *)b;
    if (x->count != y->count) return y->count - x->count;
    return strcmp(x->word, y->word);
}

static const char builtin_text[] =
    "It was the best of times, it was the worst of times, it was the age of\n"
    "wisdom, it was the age of foolishness, it was the epoch of belief, it was\n"
    "the epoch of incredulity, it was the season of Light, it was the season of\n"
    "Darkness, it was the spring of hope, it was the winter of despair.\n";

static nova_status count_words(nova_hashmap *counts, nova_strview text)
{
    nova_string word = NOVA_STRING_INIT;
    nova_status st = NOVA_OK;
    size_t i = 0;
    while (i <= text.length && st == NOVA_OK) {
        char c = i < text.length ? text.data[i] : ' ';
        bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '\'' ||
                      (unsigned char)c >= 0x80; /* keep UTF-8 sequences intact */
        if (letter) {
            st = nova_string_append_char(&word, c);
        } else if (word.length > 0) {
            int *n = NULL;
            nova_string_to_lower(&word);
            st = nova_hashmap_get_or_insert(counts, nova_string_cstr(&word), (void **)&n, NULL);
            if (st == NOVA_OK) (*n)++;
            nova_string_clear(&word);
        }
        i++;
    }
    nova_string_deinit(&word);
    return st;
}

int main(int argc, char **argv)
{
    nova_hashmap *counts = NULL;
    nova_hashmap_options opts;
    nova_array ranking;
    nova_hashmap_iter it;
    const void *key;
    void *value;
    nova_string text = NOVA_STRING_INIT;
    size_t i;

    if (argc > 1) {
        FILE *f = fopen(argv[1], "rb");
        char buf[4096];
        size_t n;
        if (f == NULL) {
            fprintf(stderr, "cannot open %s\n", argv[1]);
            return 1;
        }
        while ((n = fread(buf, 1, sizeof buf, f)) > 0) {
            if (nova_string_append(&text, nova_sv_n(buf, n)) != NOVA_OK) {
                fclose(f);
                return 1;
            }
        }
        fclose(f);
    } else if (nova_string_assign_cstr(&text, builtin_text) != NOVA_OK) {
        return 1;
    }
    if (!nova_utf8_valid(text.data, text.length)) {
        fprintf(stderr, "input is not valid UTF-8\n");
        nova_string_deinit(&text);
        return 1;
    }

    memset(&opts, 0, sizeof opts);
    opts.value_size = sizeof(int);
    opts.flags = NOVA_HASHMAP_STRING_KEYS;
    if (nova_hashmap_create(&counts, &opts) != NOVA_OK || count_words(counts, nova_string_view(&text)) != NOVA_OK ||
        nova_array_init(&ranking, sizeof(word_count), NULL) != NOVA_OK) {
        nova_error_print(stderr, NOVA_ERROR_FORMAT_ALL);
        return 1;
    }

    it = nova_hashmap_iter_init(counts);
    while (nova_hashmap_next(&it, &key, &value)) {
        word_count wc;
        wc.word = (const char *)key;
        wc.count = *(int *)value;
        if (nova_array_push(&ranking, &wc) != NOVA_OK) return 1;
    }
    nova_array_sort(&ranking, by_count_desc);

    printf("%zu distinct words; top 5:\n", nova_hashmap_count(counts));
    for (i = 0; i < ranking.length && i < 5; i++) {
        const word_count *wc = (const word_count *)nova_array_get(&ranking, i);
        printf("  %-8s %d\n", wc->word, wc->count);
    }

    nova_array_deinit(&ranking);
    nova_hashmap_destroy(counts);
    nova_string_deinit(&text);
    return 0;
}
