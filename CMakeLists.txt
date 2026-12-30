cmake_minimum_required(VERSION 3.16)
project(PopatypeX1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# The game (ProjectZomboid64.exe) is a 64-bit process: the DLL must be x64 too.
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "Build for x64 (Visual Studio: cmake -A x64 ...; MSYS2: use the mingw64 shell)")
endif()

set(COMMON_DEFS UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)

# ---------------------------------------------------------------------------------------------
# PopatypeX1_x64.dll - injected into the game
#
#   src/dll/dllmain.cpp   entry point
#   src/dll/app/          controller, input, settings, frame hooks      (Windows)
#   src/dll/core/         log, JNI helpers, text                        (portable)
#   src/dll/game/         game data through JNI                         (portable, tested on Linux)
#   src/dll/render/       OpenGL overlay                                (GL only)
#   src/dll/ui/           menu logic                                    (portable, tested on Linux)
# ---------------------------------------------------------------------------------------------
file(GLOB_RECURSE PZ_DLL_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/dll/*.cpp)
list(FILTER PZ_DLL_SOURCES EXCLUDE REGEX ".*/app/.*\\.cpp$")  # added explicitly below
set(PZ_APP_SOURCES
  src/dll/app/app.cpp
  src/dll/app/hooks.cpp
  src/dll/app/input.cpp
  src/dll/app/settings.cpp)
add_library(PopatypeX1_x64 SHARED
  ${PZ_DLL_SOURCES}
  ${PZ_APP_SOURCES}
  third_party/minhook/src/buffer.c
  third_party/minhook/src/hook.c
  third_party/minhook/src/trampoline.c
  third_party/minhook/src/hde/hde64.c
  third_party/minhook/src/hde/hde32.c)
target_include_directories(PopatypeX1_x64 PRIVATE
  src/dll
  third_party/minhook/include
  third_party/minhook/src
  third_party/jni
  third_party/jni/win32)
target_compile_definitions(PopatypeX1_x64 PRIVATE ${COMMON_DEFS})
target_compile_options(PopatypeX1_x64 PRIVATE $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-fno-rtti>)
target_link_libraries(PopatypeX1_x64 PRIVATE opengl32 gdi32 user32)
set_target_properties(PopatypeX1_x64 PROPERTIES OUTPUT_NAME PopatypeX1_x64 PREFIX "")

# ---------------------------------------------------------------------------------------------
# PopatypeX1_injector.exe - console tool that loads the DLL into the game process
# ---------------------------------------------------------------------------------------------
add_executable(PopatypeX1_injector src/injector/injector.cpp)
target_compile_definitions(PopatypeX1_injector PRIVATE ${COMMON_DEFS})

if(MSVC)
  # Static CRT: neither the DLL nor the injector needs the Visual C++ Redistributable.
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_compile_options(PopatypeX1_x64 PRIVATE /W4 /utf-8)
  target_compile_options(PopatypeX1_injector PRIVATE /W4 /utf-8)
  # MinHook's sources are not /W4-clean; keep our own code strict.
  set_source_files_properties(
    third_party/minhook/src/buffer.c third_party/minhook/src/hook.c
    third_party/minhook/src/trampoline.c third_party/minhook/src/hde/hde64.c
    third_party/minhook/src/hde/hde32.c PROPERTIES COMPILE_OPTIONS "/W3")
elseif(MINGW)
  # -static: no libstdc++/libgcc DLL dependencies.
  target_link_options(PopatypeX1_x64 PRIVATE -static -Wl,--exclude-all-symbols)
  target_link_options(PopatypeX1_injector PRIVATE -static -municode)  # -municode: CRT calls wmain()
  target_compile_options(PopatypeX1_x64 PRIVATE -Wall -Wextra)
  target_compile_options(PopatypeX1_injector PRIVATE -Wall -Wextra)
endif()
