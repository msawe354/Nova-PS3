target_sources(nova_core PRIVATE GameLoader.cpp sfo/SFOParser.cpp elf/ELFLoader.cpp elf/PSL1GHTImports.cpp elf/PSL1GHTOpd.cpp)

target_sources(nova_core PRIVATE prx/PRXImports.cpp)

if(WIN32)
    target_sources(nova_core PRIVATE self/SELFMetadata.cpp)
    target_link_libraries(nova_core PRIVATE bcrypt)
endif()
