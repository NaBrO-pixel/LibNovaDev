foreach b : ['bench_core', 'bench_memory', 'bench_strings', 'bench_collections']
  executable(b, b + '.c', dependencies: novadev_dep)
endforeach
if add_languages('cpp', required: false, native: false)
  executable('bench_cxx_baseline', 'bench_cxx_baseline.cpp', override_options: ['cpp_std=c++11'])
endif
