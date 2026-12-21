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
