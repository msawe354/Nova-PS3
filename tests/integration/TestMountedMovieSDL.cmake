set(dir "${CMAKE_CURRENT_BINARY_DIR}/mounted-movie")
set(raw "${dir}/sdl-device.raw")
# SDL may emit complete silence blocks while its device waits for the producer.
# Every independently generated reference block in this specific fixture is non-silent.
execute_process(COMMAND "${CMAKE_COMMAND}" -E env NOVA_AUDIO=sdl NOVA_SDL_AUDIO_DEVICE=
    SDL_AUDIODRIVER=disk SDL_DISKAUDIODELAY=4 "SDL_DISKAUDIOFILE=${raw}" NOVA_SDL_QUEUE_BLOCKS=12
    "${NOVA}" --boot "${dir}/disc" OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc TIMEOUT 15)
if(NOT rc EQUAL 0 OR NOT out MATCHES "PPU exit: 42")
    message(FATAL_ERROR "SDL guest boot failed: ${rc} ${out} ${err}")
endif()
execute_process(COMMAND "${VERIFY}" --verify-sdl-movie "${raw}" "${CMAKE_CURRENT_BINARY_DIR}/pamf-oracle/stereo-ref.pcm"
    COMMAND_ERROR_IS_FATAL ANY)
