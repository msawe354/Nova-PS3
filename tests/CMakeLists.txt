function(nova_test name path)
    add_executable(${name}_tests ${path})
    target_link_libraries(${name}_tests PRIVATE nova_core)
    add_test(NAME ${name} COMMAND ${name}_tests)
endfunction()
find_program(NOVA_NODE node)
find_program(NOVA_GIT git)
if(NOVA_NODE AND NOVA_GIT)
    add_test(NAME publication_guard COMMAND "${NOVA_NODE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestPublication.cjs")
    set_tests_properties(publication_guard PROPERTIES TIMEOUT 60)
    add_test(NAME frame_metrics COMMAND "${NOVA_NODE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestFrameMetrics.cjs")
endif()
nova_test(ppu unit/ppu/TestPPUInteger.cpp)
nova_test(ppu_xer differential/PPUXerAddition.cpp)
nova_test(ppu_rotate differential/PPURotateMask.cpp)
nova_test(ppu_jit_constants differential/PPUJITConstants.cpp)
nova_test(vmx unit/ppu/TestPPUVector.cpp)
nova_test(cell integration/TestPPUSPUCommunication.cpp)
nova_test(elf unit/loader/TestELFLoader.cpp)
nova_test(fifo unit/rsx/TestFIFO.cpp)
nova_test(sfo unit/loader/TestSFOParser.cpp)
nova_test(boot integration/TestGameBoot.cpp)
nova_test(disc_stream integration/TestDiscStream.cpp)
nova_test(mpeg_program_stream integration/TestMpegProgramStream.cpp)
nova_test(mpeg2_access_units integration/TestMpeg2AccessUnits.cpp)
option(NOVA_FFMPEG_TESTS "Compare MPEG demux with an external FFmpeg executable" OFF)
if(NOVA_FFMPEG_TESTS)
    find_program(NOVA_FFMPEG ffmpeg REQUIRED)
    find_program(NOVA_FFPROBE ffprobe REQUIRED)
    add_test(NAME mpeg_ffmpeg_reference COMMAND "${CMAKE_COMMAND}"
        "-DFFMPEG=${NOVA_FFMPEG}" "-DFFPROBE=${NOVA_FFPROBE}"
        "-DCOMPARE=$<TARGET_FILE:mpeg_program_stream_tests>" "-DASSEMBLE=$<TARGET_FILE:mpeg2_access_units_tests>"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestMpegReference.cmake")
    set_tests_properties(mpeg_ffmpeg_reference PROPERTIES TIMEOUT 30)
endif()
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
nova_test(audio unit/audio/TestPorts.cpp)
nova_test(audio_mixer unit/audio/TestMixer.cpp)
nova_test(audio_notify integration/TestAudioNotify.cpp)
add_test(NAME audio_notify_fixture COMMAND audio_notify_tests --fixture)
set_tests_properties(audio_notify_fixture PROPERTIES FIXTURES_SETUP open_audio_guest
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
add_test(NAME audio_guest COMMAND "${CMAKE_COMMAND}" -E env --unset=NOVA_AUDIO
    "$<TARGET_FILE:nova>" --elf audio-notify-fixture.elf)
set_tests_properties(audio_guest PROPERTIES FIXTURES_REQUIRED open_audio_guest
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}" TIMEOUT 10 PASS_REGULAR_EXPRESSION "PPU exit: 42"
    FAIL_REGULAR_EXPRESSION "PPU exit: 9|Stopped at PC=")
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
nova_test(direct_spu_suspend_handoff integration/TestDirectSPUSuspend.cpp)
add_test(NAME direct_spu_terminate_handoff COMMAND direct_spu_suspend_handoff_tests --terminate)
nova_test(direct_spu_yield_fairness integration/TestDirectSPUYield.cpp)
add_executable(direct_spu_fixture_generator integration/TestDirectSPUGroups.cpp)
add_test(NAME direct_spu_fixture COMMAND direct_spu_fixture_generator)
set_tests_properties(direct_spu_fixture PROPERTIES FIXTURES_SETUP open_direct_spu WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
foreach(case threads group-exit embedded-elf yield replace-args suspend terminate)
    foreach(jit 0 1)
        add_test(NAME direct_spu_${case}_jit${jit} COMMAND "${CMAKE_COMMAND}" -E env NOVA_JIT=${jit}
            "$<TARGET_FILE:nova>" --elf direct-spu-${case}.elf)
        set_tests_properties(direct_spu_${case}_jit${jit} PROPERTIES FIXTURES_REQUIRED open_direct_spu
            WORKING_DIRECTORY "${CMAKE_BINARY_DIR}" TIMEOUT 10 PASS_REGULAR_EXPRESSION "PPU exit: 42"
            FAIL_REGULAR_EXPRESSION "PPU exit: 35|Stopped at PC=")
    endforeach()
endforeach()
add_executable(spurs_startup_guest_generator integration/MakeSpursStartupGuest.cpp)
add_test(NAME spurs_startup_fixture COMMAND spurs_startup_guest_generator)
set_tests_properties(spurs_startup_fixture PROPERTIES FIXTURES_SETUP open_spurs_startup WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
foreach(jit 0 1)
    add_test(NAME spurs_startup_jit${jit} COMMAND "${CMAKE_COMMAND}" -E env NOVA_JIT=${jit}
        "$<TARGET_FILE:nova>" --elf open-spurs-startup.elf)
    set_tests_properties(spurs_startup_jit${jit} PROPERTIES FIXTURES_REQUIRED open_spurs_startup
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}" TIMEOUT 10 PASS_REGULAR_EXPRESSION "PPU exit: 42"
        FAIL_REGULAR_EXPRESSION "PPU exit: 35|Stopped at PC=")
endforeach()
nova_test(spurs_vertices integration/TestSpursVertices.cpp)
add_test(NAME spurs_vertices_direct_start COMMAND spurs_vertices_tests --direct-start)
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
    add_test(NAME spinlock_guest_jit${jit} COMMAND "${CMAKE_COMMAND}" -E env NOVA_JIT=${jit}
        "$<TARGET_FILE:nova>" --elf open-spinlock.elf)
    set_tests_properties(spinlock_guest_jit${jit} PROPERTIES FIXTURES_REQUIRED open_spinlock
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}" TIMEOUT 10 PASS_REGULAR_EXPRESSION "PPU exit: 42"
        FAIL_REGULAR_EXPRESSION "PPU exit: 35|Stopped at PC=")
endforeach()
nova_test(threads integration/TestPPUThreads.cpp)
nova_test(gcm unit/rsx/TestMapping.cpp)
nova_test(rsx_sleep_poll integration/TestRSXSleepPoll.cpp)
nova_test(dialogs integration/TestDialogs.cpp)
nova_test(sysutil_callbacks integration/TestSysutilCallbacks.cpp)
nova_test(trophies integration/TestTrophies.cpp)
set_tests_properties(dialogs sysutil_callbacks PROPERTIES ENVIRONMENT "NOVA_WINDOW=hidden")
nova_test(audio_out unit/audio/TestAudioOut.cpp)
nova_test(rsx_pipeline rendering/TestRSXPipeline.cpp)
nova_test(rsx_batches rendering/TestRSXBatches.cpp)
option(NOVA_VULKAN_TESTS "Run physical Vulkan device tests" OFF)
if(NOVA_VULKAN_TESTS)
    nova_test(rsx_texture_reuse rendering/TestRSXTextureReuse.cpp)
    set_tests_properties(rsx_texture_reuse PROPERTIES TIMEOUT 60
        FAIL_REGULAR_EXPRESSION "Validation Error")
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
