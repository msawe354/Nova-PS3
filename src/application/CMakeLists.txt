target_sources(nova PRIVATE Application.cpp cli/CommandLineParser.cpp cli/PadReplay.cpp)
if(WIN32)
    target_sources(nova PRIVATE ../platform/windows/WindowsLauncher.cpp)
    find_program(NOVA_CSC csc HINTS "$ENV{WINDIR}/Microsoft.NET/Framework64/v4.0.30319")
    if(NOVA_CSC)
        set(launcher "${CMAKE_BINARY_DIR}/NovaPS3.exe")
        string(REPLACE "/" "\\" launcher_dir "${PROJECT_SOURCE_DIR}/launcher")
        add_custom_command(OUTPUT "${launcher}"
            COMMAND "${NOVA_CSC}" /nologo /codepage:65001 /target:winexe /out:NovaPS3.exe
                    "${launcher_dir}\\Disc.cs" "${launcher_dir}\\Nova.cs"
            WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
            DEPENDS "${PROJECT_SOURCE_DIR}/launcher/Disc.cs" "${PROJECT_SOURCE_DIR}/launcher/Nova.cs"
            VERBATIM)
        add_custom_target(nova_launcher DEPENDS "${launcher}")
        add_dependencies(nova nova_launcher)
        if(CMAKE_CONFIGURATION_TYPES)
            add_custom_command(TARGET nova_launcher POST_BUILD
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${launcher}" "$<TARGET_FILE_DIR:nova>/NovaPS3.exe")
        endif()
    endif()
endif()
