/*
 * Example: request-scoped memory with an arena, object recycling with a
 * pool, and leak/overrun checking with a tracker.
 *
 * Each simulated "request" builds a few strings and a parsed list in an
 * arena, then releases everything at once with nova_arena_restore(). All
 * memory is drawn through a tracker, which proves at the end that nothing
 * leaked.
 */
#include <novadev/novadev.h>

#include <stdio.h>
#include <string.h>

typedef struct item {
    char *name;
    int qty;
    struct item *next;
} item;

/* Parse "name:qty,name:qty,..." into a linked list allocated in the arena. */
static nova_status parse_items(nova_arena *arena, const char *text, item **out)
{
    nova_strview rest = nova_sv(text), tok;
    item *head = NULL, **tail = &head;
    while (nova_sv_split_char_next(&rest, ',', &tok)) {
        nova_strview name;
        int64_t qty = 0;
        item *it;
        if (!nova_sv_split_char_next(&tok, ':', &name) || tok.data == NULL) {
            return NOVA_ERROR(NOVA_ERR_PARSE, "expected name:qty, got '%.*s'", NOVA_SV_ARG(name));
        }
        NOVA_TRY_CTX(nova_sv_parse_int64(nova_sv_trim(tok), &qty), "quantity of '%.*s'", NOVA_SV_ARG(name));
        it = (item *)nova_arena_alloc(arena, sizeof(*it), NOVA_ALIGNOF(item));
        if (it == NULL) {
            return nova_error_last_status();
        }
        name = nova_sv_trim(name);
        it->name = nova_arena_strndup(arena, name.data, name.length);
        if (it->name == NULL) {
            return nova_error_last_status();
        }
        it->qty = (int)qty;
        it->next = NULL;
        *tail = it;
        tail = &it->next;
    }
    *out = head;
    return NOVA_OK;
}

static nova_status handle_request(nova_arena *arena, const char *body)
{
    nova_arena_mark mark = nova_arena_save(arena);
    item *list = NULL, *it;
    int total = 0;
    nova_status st = parse_items(arena, body, &list);
    if (st == NOVA_OK) {
        for (it = list; it != NULL; it = it->next) total += it->qty;
        printf("request ok: %d items in total\n", total);
    } else {
        printf("request rejected: %s\n", nova_error_last_message());
    }
    /* Everything the request allocated goes away here, success or not. */
    (void)nova_arena_restore(arena, mark);
    return st;
}

int main(void)
{
    nova_tracker *tracker = NULL;
    nova_arena *arena = NULL;
    nova_pool *pool = NULL;
    nova_memory_stats st;
    const char *requests[] = {"apple:3, pear:2", "bread:1,milk:2,eggs:12", "broken:x"};
    void *objs[100];
    size_t i;

    if (nova_tracker_create(&tracker, NULL, NOVA_TRACKER_LEAKS | NOVA_TRACKER_GUARDS) != NOVA_OK ||
        nova_arena_create(&arena, 4096, nova_tracker_allocator(tracker)) != NOVA_OK ||
        nova_pool_create(&pool, 48, 0, 0, nova_tracker_allocator(tracker)) != NOVA_OK) {
        nova_error_print(stderr, NOVA_ERROR_FORMAT_ALL);
        return 1;
    }

    for (i = 0; i < NOVA_ARRAY_SIZE(requests); i++) {
        (void)handle_request(arena, requests[i]);
    }

    /* Pool: allocate and recycle fixed-size objects. */
    for (i = 0; i < 100; i++) objs[i] = nova_pool_alloc(pool);
    for (i = 0; i < 100; i++) nova_pool_free(pool, objs[i]);
    nova_pool_stats(pool, &st);
    printf("pool: %llu allocations, peak %zu objects\n", (unsigned long long)st.total_allocations,
           st.peak_blocks_in_use);

    nova_arena_stats(arena, &st);
    printf("arena: peak %zu bytes in use, %zu bytes reserved\n", st.peak_bytes_in_use, st.bytes_reserved);

    nova_pool_destroy(pool);
    nova_arena_destroy(arena);

    if (nova_tracker_check(tracker) != NOVA_OK || nova_tracker_report_leaks(tracker, stderr) != 0) {
        nova_tracker_destroy(tracker);
        return 1;
    }
    nova_tracker_stats(tracker, &st);
    printf("tracker: %llu allocations, peak %zu bytes, no leaks, no overruns\n",
           (unsigned long long)st.total_allocations, st.peak_bytes_in_use);
    nova_tracker_destroy(tracker);
    return 0;
}
