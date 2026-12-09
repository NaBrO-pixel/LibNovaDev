foreach ex : ['error_handling', 'configuration', 'platform_info', 'memory_arena', 'word_count']
  exe = executable('example_' + ex, ex + '.c', dependencies: novadev_dep)
  if get_option('tests')
    test('example_' + ex, exe, workdir: meson.current_source_dir(), suite: 'example')
  endif
endforeach
