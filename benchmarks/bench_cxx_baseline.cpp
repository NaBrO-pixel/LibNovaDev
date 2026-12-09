// C++ standard library baselines for the Phase 2 benchmarks: the same
// workloads as bench_strings.c and bench_collections.c, using std::string,
// std::vector, std::deque and std::unordered_map.
#include "nova_bench.h"

#include <cstring>
#include <deque>
#include <string>
#include <unordered_map>
#include <vector>

static uint64_t rng = 88172645463325252ull;
static uint64_t next_rand()
{
    rng ^= rng << 13;
    rng ^= rng >> 7;
    rng ^= rng << 17;
    return rng;
}

typedef std::unordered_map<uint64_t, uint64_t> u64_map;
typedef std::unordered_map<std::string, int> str_map;

int main()
{
    const size_t N = 1000000, SN = 200000, TEXT = 1 << 20;
    std::vector<uint64_t> keys(N);
    std::vector<std::string> skeys(SN);
    std::string text(TEXT, 'a');
    size_t i;

    std::printf("C++ standard library baselines\n");
    for (i = 0; i < N; i++) keys[i] = next_rand();
    for (i = 0; i < SN; i++) skeys[i] = "key:" + std::to_string(i * 7919);

    NB_RUN_BULK("std::string append 3 bytes x 1M", N, {
        std::string s;
        for (i = 0; i < N; i++) s.append("abc", 3);
        nb_sink += s.size();
    });
    NB_RUN_BULK("std::string += snprintf(\"%d,\") x 1M", N, {
        std::string s;
        char buf[16];
        for (i = 0; i < N; i++) {
            int n = std::snprintf(buf, sizeof buf, "%d,", (int)i);
            s.append(buf, (size_t)n);
        }
        nb_sink += s.size();
    });
    for (i = 0; i < TEXT; i++) text[i] = (char)('a' + (char)(i % 23));
    std::memcpy(&text[TEXT - 18], "needle in haystack", 18);
    NB_RUN_BULK("std::string::find 18-byte needle (per byte)", TEXT,
                nb_sink += text.find("needle in haystack"));

    std::vector<int> v;
    NB_RUN_BULK("std::vector push_back 1M ints", N, {
        std::vector<int>().swap(v);
        for (i = 0; i < N; i++) v.push_back((int)i);
    });
    std::deque<int> dq;
    NB_RUN_BULK("std::deque push_back + pop_front (queue of 1k)", N, {
        for (i = 0; i < 1000; i++) dq.push_back(0);
        for (i = 0; i < N; i++) {
            int x = dq.front();
            dq.pop_front();
            dq.push_back(x);
        }
        dq.clear();
    });

    u64_map *m = nullptr;
    NB_RUN_BULK("std::unordered_map insert 1M random u64", N, {
        delete m;
        m = new u64_map();
        for (i = 0; i < N; i++) (*m)[keys[i]] = keys[i];
    });
    NB_RUN_BULK("std::unordered_map lookup hit (1M keys)", N, {
        for (i = 0; i < N; i++) nb_sink += (uintptr_t)m->count(keys[i]);
    });
    NB_RUN_BULK("std::unordered_map lookup miss (1M keys)", N, {
        for (i = 0; i < N; i++) nb_sink += (uintptr_t)m->count(keys[i] ^ 0x5555555555555555ull);
    });
    NB_RUN_BULK("std::unordered_map insert 1M + remove all", 2 * N, {
        m->clear();
        for (i = 0; i < N; i++) (*m)[keys[i]] = keys[i];
        for (i = 0; i < N; i++) m->erase(keys[i]);
    });
    delete m;

    str_map *sm = nullptr;
    NB_RUN_BULK("std::unordered_map insert 200k string keys", SN, {
        delete sm;
        sm = new str_map();
        for (i = 0; i < SN; i++) (*sm)[skeys[i]] = (int)i;
    });
    NB_RUN_BULK("std::unordered_map lookup 200k string keys", SN, {
        for (i = 0; i < SN; i++) nb_sink += (uintptr_t)sm->count(skeys[i]);
    });
    delete sm;
    return 0;
}
