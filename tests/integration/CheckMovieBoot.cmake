# Boot the same original ELF through the real frontend, without a host harness.
if(NOT DEFINED movie_file)
    set(movie_file movie.elf)
endif()
execute_process(COMMAND "${CMAKE_COMMAND}" -E env NOVA_FRAME_STATS=1 "${NOVA}" --elf "${dir}/${movie_file}"
    RESULT_VARIABLE rc OUTPUT_VARIABLE output ERROR_VARIABLE trace TIMEOUT 15)
if(NOT rc EQUAL 0 OR NOT output MATCHES "PPU exit: 42")
    message(FATAL_ERROR "Movie guest did not boot: rc=${rc}, ${output}, ${trace}")
endif()
string(REGEX MATCHALL "NOVA_FRAME_TICK [0-9]+ [01]" ticks "${trace}")
list(LENGTH ticks count)
if(NOT count EQUAL expected_frames OR trace MATCHES "NOVA_FRAME_TICK [0-9]+ 1")
    message(FATAL_ERROR "Expected ${expected_frames} movie flips with no RSX draw, got ${count}: ${trace}")
endif()
