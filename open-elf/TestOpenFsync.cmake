file(MAKE_DIRECTORY "${dir}")
execute_process(COMMAND "${maker}" --fsync-probe "${dir}/probe.elf" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${exe}" --elf "${dir}/probe.elf"
    RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 20)
if(NOT "${rc}" STREQUAL "0" OR NOT out MATCHES "PPU exit: 42([\r\n]|$)")
    message(FATAL_ERROR "Open fsync import probe failed: ${rc}\n${out}${err}")
endif()
