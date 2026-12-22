file(MAKE_DIRECTORY "${OUT}")
execute_process(COMMAND "${FIXTURE}" "--${FORMAT}-reference" WORKING_DIRECTORY "${OUT}"
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${FFMPEG}" -v error -xerror -nostdin -y -i blocks.dds -frames:v 1
    -pix_fmt rgba -threads 1 -f rawvideo reference.rgba WORKING_DIRECTORY "${OUT}"
    COMMAND_ERROR_IS_FATAL ANY)
file(SIZE "${OUT}/reference.rgba" bytes)
if((FORMAT STREQUAL "bc1" AND NOT bytes EQUAL 216) OR
   (NOT FORMAT STREQUAL "bc1" AND NOT bytes EQUAL 128))
    message(FATAL_ERROR "Unexpected RGBA readback size, got ${bytes} bytes")
endif()
execute_process(COMMAND "${CMAKE_COMMAND}" -E compare_files guest.rgba reference.rgba
    WORKING_DIRECTORY "${OUT}" COMMAND_ERROR_IS_FATAL ANY)
