variants = {}
if build_shared
  variants += {'shared': novadev_shared_dep}
endif
if build_static
  variants += {'static': novadev_static_dep}
endif

test_env = environment()
test_env.set('NOVA_TEST_TMPDIR', meson.current_build_dir())
test_env.set('ASAN_OPTIONS', 'allocator_may_return_null=1')
test_env.set('UBSAN_OPTIONS', 'print_stacktrace=1:halt_on_error=1')
test_env.set('TSAN_OPTIONS', 'halt_on_error=1:allocator_may_return_null=1')

foreach variant, dep : variants
  foreach t : ['test_core', 'test_config', 'test_errors', 'test_memory', 'test_strings', 'test_collections']
    exe = executable('@0@-@1@'.format(t, variant), '@0@.c'.format(t),
      dependencies: [dep, threads_dep])
    test('@0@-@1@'.format(t, variant), exe, env: test_env, suite: variant, timeout: 120)
  endforeach
  panic = executable('test_panic-@0@'.format(variant), 'test_panic.c', dependencies: dep)
  test('test_panic-@0@'.format(variant), find_program('python3', 'python'),
    args: [files('run_death_test.py'), panic, 'libnovadev panic: assertion failed: value == 12345'],
    suite: variant)
endforeach

if add_languages('cpp', required: false, native: false)
  foreach variant, dep : variants
    exe = executable('test_cxx-@0@'.format(variant), 'test_cxx.cpp', dependencies: dep,
      override_options: ['cpp_std=c++11'])
    test('test_cxx-@0@'.format(variant), exe, suite: variant)
  endforeach
endif
