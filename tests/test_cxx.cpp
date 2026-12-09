// Verifies that the public headers compile as C++ and link from C++ code
// (extern "C" linkage, no C-only constructs in inline functions/macros).
#include <novadev/novadev.h>

#include "nt_nodialog.h"

#include <cstdio>
#include <cstring>

namespace {

nova_status raise_from_cpp(int v)
{
    NOVA_CHECK_ARG(v > 0);
    return NOVA_OK;
}

nova_status propagate_from_cpp(int v)
{
    NOVA_TRY_CTX(raise_from_cpp(v), "in C++ caller");
    return NOVA_OK;
}

int failures = 0;

void check(bool ok, const char *what)
{
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        failures++;
    }
}

} // namespace

int main()
{
    nt_disable_crash_dialogs();
    check(nova_version_compatible(NOVA_VERSION), "version compatible");
    check(std::strcmp(nova_status_name(NOVA_ERR_PARSE), "NOVA_ERR_PARSE") == 0, "status name");

    size_t out = 0;
    check(!nova_size_add_overflow(2, 3, &out) && out == 5, "inline helper");

    nova_config *cfg = nullptr;
    check(nova_config_create(&cfg, nullptr) == NOVA_OK, "config create");
    check(nova_config_set_int(cfg, "answer", 42) == NOVA_OK, "config set");
    check(nova_config_get_int_or(cfg, "answer", 0) == 42, "config get");
    nova_config_destroy(cfg);

    check(propagate_from_cpp(0) == NOVA_ERR_INVALID_ARGUMENT, "propagate");
    check(std::strcmp(nova_error_last_message(), "in C++ caller: invalid argument: v > 0") == 0, "message");
    check(nova_error_last()->trace_count == 1, "trace");

    void *p = nova_allocator_alloc(nullptr, 64, 64);
    check(p != nullptr && (reinterpret_cast<uintptr_t>(p) % 64) == 0, "aligned alloc");
    nova_allocator_free(nullptr, p, 64, 64);

    std::printf("C++ compatibility: %s\n", failures == 0 ? "ok" : "FAILED");
    return failures == 0 ? 0 : 1;
}
