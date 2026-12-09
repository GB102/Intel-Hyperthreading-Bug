cmake_minimum_required(VERSION 3.21)
project(IntelHyperthreadingBug LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_executable(ht_bench
    src/main.cpp
)

target_include_directories(ht_bench PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

if(WIN32)
    target_sources(ht_bench PRIVATE src/platform/cpu_control_win.cpp)
    target_link_libraries(ht_bench PRIVATE advapi32)
    if(MINGW)
        target_link_options(ht_bench PRIVATE -static -static-libgcc -static-libstdc++)
    endif()
elseif(UNIX AND NOT APPLE)
    target_sources(ht_bench PRIVATE src/platform/cpu_control_linux.cpp)
    find_package(Threads REQUIRED)
    target_link_libraries(ht_bench PRIVATE Threads::Threads)
else()
    message(FATAL_ERROR "Unsupported platform: only Windows and Linux are supported.")
endif()

if(MSVC)
    target_compile_options(ht_bench PRIVATE /O2 /W4 /permissive-)
else()
    target_compile_options(ht_bench PRIVATE -O3 -Wall -Wextra -march=x86-64-v3)
endif()