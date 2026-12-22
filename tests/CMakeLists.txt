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
nova_test(audio_output_wait integration/TestAudioOutputWait.cpp)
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
nova_test(mfc_lists unit/spu/TestMFCLists.cpp)
nova_test(spu_integer unit/spu/TestSPUInteger.cpp)
nova_test(spurs integration/TestGuestThreading.cpp)
nova_test(spurs_events integration/TestSpursEvents.cpp)
nova_test(spurs_queue integration/TestSpursQueue.cpp)
nova_test(spurs_execution integration/TestSpursExecution.cpp)
nova_test(spurs_mfc_queue_wake integration/TestSpursMfcQueueWake.cpp)
nova_test(spurs_mfc_tag_event integration/TestSpursMfcTagEvent.cpp)
nova_test(spurs_mailbox_event integration/TestSpursMailboxEvent.cpp)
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


# Assemble our own guest source only for the independent PAMF oracle suite.
option(NOVA_MOUNTED_MOVIE_TEST "Boot the original PPC64 two-track PAMF player from a generated disc" OFF)
if(NOVA_MOUNTED_MOVIE_TEST)
    if(NOT NOVA_PAMF_ORACLE)
        message(FATAL_ERROR "NOVA_MOUNTED_MOVIE_TEST requires NOVA_PAMF_ORACLE")
    endif()
    find_program(NOVA_PPC64_AS powerpc64-linux-gnu-as REQUIRED)
    find_program(NOVA_PPC64_OBJCOPY powerpc64-linux-gnu-objcopy REQUIRED)
    set_tests_properties(pamf_generated_reference PROPERTIES FIXTURES_SETUP mounted_movie_source)
    add_test(NAME mounted_movie_disc COMMAND "${CMAKE_COMMAND}"
        "-DASSEMBLER=${NOVA_PPC64_AS}" "-DCOPY=${NOVA_PPC64_OBJCOPY}"
        "-DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/MountedMovie.S"
        "-DPLAYER=$<TARGET_FILE:guest_vdec_callbacks_tests>" "-DNOVA=$<TARGET_FILE:nova>"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestMountedMovie.cmake")
    set_tests_properties(mounted_movie_disc PROPERTIES FIXTURES_REQUIRED mounted_movie_source TIMEOUT 90)
    if(NOVA_SDL_AUDIO)
        set_tests_properties(mounted_movie_disc PROPERTIES FIXTURES_SETUP generated_movie_disc)
        add_test(NAME mounted_movie_sdl COMMAND "${CMAKE_COMMAND}" "-DNOVA=$<TARGET_FILE:nova>"
            "-DVERIFY=$<TARGET_FILE:guest_vdec_callbacks_tests>" -P "${CMAKE_CURRENT_SOURCE_DIR}/integration/TestMountedMovieSDL.cmake")
        set_tests_properties(mounted_movie_sdl PROPERTIES FIXTURES_REQUIRED generated_movie_disc TIMEOUT 20)
    endif()
endif()
