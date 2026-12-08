# Quick start

## 1. Build and install

```bash
git clone https://github.com/NaBrO-pixel/LibNovaDev.git && cd LibNovaDev
```

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build && ctest --test-dir build
```

```bash
sudo cmake --install build
```

(See [building.md](building.md) for Meson, options and distribution notes.)

## 2. Write a program

```c
/* hello.c */
#include <novadev/novadev.h>
#include <stdio.h>

static nova_status read_settings(nova_config *cfg)
{
    NOVA_TRY(nova_config_set_int(cfg, "workers", 4));             /* defaults */
    nova_status st = nova_config_load_file(cfg, "hello.ini", NULL);
    if (st != NOVA_OK && st != NOVA_ERR_NOT_FOUND) {
        return nova_error_trace(st, __FILE__, __LINE__, __func__);
    }
    NOVA_TRY_CTX(nova_config_load_env(cfg, "HELLO_", NULL), "reading environment");
    return NOVA_OK;
}

int main(void)
{
    nova_config *cfg = NULL;
    int64_t workers = 0;

    if (!nova_version_compatible(NOVA_VERSION)) {
        fprintf(stderr, "library/header version mismatch\n");
        return 1;
    }
    if (nova_config_create(&cfg, NULL) != NOVA_OK || read_settings(cfg) != NOVA_OK ||
        nova_config_get_int(cfg, "workers", &workers) != NOVA_OK) {
        nova_error_print(stderr, NOVA_ERROR_FORMAT_ALL);   /* message + location + trace */
        nova_config_destroy(cfg);                          /* NULL-safe */
        return 1;
    }
    printf("libNovaDev %s: %lld workers\n", nova_version_string(), (long long)workers);
    nova_config_destroy(cfg);
    return 0;
}
```

## 3. Compile

```bash
cc -std=c11 hello.c -o hello $(pkg-config --cflags --libs novadev)
```

```bash
HELLO_WORKERS=8 ./hello
```

Or with CMake:

```cmake
find_package(NovaDev 0.1 REQUIRED)
add_executable(hello hello.c)
target_link_libraries(hello PRIVATE NovaDev::novadev)
```

## 4. Learn the conventions

* Every fallible call returns `nova_status`; `NOVA_OK` is 0.
* After a failure, `nova_error_last_message()` explains what happened.
* Every `_create` has a `_destroy`; inputs are copied, returned pointers are
  borrowed. Details: [api-conventions.md](api-conventions.md).

More: [examples/](../examples/) (built and run by the test suite).
