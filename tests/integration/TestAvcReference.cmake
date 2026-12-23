set(dir "${CMAKE_CURRENT_BINARY_DIR}/avc-reference")
file(MAKE_DIRECTORY "${dir}")
# The external encoder is only a fixture generator; Nova itself uses the
# decoder in libavcodec. FFprobe only verifies the native stream parser’s boundaries.
execute_process(COMMAND "${FFMPEG}" -hide_banner -loglevel error -nostdin -y
    -f lavfi -i testsrc2=size=128x72:rate=25 -frames:v 18 -an -pix_fmt yuv420p -threads 1
    -c:v libx264 -profile:v main -level 3.0 -bf 2 -g 9 -x264-params aud=1:scenecut=0:b-adapt=0
    -f h264 "${dir}/moving.h264" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${FFPROBE}" -v error -f h264 -show_packets -show_entries packet=size
    -of default=nw=1 "${dir}/moving.h264" OUTPUT_FILE "${dir}/au.txt" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${FFPROBE}" -v error -f h264 -show_frames -show_entries frame=pkt_pos
    -of default=nw=1 "${dir}/moving.h264" OUTPUT_FILE "${dir}/display.txt" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${FFMPEG}" -v error -xerror -nostdin -y -err_detect explode -f h264
    -i "${dir}/moving.h264" -map 0:v:0 -fps_mode passthrough -pix_fmt yuv420p -threads 1
    -f rawvideo "${dir}/oracle.yuv" COMMAND_ERROR_IS_FATAL ANY)
foreach(chunk IN ITEMS 1 37 4096)
    execute_process(COMMAND "${CHECK}" "${dir}/moving.h264" "${dir}/au.txt" "${dir}/display.txt"
        "${dir}/oracle.yuv" ${chunk} COMMAND_ERROR_IS_FATAL ANY)
endforeach()
execute_process(COMMAND "${DECODE}" --avc-annex-b "${dir}/moving.h264" OUTPUT_FILE "${dir}/cli.yuv"
    ERROR_VARIABLE stats COMMAND_ERROR_IS_FATAL ANY)
if(NOT stats MATCHES "128x72 frames=18 drained=[1-9]")
    message(FATAL_ERROR "unexpected standalone AVC result: ${stats}")
endif()
execute_process(COMMAND "${CMAKE_COMMAND}" -E compare_files "${dir}/cli.yuv" "${dir}/oracle.yuv"
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${CLOCKS}" --synthetic "${dir}/moving.h264" "${dir}/au.txt" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${SESSION}" avc "${dir}/moving.h264" "${dir}/oracle.yuv" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${GUESTVDEC}" avc "${dir}/moving.h264" "${dir}/oracle.yuv" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${FFMPEG}" -nostdin -v error -xerror -y -f h264 -i "${dir}/moving.h264"
    -vf "scale=in_color_matrix=bt709:in_range=tv:out_range=pc:flags=bilinear+accurate_rnd"
    -fps_mode passthrough -pix_fmt argb -threads 1 -f rawvideo "${dir}/bt709.argb"
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${GUESTVDEC}" avc "${dir}/moving.h264" "${dir}/oracle.yuv" "${dir}/bt709.argb" "${dir}/movie.elf"
    COMMAND_ERROR_IS_FATAL ANY)
# Independent FFmpeg CLI conversion of our decoded stream to packed U0 Y0 V0 Y1.
execute_process(COMMAND "${FFMPEG}" -nostdin -v error -xerror -y -i "${dir}/moving.h264" -map 0:v:0
    -vf "scale=in_range=tv:out_range=tv:flags=bilinear+accurate_rnd"
    -fps_mode passthrough -pix_fmt uyvy422 -threads 1 -f rawvideo "${dir}/oracle.uyvy" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${GUESTVDEC}" avc-uyvy "${dir}/moving.h264" "${dir}/oracle.uyvy" COMMAND_ERROR_IS_FATAL ANY)
set(expected_frames 18)
include("${CMAKE_CURRENT_LIST_DIR}/CheckMovieBoot.cmake")
