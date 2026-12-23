add_executable(bench_ppu cpu/BenchPPUInteger.cpp)
target_link_libraries(bench_ppu PRIVATE nova_core)
add_executable(bench_jit cpu/BenchPPUJIT.cpp)
target_link_libraries(bench_jit PRIVATE nova_core)

add_executable(bench_jit_constants cpu/BenchPPUConstants.cpp)
target_link_libraries(bench_jit_constants PRIVATE nova_core)

add_executable(bench_spu_shuffle cpu/BenchSPUShuffle.cpp)
target_link_libraries(bench_spu_shuffle PRIVATE nova_core)
add_executable(bench_spu_byte_motion cpu/BenchSPUByteMotion.cpp)
target_link_libraries(bench_spu_byte_motion PRIVATE nova_core)

add_executable(bench_spu_local cpu/BenchSPULocal.cpp)
target_link_libraries(bench_spu_local PRIVATE nova_core)

add_executable(bench_audio audio/BenchAudioMixer.cpp)
target_link_libraries(bench_audio PRIVATE nova_core)

add_executable(bench_scanout gpu/BenchScanout.cpp)
target_link_libraries(bench_scanout PRIVATE nova_core)
