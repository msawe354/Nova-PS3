add_executable(bench_ppu cpu/BenchPPUInteger.cpp)
target_link_libraries(bench_ppu PRIVATE nova_core)
