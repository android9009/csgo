cmake_minimum_required(VERSION 3.21)
project(mapper CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(mapper
    src/main.cpp
    src/unpk.cpp
    src/rebuild.cpp
)

if(MSVC)
    # исходники в UTF-8 (русские строки) + корректные диагностики
    target_compile_options(mapper PRIVATE /W4 /utf-8)
else()
    target_compile_options(mapper PRIVATE -Wall -Wextra)
endif()
