set(dir "${CMAKE_CURRENT_BINARY_DIR}/mpeg-native")
file(MAKE_DIRECTORY "${dir}")

# Width is not a decoder row-stride multiple; B pictures force delayed output.
set(ps "${dir}/moving.ps")
execute_process(COMMAND "${FFMPEG}" -nostdin -hide_banner -loglevel error -y
    -f lavfi -i "testsrc2=size=98x66:rate=25" -frames:v 25 -an
    -pix_fmt yuv420p -threads 1 -c:v mpeg2video -bf 2 -g 12 -f vob "${ps}"
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${FFMPEG}" -nostdin -hide_banner -loglevel error -xerror -y
    -err_detect explode -i "${ps}" -map 0:v:0 -fps_mode passthrough
    -pix_fmt yuv420p -threads 1 -f rawvideo "${dir}/oracle.yuv" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${DECODE}" "${ps}" OUTPUT_FILE "${dir}/native.yuv"
    ERROR_VARIABLE stats COMMAND_ERROR_IS_FATAL ANY)
if(NOT stats MATCHES "YUV420p 98x66 frames=25 drained=[1-9][0-9]*")
    message(FATAL_ERROR "Unexpected decoder output: ${stats}")
endif()
math(EXPR expected "98*66*3/2*25")
file(SIZE "${dir}/native.yuv" bytes)
if(NOT bytes EQUAL expected)
    message(FATAL_ERROR "Expected ${expected} packed YUV bytes; got ${bytes}")
endif()
execute_process(COMMAND "${CMAKE_COMMAND}" -E compare_files "${dir}/native.yuv" "${dir}/oracle.yuv"
    COMMAND_ERROR_IS_FATAL ANY)
message(STATUS "${stats}all ${bytes} native Y/U/V bytes match the original container's reference decode")

# Reuse the fixture generator, not shipped samples; do not mislabel 4:2:2 as 4:2:0.
execute_process(COMMAND "${FFMPEG}" -nostdin -hide_banner -loglevel error -y
    -f lavfi -i "testsrc2=size=98x66:rate=25" -frames:v 3 -an
    -pix_fmt yuv422p -threads 1 -c:v mpeg2video -profile:v 0 -f vob "${dir}/unsupported.ps"
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${DECODE}" "${dir}/unsupported.ps" RESULT_VARIABLE rc
    OUTPUT_FILE "${dir}/unsupported.yuv" ERROR_VARIABLE error)
file(SIZE "${dir}/unsupported.yuv" bad_bytes)
if(rc EQUAL 0 OR NOT error MATCHES "expected 8-bit YUV420p" OR NOT bad_bytes EQUAL 0)
    message(FATAL_ERROR "4:2:2 was not rejected cleanly: rc=${rc}, bytes=${bad_bytes}, ${error}")
endif()

# Independent coded byte positions for the pictures in *display* order.
execute_process(COMMAND "${FFMPEG}" -nostdin -v error -y -i "${ps}" -map 0:v:0 -c:v copy
    -f mpeg2video "${dir}/tag-order.m2v" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${FFPROBE}" -v error -f mpegvideo -select_streams v:0 -show_frames
    -show_entries frame=pkt_pos -of default=nw=1 "${dir}/tag-order.m2v"
    OUTPUT_FILE "${dir}/display-order.txt" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${GUEST}" "${ps}" "${dir}/oracle.yuv" "${dir}/display-order.txt"
    COMMAND_ERROR_IS_FATAL ANY)
