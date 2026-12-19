add_executable(bench_ppu cpu/BenchPPUInteger.cpp)
target_link_libraries(bench_ppu PRIVATE nova_core)
add_executable(bench_jit cpu/BenchPPUJIT.cpp)
target_link_libraries(bench_jit PRIVATE nova_core)
