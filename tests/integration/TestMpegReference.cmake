set(dir "${CMAKE_CURRENT_BINARY_DIR}/mpeg-reference")
file(MAKE_DIRECTORY "${dir}")
set(ps "${dir}/synthetic.ps")
set(es "${dir}/synthetic.m2v")

execute_process(COMMAND "${FFMPEG}" -hide_banner -loglevel error -nostdin -y
    -f lavfi -i "testsrc2=size=96x64:rate=25" -frames:v 25 -an
    -c:v mpeg2video -bf 2 -g 12 -f vob "${ps}"
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${FFMPEG}" -hide_banner -loglevel error -nostdin -y -i "${ps}"
    -map 0:v:0 -c:v copy -f mpeg2video "${es}"
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${COMPARE}" --reference "${ps}" "${es}"
    COMMAND_ERROR_IS_FATAL ANY)

set(sizes "${dir}/packet-sizes.txt")
set(assembled "${dir}/assembled.m2v")
set(reference_yuv "${dir}/direct.yuv")
set(assembled_yuv "${dir}/assembled.yuv")
execute_process(COMMAND "${FFPROBE}" -v error -f mpegvideo -show_packets -show_entries packet=size
    -of csv=p=0 "${es}" OUTPUT_FILE "${sizes}" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${ASSEMBLE}" --reference "${ps}" "${sizes}" "${assembled}"
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${CMAKE_COMMAND}" -E compare_files "${es}" "${assembled}"
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${FFMPEG}" -hide_banner -loglevel error -xerror -nostdin -y
    -err_detect explode -i "${ps}" -map 0:v:0 -fps_mode passthrough -pix_fmt yuv420p
    -threads 1 -f rawvideo "${reference_yuv}" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${FFMPEG}" -hide_banner -loglevel error -xerror -nostdin -y
    -err_detect explode -f mpegvideo -i "${assembled}" -map 0:v:0
    -fps_mode passthrough -pix_fmt yuv420p -threads 1 -f rawvideo "${assembled_yuv}"
    COMMAND_ERROR_IS_FATAL ANY)

math(EXPR frame_bytes "96 * 64 * 3 / 2")
math(EXPR expected_bytes "${frame_bytes} * 25")
math(EXPR last_frame "${frame_bytes} * 24")
file(SIZE "${reference_yuv}" actual_bytes)
if(NOT actual_bytes EQUAL expected_bytes)
    message(FATAL_ERROR "Expected 25 decoded YUV420p frames, got ${actual_bytes} bytes")
endif()
file(READ "${reference_yuv}" first LIMIT ${frame_bytes} HEX)
file(READ "${reference_yuv}" last OFFSET ${last_frame} LIMIT ${frame_bytes} HEX)
if(first STREQUAL last)
    message(FATAL_ERROR "Moving test pattern decoded to identical first and last frames")
endif()
execute_process(COMMAND "${CMAKE_COMMAND}" -E compare_files "${reference_yuv}" "${assembled_yuv}"
    COMMAND_ERROR_IS_FATAL ANY)
message(STATUS "25 decoded YUV420p frames, ${actual_bytes} bytes, all planes identical")
