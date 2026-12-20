cmake_minimum_required(VERSION 3.21)
project(fatality_injector CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(fatality_injector WIN32 src/main.cpp)

if(MSVC)
    target_compile_options(fatality_injector PRIVATE /W4 /utf-8)
    target_link_libraries(fatality_injector PRIVATE comdlg32 advapi32)
else()
    target_compile_options(fatality_injector PRIVATE -Wall -Wextra)
    target_link_libraries(fatality_injector PRIVATE comdlg32 advapi32)
endif()
