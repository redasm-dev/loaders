cmake_minimum_required(VERSION 3.20)

project(android C)

if(NOT TARGET redasm::redasm)
    find_package(redasm REQUIRED)
endif()

add_library(${PROJECT_NAME} SHARED)

target_sources(${PROJECT_NAME} 
    PRIVATE
        apk/apk.c
        dalvik/dalvik.c
        dalvik/formats.c
        dalvik/opcodes.c
        dex/emitter/code.c
        dex/emitter/emitter.c
        dex/emitter/names.c
        dex/emitter/sections.c
        dex/parser/code.c
        dex/parser/format.c
        dex/parser/mutf8.c
        dex/parser/parser.c
        dex/parser/strings.c
        dex/dex.c
        module.c
)

target_include_directories(${PROJECT_NAME}
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}"
)

target_link_libraries(${PROJECT_NAME} PRIVATE redasm::redasm)

