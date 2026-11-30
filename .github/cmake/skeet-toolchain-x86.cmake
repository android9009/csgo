set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR i686)

set(SKEET_LLVM_MINGW_ROOT "$ENV{SKEET_LLVM_MINGW_ROOT}" CACHE PATH
  "LLVM-MinGW root containing the i686 Windows toolchain and sysroot")
if(NOT SKEET_LLVM_MINGW_ROOT)
  message(FATAL_ERROR "Set SKEET_LLVM_MINGW_ROOT")
endif()
get_filename_component(SKEET_LLVM_MINGW_ROOT "${SKEET_LLVM_MINGW_ROOT}" ABSOLUTE)

set(_bin "${SKEET_LLVM_MINGW_ROOT}/bin")
set(CMAKE_C_COMPILER   "${_bin}/i686-w64-mingw32-clang.exe")
set(CMAKE_CXX_COMPILER "${_bin}/i686-w64-mingw32-clang++.exe")
set(CMAKE_C_COMPILER_TARGET i686-w64-windows-gnu)
set(CMAKE_CXX_COMPILER_TARGET i686-w64-windows-gnu)

# Не требуем windres/llvm-ar/llvm-ranlib — могут отсутствовать в бинарном релизе
set(CMAKE_C_FLAGS_INIT   "-m32 -msse2 -mfpmath=sse -ffp-contract=off -fno-fast-math")
set(CMAKE_CXX_FLAGS_INIT "-m32 -msse2 -mfpmath=sse -ffp-contract=off -fno-fast-math")

list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES SKEET_LLVM_MINGW_ROOT)
