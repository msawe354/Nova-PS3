set(raw "${CMAKE_CURRENT_BINARY_DIR}/sdl-elf-output.raw")
execute_process(COMMAND "${CMAKE_COMMAND}" -E env "NOVA_AUDIO=sdl" "NOVA_SDL_QUEUE_BLOCKS=12"
    "NOVA_SDL_AUDIO_DEVICE=" "SDL_AUDIODRIVER=disk" "SDL_DISKAUDIODELAY=1" "SDL_DISKAUDIOFILE=${raw}"
    "${NOVA}" --elf "${GUEST}" RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL 0 OR NOT out MATCHES "PPU exit: 42")
    message(FATAL_ERROR "Audio ELF failed: ${rc}, ${out} ${err}")
endif()
execute_process(COMMAND "${CHECK}" "${raw}" --verify-elf COMMAND_ERROR_IS_FATAL ANY)
