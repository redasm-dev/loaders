cmake_minimum_required(VERSION 3.20)
project(redasm-loaders C)

if(NOT TARGET redasm::redasm)
    find_package(redasm REQUIRED)
endif()

add_subdirectory(android)
add_subdirectory(elf)
add_subdirectory(gameboy)
add_subdirectory(mz)
add_subdirectory(nes)
add_subdirectory(psx)
add_subdirectory(xbe)
add_subdirectory(zxspectrum)

redasm_install_plugins(loaders)
