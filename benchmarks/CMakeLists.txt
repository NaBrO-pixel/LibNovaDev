# Benchmarks are added together with the modules they measure (Phase 2+).
# Phase 1 provides a micro-benchmark of the error and configuration paths.
add_executable(bench_core bench_core.c)
target_link_libraries(bench_core PRIVATE NovaDev::novadev)
set_target_properties(bench_core PROPERTIES C_STANDARD 11 C_EXTENSIONS OFF)
nova_apply_test_warnings(bench_core)
