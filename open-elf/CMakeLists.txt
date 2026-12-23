# Independent build graph. No legacy frontend, GameLoader, parameter profiles,
# container loader, external-module loader or platform cryptography dependency.
# New source files must be consciously selected here. Do not glob this list.
set(src "${PROJECT_SOURCE_DIR}/src")
find_path(NOVA_VULKAN_HEADERS vulkan/vulkan_raii.hpp
    HINTS "${PROJECT_SOURCE_DIR}/build/deps/Vulkan-Headers-1.3.290/include" "$ENV{VULKAN_SDK}/Include" REQUIRED)
set(runtime
    cpu/ppu/interpreter/PPUInterpreter.cpp core/runtime/RuntimeManager.cpp jit/JITManager.cpp
    loader/elf/ELFLoader.cpp loader/elf/PSL1GHTImports.cpp loader/prx/PRXImports.cpp
    lle/HybridModuleManager.cpp
    syscalls/SyscallDispatcher.cpp syscalls/sys_memory.cpp syscalls/sys_raw_spu.cpp
    syscalls/sys_mmapper.cpp syscalls/sys_time.cpp syscalls/sys_tty.cpp syscalls/sys_spu_group.cpp
    hle/libraries/sys_libc.cpp hle/libraries/sysPrxForUser.cpp hle/libraries/SpuElfSegments.cpp
    hle/system/cellSysmodule.cpp hle/system/cellSysutil.cpp hle/system/SystemParamString.cpp
    hle/system/cellMsgDialog.cpp hle/system/cellGame.cpp
    hle/input/cellPad.cpp hle/input/XInputSticks.cpp hle/audio/cellAudio.cpp hle/audio/cellAudioOut.cpp
    audio/backends/WaveOut.cpp hle/graphics/cellGcmSys.cpp hle/graphics/cellVideoOut.cpp
    hle/threading/cellSpurs.cpp hle/threading/cellSpursTask.cpp hle/threading/cellSpursEvent.cpp
    hle/threading/cellSpursQueue.cpp hle/threading/cellSpursExecution.cpp hle/threading/cellSpursJob.cpp
    hle/storage/cellFs.cpp hle/storage/cellGameData.cpp hle/storage/cellSaveData.cpp hle/storage/SavePicker.cpp
    hle/network/sceNp.cpp hle/network/sceNpTrophy.cpp hle/media/cellVdec.cpp hle/media/cellPamf.cpp
    hle/media/PamfReader.cpp storage/trophies/TrophyDatabase.cpp
    media/MpegProgramStream.cpp media/Mpeg2AccessUnits.cpp media/PamfProgram.cpp media/PamfLpcm.cpp
    filesystem/SysCacheArchive.cpp filesystem/DurableReplace.cpp filesystem/VFSRename.cpp rsx/display/FlipHandler.cpp
    rsx/commands/SurfaceCommands.cpp rsx/commands/DrawCommands.cpp rsx/shaders/vertex/VertexProgram.cpp
    rsx/geometry/VertexDecoder.cpp rsx/transfer/ImageTransfer.cpp rsx/shaders/DrawShaderCache.cpp
    rsx/shaders/vertex/VertexProgramTranslator.cpp rsx/shaders/fragment/FragmentProgramTranslator.cpp
    gpu/vulkan/VulkanRenderer.cpp memory/virtual/VirtualPageAllocator.cpp memory/virtual/VirtualMemoryMapping.cpp
    spu/interpreter/SPUInterpreter.cpp spu/channels/MFCChannels.cpp scheduler/guest/GuestScheduler.cpp
    kernel/synchronization/KernelLightweightCondition.cpp kernel/synchronization/EventQueues.cpp)
foreach(feature IN ITEMS hle/network/sys_net.cpp hle/input/cellKb.cpp)
    if(EXISTS "${src}/${feature}")
        list(APPEND runtime "${feature}")
    endif()
endforeach()
list(TRANSFORM runtime PREPEND "${src}/")
add_executable(nova-open main.cpp ${runtime})
target_include_directories(nova-open PRIVATE "${src}" "${NOVA_VULKAN_HEADERS}")
target_link_libraries(nova-open PRIVATE ${CMAKE_DL_LIBS})
if(WIN32)
    target_link_libraries(nova-open PRIVATE winmm gdi32 mfplat mfuuid ole32 xinput9_1_0)
endif()
if(MINGW)
    target_link_options(nova-open PRIVATE -static -municode)
endif()
if(MSVC)
    target_link_options(nova-open PRIVATE "/MAP:${CMAKE_BINARY_DIR}/nova-open.map")
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT APPLE)
    target_link_options(nova-open PRIVATE "-Wl,-Map,${CMAKE_BINARY_DIR}/nova-open.map")
endif()
set_target_properties(nova-open PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>")
add_executable(nova-open-demo-maker EXCLUDE_FROM_ALL MakeDemo.cpp)
add_custom_target(nova-open-demo ALL
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_BINARY_DIR}/fixtures"
    COMMAND "$<TARGET_FILE:nova-open-demo-maker>" "${CMAKE_BINARY_DIR}/fixtures/demo.elf"
    DEPENDS nova-open-demo-maker VERBATIM)
if(BUILD_TESTING)
    # Test the HLE with a real private cache without adding host paths to nova-open.
    add_executable(nova-open-cache-checkpoint "${PROJECT_SOURCE_DIR}/tests/integration/TestVFSFsync.cpp"
        "${src}/hle/storage/cellFs.cpp" "${src}/filesystem/DurableReplace.cpp" "${src}/filesystem/SysCacheArchive.cpp"
        "${src}/filesystem/VFSRename.cpp" "${src}/memory/virtual/VirtualMemoryMapping.cpp" "${src}/memory/virtual/VirtualPageAllocator.cpp")
    target_include_directories(nova-open-cache-checkpoint PRIVATE "${src}")
    add_test(NAME open_cache_checkpoint COMMAND nova-open-cache-checkpoint)
    add_executable(nova-open-cache-maker "${PROJECT_SOURCE_DIR}/tests/integration/MakeCacheFixture.cpp")
    add_test(NAME open_elf_fsync COMMAND "${CMAKE_COMMAND}" "-Dexe=$<TARGET_FILE:nova-open>"
        "-Dmaker=$<TARGET_FILE:nova-open-cache-maker>" "-Ddir=${CMAKE_CURRENT_BINARY_DIR}/fsync-probe"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/TestOpenFsync.cmake")
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME open_elf_packed_stat COMMAND "${Python3_EXECUTABLE}" -B
            "${PROJECT_SOURCE_DIR}/tests/integration/TestMappedStatGuest.py" "$<TARGET_FILE:nova-open>")
        add_test(NAME open_elf_cache_index COMMAND "${Python3_EXECUTABLE}" -B
            "${PROJECT_SOURCE_DIR}/tests/integration/TestCacheIndexGuest.py" "$<TARGET_FILE:nova-open>")
        add_test(NAME open_elf_positioned_read COMMAND "${Python3_EXECUTABLE}" -B
            "${PROJECT_SOURCE_DIR}/tests/integration/TestPositionedReadGuest.py" "$<TARGET_FILE:nova-open>")
        add_test(NAME open_elf_split_readdir COMMAND "${Python3_EXECUTABLE}" -B
            "${PROJECT_SOURCE_DIR}/tests/integration/TestMappedReaddirGuest.py" "$<TARGET_FILE:nova-open>")
    endif()
    add_test(NAME open_elf_cli COMMAND "${CMAKE_COMMAND}" "-Dexe=$<TARGET_FILE:nova-open>"
       "-Ddemo=${CMAKE_BINARY_DIR}/fixtures/demo.elf" "-Ddir=${CMAKE_BINARY_DIR}/negative-fixtures" -P "${CMAKE_CURRENT_SOURCE_DIR}/TestOpen.cmake")
endif()

if(BUILD_TESTING AND (MSVC OR (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT APPLE)))
    add_test(NAME open_elf_link_closure COMMAND "${CMAKE_COMMAND}"
        "-Dmap=${CMAKE_BINARY_DIR}/nova-open.map" -P "${CMAKE_CURRENT_SOURCE_DIR}/TestOpenLink.cmake")
endif()
