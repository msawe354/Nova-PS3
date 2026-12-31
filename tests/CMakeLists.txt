function(nova_test name path)
    add_executable(${name}_tests ${path})
    target_link_libraries(${name}_tests PRIVATE nova_core)
    add_test(NAME ${name} COMMAND ${name}_tests)
endfunction()
find_program(NOVA_NODE node)
if(NOVA_NODE)
    add_test(NAME ppu_thread_init_guest COMMAND "${NOVA_NODE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestThreadInitGuest.cjs" "$<TARGET_FILE:nova>")
endif()
find_program(NOVA_GIT git)
if(NOVA_NODE)
    add_test(NAME private_semaphore_guest COMMAND "${NOVA_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestPrivateSemaphoreGuest.cjs" "$<TARGET_FILE:nova>")
endif()
if(NOVA_NODE AND NOVA_GIT)
    add_test(NAME publication_guard COMMAND "${NOVA_NODE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestPublication.cjs")
    set_tests_properties(publication_guard PROPERTIES TIMEOUT 60)
    add_test(NAME frame_metrics COMMAND "${NOVA_NODE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestFrameMetrics.cjs")
    add_test(NAME paired_frame_runs COMMAND "${NOVA_NODE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestPairedFrameRuns.cjs")
    add_test(NAME compatibility_database COMMAND "${NOVA_NODE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestCompatibilityDatabase.cjs")
endif()
option(NOVA_PPC64_COMPILER_TESTS "Cross-compile an original freestanding PPC64 C guest with Clang and LLD" OFF)
if(NOVA_PPC64_COMPILER_TESTS)
    add_test(NAME compiled_launcher_blit COMMAND "${NOVA_COMPILER_TEST_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestCompiledLauncherBlit.cjs"
        "${NOVA_PPC64_CLANG}" "${NOVA_PPC64_LLD}" "$<TARGET_FILE:nova>")
    set_tests_properties(compiled_launcher_blit PROPERTIES TIMEOUT 60)
    add_test(NAME compiled_private_mutex COMMAND "${NOVA_COMPILER_TEST_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestCompiledPrivateMutex.cjs"
        "${NOVA_PPC64_CLANG}" "${NOVA_PPC64_LLD}" "$<TARGET_FILE:nova>")
    find_program(NOVA_PPC64_CLANG NAMES clang clang-19 REQUIRED)
    find_program(NOVA_PPC64_LLD NAMES ld.lld ld.lld-19 REQUIRED)
    find_program(NOVA_COMPILER_TEST_NODE node REQUIRED)
    set(demo_dir "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/compiled_rsx")
    set(demo_elf "${CMAKE_BINARY_DIR}/NOVA-Open-Pad-Demo.elf")
    set(demo_flags --target=powerpc64-none-elf -mcpu=ppc64 -mabi=elfv2 -ffreestanding -fno-builtin
        -fno-pic -fno-stack-protector -fno-vectorize -fno-slp-vectorize -O2 -DNOVA_SEED=0
        -DNOVA_TEST_PAD_SCENE=1 -DNOVA_OPEN_DEMO=1)
    add_custom_command(OUTPUT "${demo_elf}"
        COMMAND "${NOVA_PPC64_CLANG}" ${demo_flags} -c "${demo_dir}/start.S" -o "${CMAKE_CURRENT_BINARY_DIR}/open-demo-start.o"
        COMMAND "${NOVA_PPC64_CLANG}" ${demo_flags} -c "${demo_dir}/scene.c" -o "${CMAKE_CURRENT_BINARY_DIR}/open-demo-scene.o"
        COMMAND "${NOVA_PPC64_LLD}" -m elf64ppc --build-id=none --strip-all -z max-page-size=4096
            -T "${demo_dir}/scene.ld" "${CMAKE_CURRENT_BINARY_DIR}/open-demo-start.o"
            "${CMAKE_CURRENT_BINARY_DIR}/open-demo-scene.o" -o "${demo_elf}"
        DEPENDS "${demo_dir}/start.S" "${demo_dir}/scene.c" "${demo_dir}/scene.ld"
        BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/open-demo-start.o" "${CMAKE_CURRENT_BINARY_DIR}/open-demo-scene.o"
        VERBATIM)
    add_custom_target(nova_open_pad_demo DEPENDS "${demo_elf}")
    add_test(NAME compiled_spurs_ready_count COMMAND "${NOVA_COMPILER_TEST_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestCompiledSpursCount.cjs"
        "${NOVA_PPC64_CLANG}" "${NOVA_PPC64_LLD}" "$<TARGET_FILE:nova>")
    add_test(NAME compiled_polled_flip COMMAND "${NOVA_COMPILER_TEST_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestCompiledPolledFlip.cjs"
        "${NOVA_PPC64_CLANG}" "${NOVA_PPC64_LLD}" "$<TARGET_FILE:nova>")
    set_tests_properties(compiled_polled_flip PROPERTIES TIMEOUT 60)
    add_test(NAME compiled_ppc64_guest COMMAND "${NOVA_COMPILER_TEST_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestCompiledPpc.cjs"
        "${NOVA_PPC64_CLANG}" "${NOVA_PPC64_LLD}" "$<TARGET_FILE:nova>")
    add_test(NAME compiled_ppc64_projection COMMAND "${NOVA_COMPILER_TEST_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestCompiledPpc.cjs"
        "${NOVA_PPC64_CLANG}" "${NOVA_PPC64_LLD}" "$<TARGET_FILE:nova>" projection)
    add_test(NAME compiled_game_param_boot COMMAND "${NOVA_COMPILER_TEST_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestGameParamBoot.cjs"
        "${NOVA_PPC64_CLANG}" "${NOVA_PPC64_LLD}" "$<TARGET_FILE:nova>")
    set_tests_properties(compiled_ppc64_guest compiled_ppc64_projection compiled_game_param_boot PROPERTIES TIMEOUT 90)
endif()
nova_test(hle_timing integration/TestHleTiming.cpp)
nova_test(ppu unit/ppu/TestPPUInteger.cpp)
nova_test(ppu_cell unit/ppu/TestCell.cpp)
nova_test(vmx_cell unit/ppu/TestCellVector.cpp)
nova_test(spu_cell unit/spu/TestCellArithmetic.cpp)
nova_test(private_semaphores integration/TestPrivateSemaphores.cpp)
nova_test(private_mutexes integration/TestPrivateMutexes.cpp)
nova_test(ppu_xer differential/PPUXerAddition.cpp)
nova_test(ppu_rotate differential/PPURotateMask.cpp)
nova_test(ppu_jit_constants differential/PPUJITConstants.cpp)
nova_test(ppu_lwa unit/ppu/TestLwa.cpp)
nova_test(vmx unit/ppu/TestPPUVector.cpp)
nova_test(cell integration/TestPPUSPUCommunication.cpp)
nova_test(spurs_ready_count integration/TestSpursReadyCount.cpp)
nova_test(elf unit/loader/TestELFLoader.cpp)
nova_test(elf_sparse_start unit/loader/TestSparseStartup.cpp)
nova_test(elf_psl1ght_imports unit/loader/TestPSL1GHTImports.cpp)
nova_test(search_map_elf unit/memory/TestSearchMapElf.cpp)
nova_test(fifo unit/rsx/TestFIFO.cpp)
nova_test(rsx_scaled_image unit/rsx/TestScaledImage.cpp)
nova_test(rsx_flip_polling unit/rsx/TestFlipPolling.cpp)
nova_test(sfo unit/loader/TestSFOParser.cpp)
nova_test(game_param_buffers integration/TestGameParamBuffers.cpp)
nova_test(boot integration/TestGameBoot.cpp)
nova_test(disc_stream integration/TestDiscStream.cpp)
nova_test(vfs_rename integration/TestVFSRename.cpp)
nova_test(vfs_fsync integration/TestVFSFsync.cpp)
nova_test(mpeg_program_stream integration/TestMpegProgramStream.cpp)
nova_test(mpeg2_access_units integration/TestMpeg2AccessUnits.cpp)
option(NOVA_FFMPEG_TESTS "Run optional reference comparisons with an external FFmpeg executable" OFF)
if(NOVA_FFMPEG_TESTS)
    find_program(NOVA_FFMPEG ffmpeg REQUIRED)
    find_program(NOVA_FFPROBE ffprobe REQUIRED)
    add_test(NAME mpeg_ffmpeg_reference COMMAND "${CMAKE_COMMAND}"
        "-DFFMPEG=${NOVA_FFMPEG}" "-DFFPROBE=${NOVA_FFPROBE}"
        "-DCOMPARE=$<TARGET_FILE:mpeg_program_stream_tests>" "-DASSEMBLE=$<TARGET_FILE:mpeg2_access_units_tests>"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestMpegReference.cmake")
    set_tests_properties(mpeg_ffmpeg_reference PROPERTIES TIMEOUT 30)
endif()
add_executable(system_cache_fixture integration/MakeCacheFixture.cpp)
add_test(NAME system_cache COMMAND "${CMAKE_COMMAND}" "-DNOVA=$<TARGET_FILE:nova>"
    "-DFIXTURE=$<TARGET_FILE:system_cache_fixture>"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestSystemCache.cmake")
set_tests_properties(system_cache PROPERTIES TIMEOUT 60)
add_test(NAME cli_help COMMAND nova --help)
set_tests_properties(cli_help PROPERTIES PASS_REGULAR_EXPRESSION "--boot DIR")
add_test(NAME cli_paths COMMAND "${CMAKE_COMMAND}" "-DNOVA=$<TARGET_FILE:nova>"
    "-DINPUT=${CMAKE_BINARY_DIR}/nova-demo.elf" -P "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestCommandLine.cmake")
set_tests_properties(cli_paths PROPERTIES FIXTURES_REQUIRED plain_self)
if(NOVA_NODE)
    add_test(NAME measure_boot COMMAND "${NOVA_NODE}"
        "${PROJECT_SOURCE_DIR}/scripts/measure_boot.cjs" "${CMAKE_BINARY_DIR}/nova-demo.elf"
        10 default "$<TARGET_FILE:nova>")
    set_tests_properties(measure_boot PROPERTIES FIXTURES_REQUIRED plain_self TIMEOUT 25
        PASS_REGULAR_EXPRESSION "enteredPPU\":true,\"exitedPPU\":true"
        FAIL_REGULAR_EXPRESSION "nova-demo|0x10000|PPU entry|PPU exit")
    add_test(NAME measure_no_flips COMMAND "${NOVA_NODE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestMeasureFrames.cjs"
        "${PROJECT_SOURCE_DIR}/scripts/measure_frames.cjs" "${CMAKE_BINARY_DIR}/nova-demo.elf"
        "$<TARGET_FILE:nova>")
    set_tests_properties(measure_no_flips PROPERTIES FIXTURES_REQUIRED plain_self TIMEOUT 15)
endif()
add_test(NAME self_boot COMMAND nova --elf nova-demo.self)
set_tests_properties(elf PROPERTIES FIXTURES_SETUP plain_self WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
set_tests_properties(self_boot boot PROPERTIES FIXTURES_REQUIRED plain_self WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
set_tests_properties(self_boot PROPERTIES PASS_REGULAR_EXPRESSION "PPU exit: 42")
if(WIN32)
    add_executable(rsx_tests rendering/TestShaderOutput.cpp)
    target_link_libraries(rsx_tests PRIVATE d3d11 d3dcompiler)
    add_test(NAME rsx_texture COMMAND rsx_tests)
    set_tests_properties(rsx_texture PROPERTIES WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}/shaders/compute")
endif()
nova_test(protection unit/memory/TestMemoryProtection.cpp)
nova_test(differential differential/PPUInterpreterVsJIT.cpp)
set_tests_properties(differential PROPERTIES ENVIRONMENT "NOVA_JIT=1")

nova_test(modules integration/TestFirmwareModules.cpp)
set_tests_properties(modules PROPERTIES FIXTURES_SETUP module_images)
add_test(NAME check_missing COMMAND nova --check missing-import.elf)
set_tests_properties(check_missing PROPERTIES FIXTURES_REQUIRED module_images
    PASS_REGULAR_EXPRESSION "missing sys_libc NID=0xdeadbeef PC=0x00000180"
    FAIL_REGULAR_EXPRESSION "PPU entry|PPU exit")
nova_test(import_checks integration/TestImportChecks.cpp)
nova_test(virtual_memory unit/memory/TestVirtualMemory.cpp)
nova_test(startup unit/kernel/TestStartup.cpp)
nova_test(pad unit/input/TestPad.cpp)
nova_test(pad_deadzone unit/input/TestPadDeadzone.cpp)
if(NOVA_SDL_GAMEPAD)
    nova_test(sdl_gamepad integration/TestSDLGamepad.cpp)
    target_link_libraries(sdl_gamepad_tests PRIVATE PkgConfig::NOVA_SDL)
    set_tests_properties(sdl_gamepad PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 20 ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")
endif()
nova_test(audio unit/audio/TestPorts.cpp)
nova_test(audio_mixer unit/audio/TestMixer.cpp)
nova_test(audio_notify integration/TestAudioNotify.cpp)
nova_test(audio_output_wait integration/TestAudioOutputWait.cpp)
add_test(NAME audio_notify_fixture COMMAND audio_notify_tests --fixture)
set_tests_properties(audio_notify_fixture PROPERTIES FIXTURES_SETUP open_audio_guest
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
add_test(NAME audio_guest COMMAND "${CMAKE_COMMAND}" -E env --unset=NOVA_AUDIO
    "$<TARGET_FILE:nova>" --elf audio-notify-fixture.elf)
set_tests_properties(audio_guest PROPERTIES FIXTURES_REQUIRED open_audio_guest
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}" TIMEOUT 10 PASS_REGULAR_EXPRESSION "PPU exit: 42"
    FAIL_REGULAR_EXPRESSION "PPU exit: 9|Stopped at PC=")
if(NOVA_NODE)
    add_test(NAME hle_timing_guest COMMAND "${NOVA_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestHleTimingGuest.cjs"
        "$<TARGET_FILE:nova>" "${CMAKE_BINARY_DIR}/audio-notify-fixture.elf")
    set_tests_properties(hle_timing_guest PROPERTIES FIXTURES_REQUIRED open_audio_guest TIMEOUT 30)
endif()
nova_test(savedata integration/TestSaveData.cpp)
nova_test(spu_channels unit/spu/TestSPUChannels.cpp)
nova_test(spu_decrementer integration/TestSPUDecrementer.cpp)
nova_test(spu_reservation_event integration/TestSPUReservationEvent.cpp)
nova_test(raw_spu_signals integration/TestRawSPUSignals.cpp)
nova_test(spurs_signals integration/TestSpursSignals.cpp)
nova_test(raw_mailbox_events integration/TestRawMailboxEvents.cpp)
nova_test(spu_peer_signal integration/TestSPUPeerSignal.cpp)
nova_test(spu_peer_dma integration/TestSPUPeerDMA.cpp)
nova_test(spu_shuffle_bytes differential/SPUShuffleBytes.cpp)
nova_test(spu_byte_motion differential/SPUByteMotion.cpp)
nova_test(spu_fixed_to_float differential/SPUFixedToFloat.cpp)
nova_test(spu_float_arithmetic differential/SPUFloatArithmetic.cpp)
nova_test(spu_float_fused differential/SPUFloatFused.cpp)
nova_test(plain_spu_elf_segments differential/PlainSpuElfSegments.cpp)
nova_test(direct_spu_join_buffer integration/TestDirectSPUJoinBuffer.cpp)
add_executable(direct_spu_fixture_generator integration/TestDirectSPUGroups.cpp)
add_test(NAME direct_spu_fixture COMMAND direct_spu_fixture_generator)
set_tests_properties(direct_spu_fixture PROPERTIES FIXTURES_SETUP open_direct_spu WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
foreach(case threads group-exit embedded-elf)
    foreach(jit 0 1)
        add_test(NAME direct_spu_${case}_jit${jit} COMMAND "${CMAKE_COMMAND}" -E env NOVA_JIT=${jit}
            "$<TARGET_FILE:nova>" --elf direct-spu-${case}.elf)
        set_tests_properties(direct_spu_${case}_jit${jit} PROPERTIES FIXTURES_REQUIRED open_direct_spu
            WORKING_DIRECTORY "${CMAKE_BINARY_DIR}" TIMEOUT 10 PASS_REGULAR_EXPRESSION "PPU exit: 42"
            FAIL_REGULAR_EXPRESSION "PPU exit: 35|Stopped at PC=")
    endforeach()
endforeach()
nova_test(spurs_vertices integration/TestSpursVertices.cpp)
add_test(NAME spurs_vertices_interpreter COMMAND spurs_vertices_tests)
set_tests_properties(spurs_vertices_interpreter PROPERTIES ENVIRONMENT "NOVA_JIT=0")
add_test(NAME spurs_vertices_no_signal COMMAND spurs_vertices_tests --withhold-signal)
nova_test(mfc_global_barrier integration/TestMFCGlobalBarrier.cpp)
nova_test(mfc_tag_cancellation integration/TestMFCTagCancellation.cpp)
nova_test(sysutil_profile integration/TestOpenProfileStrings.cpp)
nova_test(sysutil_profile_bounds integration/TestProfileStringBounds.cpp)
nova_test(mfc_lists unit/spu/TestMFCLists.cpp)
nova_test(spu_integer unit/spu/TestSPUInteger.cpp)
nova_test(spu_local_quads unit/spu/TestSPULocalQuads.cpp)
nova_test(spu_float_compare differential/SPUFloatCompare.cpp)
nova_test(spu_float_to_fixed differential/SPUFloatToFixed.cpp)
nova_test(spurs integration/TestGuestThreading.cpp)
nova_test(spurs_events integration/TestSpursEvents.cpp)
nova_test(spurs_queue integration/TestSpursQueue.cpp)
nova_test(spurs_execution integration/TestSpursExecution.cpp)
nova_test(spurs_mfc_queue_wake integration/TestSpursMfcQueueWake.cpp)
nova_test(spurs_mfc_tag_event integration/TestSpursMfcTagEvent.cpp)
nova_test(spurs_mailbox_event integration/TestSpursMailboxEvent.cpp)
nova_test(spinlock_word integration/TestSpinlockWord.cpp)
add_executable(spinlock_guest_generator integration/MakeSpinlockGuest.cpp)
add_test(NAME spinlock_fixture COMMAND spinlock_guest_generator)
set_tests_properties(spinlock_fixture PROPERTIES FIXTURES_SETUP open_spinlock WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
foreach(jit 0 1)
    add_test(NAME spinlock_sparse_jit${jit} COMMAND "${CMAKE_COMMAND}" -E env NOVA_JIT=${jit}
        "$<TARGET_FILE:nova>" --elf open-spinlock-sparse.elf)
    set_tests_properties(spinlock_sparse_jit${jit} PROPERTIES FIXTURES_REQUIRED open_spinlock
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}" TIMEOUT 10 PASS_REGULAR_EXPRESSION "PPU exit: 42"
        FAIL_REGULAR_EXPRESSION "PPU exit: 35|Stopped at PC=")
    add_test(NAME spinlock_guest_jit${jit} COMMAND "${CMAKE_COMMAND}" -E env NOVA_JIT=${jit}
        "$<TARGET_FILE:nova>" --elf open-spinlock.elf)
    set_tests_properties(spinlock_guest_jit${jit} PROPERTIES FIXTURES_REQUIRED open_spinlock
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}" TIMEOUT 10 PASS_REGULAR_EXPRESSION "PPU exit: 42"
        FAIL_REGULAR_EXPRESSION "PPU exit: 35|Stopped at PC=")
endforeach()
nova_test(offline_net_state integration/TestOfflineNetwork.cpp)
add_executable(offline_net_fixture_generator integration/MakeOfflineNetGuest.cpp)
add_test(NAME offline_net_fixture COMMAND offline_net_fixture_generator)
set_tests_properties(offline_net_fixture PROPERTIES FIXTURES_SETUP open_offline_net WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
foreach(jit 0 1)
    add_test(NAME offline_net_guest_jit${jit} COMMAND "${CMAKE_COMMAND}" -E env NOVA_JIT=${jit}
        "$<TARGET_FILE:nova>" --elf open-offline-net.elf)
    set_tests_properties(offline_net_guest_jit${jit} PROPERTIES FIXTURES_REQUIRED open_offline_net
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}" TIMEOUT 10 PASS_REGULAR_EXPRESSION "PPU exit: 42"
        FAIL_REGULAR_EXPRESSION "PPU exit: 35|Stopped at PC=")
endforeach()
nova_test(threads integration/TestPPUThreads.cpp)
nova_test(gcm unit/rsx/TestMapping.cpp)
nova_test(rsx_sleep_poll integration/TestRSXSleepPoll.cpp)
if(WIN32)
    nova_test(windows_timer_handles unit/kernel/TestWindowsTimerHandles.cpp)
    add_test(NAME rsx_sleep_fallback COMMAND rsx_sleep_poll_tests)
    set_tests_properties(rsx_sleep_fallback PROPERTIES ENVIRONMENT "NOVA_WIN_TIMER=standard")
endif()
nova_test(dialogs integration/TestDialogs.cpp)
nova_test(sysutil_callbacks integration/TestSysutilCallbacks.cpp)
add_test(NAME sysutil_mapped_callbacks COMMAND sysutil_callbacks_tests mapped)
add_test(NAME sysutil_mapped_callback_edge COMMAND sysutil_callbacks_tests edge)
set_tests_properties(sysutil_mapped_callbacks sysutil_mapped_callback_edge PROPERTIES ENVIRONMENT "NOVA_WINDOW=hidden")
nova_test(trophies integration/TestTrophies.cpp)
set_tests_properties(dialogs sysutil_callbacks PROPERTIES ENVIRONMENT "NOVA_WINDOW=hidden")
nova_test(audio_out unit/audio/TestAudioOut.cpp)
nova_test(rsx_pipeline rendering/TestRSXPipeline.cpp)
nova_test(rsx_batches rendering/TestRSXBatches.cpp)
option(NOVA_VULKAN_TESTS "Run physical Vulkan device tests" OFF)
if(NOVA_VULKAN_TESTS)
    if(NOVA_PPC64_COMPILER_TESTS)
        add_test(NAME open_demo_build COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}" --config "$<CONFIG>" --target nova_open_pad_demo)
        set_tests_properties(open_demo_build PROPERTIES FIXTURES_SETUP built_open_demo TIMEOUT 60)
        add_test(NAME open_demo_controls COMMAND "${NOVA_COMPILER_TEST_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestOpenDemoControls.cjs"
            "$<TARGET_FILE:nova>" "${demo_elf}")
        set_tests_properties(open_demo_controls PROPERTIES FIXTURES_REQUIRED built_open_demo TIMEOUT 30)
        if(NOVA_SDL_GAMEPAD AND NOVA_SDL_VERSION VERSION_GREATER_EQUAL 2.24)
            # Run the ordinary --elf application in-process with a real SDL virtual device.
            add_executable(sdl_demo_fixture integration/SDLOpenDemo.cpp
                "${PROJECT_SOURCE_DIR}/src/application/Application.cpp"
                "${PROJECT_SOURCE_DIR}/src/application/cli/CommandLineParser.cpp"
                "${PROJECT_SOURCE_DIR}/src/application/cli/PadReplay.cpp")
            target_link_libraries(sdl_demo_fixture PRIVATE nova_core PkgConfig::NOVA_SDL)
            target_compile_definitions(sdl_demo_fixture PRIVATE NOVA_OPEN_DEMO_FILE="${demo_elf}")
            add_test(NAME sdl_open_demo COMMAND "${NOVA_COMPILER_TEST_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestSDLOpenDemo.cjs"
                "$<TARGET_FILE:sdl_demo_fixture>")
            set_tests_properties(sdl_open_demo PROPERTIES FIXTURES_REQUIRED built_open_demo TIMEOUT 45 SKIP_RETURN_CODE 77)
        endif()
        add_test(NAME compiled_rsx_scene COMMAND "${NOVA_COMPILER_TEST_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestCompiledScene.cjs"
            "${NOVA_PPC64_CLANG}" "${NOVA_PPC64_LLD}" "$<TARGET_FILE:nova>")
        add_test(NAME compiled_pad_scene COMMAND "${NOVA_COMPILER_TEST_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestCompiledScene.cjs"
            "${NOVA_PPC64_CLANG}" "${NOVA_PPC64_LLD}" "$<TARGET_FILE:nova>" pad)
        add_test(NAME compiled_pad_pacing COMMAND "${NOVA_COMPILER_TEST_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestCompiledScene.cjs"
            "${NOVA_PPC64_CLANG}" "${NOVA_PPC64_LLD}" "$<TARGET_FILE:nova>" paced)
        set_tests_properties(compiled_rsx_scene compiled_pad_scene compiled_pad_pacing PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE)
    endif()
    nova_test(rsx_texture_reuse rendering/TestRSXTextureReuse.cpp)
    set_tests_properties(rsx_texture_reuse PROPERTIES TIMEOUT 60
        FAIL_REGULAR_EXPRESSION "Validation Error")
    if(NOVA_FFMPEG_TESTS)
        foreach(fmt bc1 bc2 bc3)
            add_test(NAME rsx_${fmt}_ffmpeg_reference COMMAND "${CMAKE_COMMAND}"
                "-DFIXTURE=$<TARGET_FILE:rsx_texture_reuse_tests>" "-DFFMPEG=${NOVA_FFMPEG}"
                "-DFORMAT=${fmt}" "-DOUT=${CMAKE_CURRENT_BINARY_DIR}/${fmt}-reference"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/rendering/TestBC1Reference.cmake")
        endforeach()
    endif()
    if(NOVA_NODE)
        add_executable(rsx_guest_fixture rendering/MakeRSXGuestFixture.cpp)
        target_link_libraries(rsx_guest_fixture PRIVATE nova_core)
        add_test(NAME rsx_open_fixture COMMAND rsx_guest_fixture)
        set_tests_properties(rsx_open_fixture PROPERTIES FIXTURES_SETUP open_rsx_guest
            WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
        add_test(NAME rsx_open_menu COMMAND "${NOVA_NODE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/rendering/TestOpenMenu.cjs"
            "$<TARGET_FILE:nova>" "${CMAKE_BINARY_DIR}/rsx-menu-fixture.elf")
        set_tests_properties(rsx_open_menu PROPERTIES FIXTURES_REQUIRED open_rsx_guest TIMEOUT 30)
        add_test(NAME rsx_guest_lighting COMMAND "${NOVA_NODE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/rendering/TestRSXGuestLighting.cjs"
            "$<TARGET_FILE:nova>" "${CMAKE_BINARY_DIR}/rsx-lighting-fixture.elf"
            "${CMAKE_BINARY_DIR}/rsx-paired-lighting-fixture.elf")
        set_tests_properties(rsx_guest_lighting PROPERTIES FIXTURES_REQUIRED open_rsx_guest TIMEOUT 30)
        add_test(NAME rsx_guest_pacing COMMAND "${NOVA_NODE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/rendering/TestRSXGuestPacing.cjs"
            "$<TARGET_FILE:nova>" "${CMAKE_BINARY_DIR}/rsx-paced-fixture.elf"
            "${CMAKE_BINARY_DIR}/rsx-immediate-fixture.elf" "${PROJECT_SOURCE_DIR}/scripts/measure_frames.cjs")
        set_tests_properties(rsx_guest_pacing PROPERTIES FIXTURES_REQUIRED open_rsx_guest
            TIMEOUT 45 RUN_SERIAL TRUE)
    endif()
    add_test(NAME vulkan_batch_readback COMMAND rsx_batches_tests --gpu)
    set_tests_properties(vulkan_batch_readback PROPERTIES TIMEOUT 60
        ENVIRONMENT "NOVA_FRAME_STATS=1")
    add_test(NAME vulkan_readback COMMAND rsx_pipeline_tests --gpu)
    set_tests_properties(vulkan_readback PROPERTIES TIMEOUT 60)
    if(WIN32)
        add_test(NAME vulkan_present COMMAND rsx_pipeline_tests --gpu --window)
        set_tests_properties(vulkan_present PROPERTIES TIMEOUT 60
            ENVIRONMENT "NOVA_WINDOW=hidden;NOVA_TRACE_FIFO=1"
            PASS_REGULAR_EXPRESSION "vulkan present")
    endif()
endif()
if(WIN32)
    if(PWSH AND NOT EXISTS "${PWSH}")
        unset(PWSH CACHE)
    endif()
    find_program(PWSH pwsh)
    if(PWSH)
        add_test(NAME check_batch COMMAND "${PWSH}" -NoProfile -File
            "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestCheckBatch.ps1"
            "$<TARGET_FILE:nova>" "${PROJECT_SOURCE_DIR}/scripts/check_games.ps1")
        set_tests_properties(check_batch PROPERTIES FIXTURES_REQUIRED module_images TIMEOUT 60)
        add_test(NAME encrypted_self COMMAND "${PWSH}" -NoProfile -File
            "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestEncryptedSelf.ps1"
            "$<TARGET_FILE:nova>" "${CMAKE_BINARY_DIR}/nova-demo.self")
        set_tests_properties(encrypted_self PROPERTIES FIXTURES_REQUIRED plain_self)
    endif()
endif()

if(NOVA_MPEG2_DECODE)
    add_executable(guest_vdec_callbacks_tests integration/TestGuestVdecCallbacks.cpp)
    target_link_libraries(guest_vdec_callbacks_tests PRIVATE nova_core nova_mpeg2_decode)
    add_executable(vdec_module_session_tests integration/TestVdecModuleSession.cpp)
    target_link_libraries(vdec_module_session_tests PRIVATE nova_core nova_mpeg2_decode)
    add_executable(avc_reader_limits_tests integration/TestAvcReaderLimits.cpp)
    target_link_libraries(avc_reader_limits_tests PRIVATE nova_mpeg2_decode)
    add_test(NAME avc_reader_limits COMMAND avc_reader_limits_tests)
    add_executable(mpeg2_decoder_state_tests integration/TestMpeg2DecoderState.cpp)
    target_link_libraries(mpeg2_decoder_state_tests PRIVATE nova_mpeg2_decode)
    add_test(NAME mpeg2_decoder_state COMMAND mpeg2_decoder_state_tests)
    if(NOVA_FFMPEG_TESTS)
        add_executable(vdec_guest_memory_tests integration/TestVdecGuestMemory.cpp)
        target_link_libraries(vdec_guest_memory_tests PRIVATE nova_mpeg2_decode nova_core)
        add_test(NAME mpeg2_native_reference COMMAND "${CMAKE_COMMAND}"
            "-DFFMPEG=${NOVA_FFMPEG}" "-DDECODE=$<TARGET_FILE:nova_mpeg2_yuv>"
            "-DNOVA=$<TARGET_FILE:nova>" "-DGUESTVDEC=$<TARGET_FILE:guest_vdec_callbacks_tests>" "-DSESSION=$<TARGET_FILE:vdec_module_session_tests>" "-DGUEST=$<TARGET_FILE:vdec_guest_memory_tests>" "-DFFPROBE=${NOVA_FFPROBE}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestNativeMpeg2.cmake")
        set_tests_properties(mpeg2_native_reference PROPERTIES TIMEOUT 30)
    endif()
endif()

if(NOVA_SDL_AUDIO)
    add_executable(sdl_audio_tests integration/TestSDLAudio.cpp)
    target_link_libraries(sdl_audio_tests PRIVATE nova_core)
    add_test(NAME sdl_audio_guest_pcm COMMAND "${CMAKE_COMMAND}" -E env
        "NOVA_AUDIO=sdl" "NOVA_SDL_QUEUE_BLOCKS=12" "NOVA_SDL_AUDIO_DEVICE="
        "SDL_AUDIODRIVER=disk" "SDL_DISKAUDIOFILE=${CMAKE_CURRENT_BINARY_DIR}/sdl-guest.raw"
        "$<TARGET_FILE:sdl_audio_tests>" "${CMAKE_CURRENT_BINARY_DIR}/sdl-guest.raw")
    add_test(NAME sdl_audio_queue_cap COMMAND "${CMAKE_COMMAND}" -E env
        "NOVA_AUDIO=sdl" "NOVA_SDL_QUEUE_BLOCKS=2" "SDL_AUDIODRIVER=disk"
        "NOVA_SDL_AUDIO_DEVICE=" "SDL_DISKAUDIODELAY=30"
        "SDL_DISKAUDIOFILE=${CMAKE_CURRENT_BINARY_DIR}/sdl-burst.raw"
        "$<TARGET_FILE:sdl_audio_tests>" "${CMAKE_CURRENT_BINARY_DIR}/sdl-burst.raw" --pressure)
    add_test(NAME sdl_audio_unavailable COMMAND "${CMAKE_COMMAND}" -E env
        "NOVA_AUDIO=sdl" "NOVA_SDL_QUEUE_BLOCKS=12" "SDL_AUDIODRIVER=nova-nonexistent-device"
        "$<TARGET_FILE:sdl_audio_tests>" "not-used" --unavailable)
    add_test(NAME sdl_audio_elf_playback COMMAND "${CMAKE_COMMAND}" "-DNOVA=$<TARGET_FILE:nova>"
        "-DGUEST=${CMAKE_BINARY_DIR}/audio-notify-fixture.elf" "-DCHECK=$<TARGET_FILE:sdl_audio_tests>"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestSDLAudioElf.cmake")
    set_tests_properties(sdl_audio_elf_playback PROPERTIES FIXTURES_REQUIRED open_audio_guest TIMEOUT 10)
    set_tests_properties(sdl_audio_guest_pcm sdl_audio_queue_cap sdl_audio_unavailable PROPERTIES TIMEOUT 10)
endif()

option(NOVA_AVC_REFERENCE_TEST "Generate an AVC B-picture fixture with external FFmpeg/libx264" OFF)
if(NOVA_AVC_REFERENCE_TEST)
    if(NOT NOVA_MPEG2_DECODE OR NOT NOVA_FFMPEG_TESTS)
        message(FATAL_ERROR "NOVA_AVC_REFERENCE_TEST requires NOVA_MPEG2_DECODE and NOVA_FFMPEG_TESTS")
    endif()
    add_executable(avc_pes_clocks_tests integration/TestAvcPesClocks.cpp)
    target_link_libraries(avc_pes_clocks_tests PRIVATE nova_mpeg2_decode nova_core)
    add_executable(avc_guest_decode_tests integration/TestAvcGuestDecode.cpp)
    target_link_libraries(avc_guest_decode_tests PRIVATE nova_mpeg2_decode nova_core)
    add_test(NAME avc_guest_reference COMMAND "${CMAKE_COMMAND}"
        "-DFFMPEG=${NOVA_FFMPEG}" "-DFFPROBE=${NOVA_FFPROBE}" "-DNOVA=$<TARGET_FILE:nova>" "-DGUESTVDEC=$<TARGET_FILE:guest_vdec_callbacks_tests>" "-DSESSION=$<TARGET_FILE:vdec_module_session_tests>" "-DCLOCKS=$<TARGET_FILE:avc_pes_clocks_tests>" "-DCHECK=$<TARGET_FILE:avc_guest_decode_tests>" "-DDECODE=$<TARGET_FILE:nova_mpeg2_yuv>"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestAvcReference.cmake")
    set_tests_properties(avc_guest_reference PROPERTIES TIMEOUT 30)
endif()

nova_test(pamf_lpcm integration/TestPamfLpcm.cpp)
nova_test(pamf_bounds integration/TestPamfBounds.cpp)
set(NOVA_PAMF_ORACLE "" CACHE FILEPATH "Optional external PAMFtool (v1.6 tested) to mux generated clips")
if(NOVA_PAMF_ORACLE)
    if(NOT NOVA_AVC_REFERENCE_TEST OR NOT EXISTS "${NOVA_PAMF_ORACLE}")
        message(FATAL_ERROR "NOVA_PAMF_ORACLE needs an existing executable and NOVA_AVC_REFERENCE_TEST=ON")
    endif()
    set_tests_properties(mpeg2_native_reference PROPERTIES FIXTURES_SETUP generated_mpeg2_clip)
    set_tests_properties(avc_guest_reference PROPERTIES FIXTURES_SETUP generated_avc_clip)
    add_test(NAME pamf_generated_reference COMMAND "${CMAKE_COMMAND}" "-DFFMPEG=${NOVA_FFMPEG}"
        "-DFFPROBE=${NOVA_FFPROBE}" "-DCLOCKS=$<TARGET_FILE:avc_pes_clocks_tests>"
        "-DGUESTMETA=$<TARGET_FILE:pamf_guest_metadata_tests>" "-DNOVA=$<TARGET_FILE:nova>"
        "-DPCM=$<TARGET_FILE:nova_pamf_pcm>" "-DPAMFTOOL=${NOVA_PAMF_ORACLE}" "-DDECODE=$<TARGET_FILE:nova_mpeg2_yuv>"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestPamfOracle.cmake")
    set_tests_properties(pamf_generated_reference PROPERTIES FIXTURES_REQUIRED "generated_mpeg2_clip;generated_avc_clip"
        TIMEOUT 60)
endif()

nova_test(pamf_guest_metadata integration/TestPamfGuest.cpp)
add_test(NAME pamf_metadata_mounted COMMAND pamf_guest_metadata_tests --mini)
set_tests_properties(pamf_metadata_mounted PROPERTIES TIMEOUT 10)
add_test(NAME pamf_metadata_fixture COMMAND pamf_guest_metadata_tests --fixture pamf-metadata.elf)
set_tests_properties(pamf_metadata_fixture PROPERTIES FIXTURES_SETUP generated_pamf_guest)
foreach(jit IN ITEMS 0 1)
    add_test(NAME pamf_metadata_elf_jit${jit} COMMAND "${CMAKE_COMMAND}" -E env "NOVA_JIT=${jit}"
        "$<TARGET_FILE:nova>" --elf pamf-metadata.elf)
    set_tests_properties(pamf_metadata_elf_jit${jit} PROPERTIES FIXTURES_REQUIRED generated_pamf_guest
        TIMEOUT 10 PASS_REGULAR_EXPRESSION "PPU exit: 42" FAIL_REGULAR_EXPRESSION "Stopped at PC=|PPU exit: 9")
endforeach()

nova_test(keyboard unit/input/TestKeyboard.cpp)

add_test(NAME keyboard_fixture COMMAND keyboard_tests --fixture open-keyboard.elf)
set_tests_properties(keyboard_fixture PROPERTIES FIXTURES_SETUP open_usb_keyboard)
foreach(jit IN ITEMS 0 1)
    add_test(NAME keyboard_headless_jit${jit} COMMAND "${CMAKE_COMMAND}" -E env --unset=NOVA_USB_KEYBOARD
        "NOVA_JIT=${jit}" "$<TARGET_FILE:nova>" --elf open-keyboard.elf)
    set_tests_properties(keyboard_headless_jit${jit} PROPERTIES FIXTURES_REQUIRED open_usb_keyboard TIMEOUT 10
        PASS_REGULAR_EXPRESSION "PPU exit: 42" FAIL_REGULAR_EXPRESSION "PPU exit: 9|Stopped at PC=")
endforeach()
