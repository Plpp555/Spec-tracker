cmake_minimum_required(VERSION 3.18)
project(OutbreakBench LANGUAGES C CXX)
if(WIN32)
  enable_language(RC)
endif()

# ---------------------------------------------------------------------------------------------------------------------
# Outbreak Bench: Vulkan 1.0 based 3D benchmark for Windows (x64 / ARM64) and Android.
#   Windows : cmake -B build -A x64   (or -A ARM64)  &&  cmake --build build --config Release
#   Android : see android/ (Gradle drives this file through externalNativeBuild)
#   Linux   : headless offscreen build for continuous integration (software or hardware Vulkan)
# ---------------------------------------------------------------------------------------------------------------------

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(MSVC)
  # static C runtime: nothing to install next to the executable
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

file(GLOB_RECURSE OB_CORE_SOURCES CONFIGURE_DEPENDS
  src/core/*.cpp src/gfx/*.cpp src/gen/*.cpp src/assets/*.cpp src/sim/*.cpp src/camera/*.cpp src/bench/*.cpp src/app/*.cpp)

add_library(obcore STATIC ${OB_CORE_SOURCES})
target_include_directories(obcore PUBLIC src third_party/vulkan third_party/stb)

if(MSVC)
  # /fp:precise: the benchmark relies on IEEE results that are identical on every CPU (no fast-math, no contraction)
  target_compile_options(obcore PUBLIC /utf-8 /fp:precise /W3 /permissive- /EHsc /Zc:__cplusplus /wd4244 /wd4267 /wd4305 /wd4996)
  target_compile_definitions(obcore PUBLIC _CRT_SECURE_NO_WARNINGS)
else()
  # -ffp-contract=off: no fused multiply-add, so ARM and x86 CPUs compute bit identical simulation results
  target_compile_options(obcore PUBLIC -O3 -ffp-contract=off -fno-math-errno -fno-fast-math -Wall -Wextra
    -Wno-missing-field-initializers -Wno-unused-parameter -Wno-cast-function-type -fvisibility=hidden)
  if(NOT ANDROID AND NOT WIN32)
    target_link_libraries(obcore PUBLIC dl pthread)
  endif()
endif()

if(ANDROID)
  target_link_libraries(obcore PUBLIC log android)
endif()
if(WIN32)
  target_compile_definitions(obcore PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
  if(MINGW)
    target_compile_definitions(obcore PUBLIC __USE_MINGW_ANSI_STDIO=1)  # %zu etc. in the printf family
  endif()
endif()

# ---------------------------------------------------------------------------------------------------------------------
if(ANDROID)
  set(NATIVE_APP_GLUE ${ANDROID_NDK}/sources/android/native_app_glue)
  add_library(native_app_glue STATIC ${NATIVE_APP_GLUE}/android_native_app_glue.c)
  target_include_directories(native_app_glue PUBLIC ${NATIVE_APP_GLUE})
  add_library(outbreakbench SHARED src/platform/android_main.cpp)
  target_link_libraries(outbreakbench PRIVATE obcore native_app_glue)
  # keep ANativeActivity_onCreate visible
  set_target_properties(outbreakbench PROPERTIES LINK_FLAGS "-u ANativeActivity_onCreate -Wl,--gc-sections")
  if(CMAKE_ANDROID_ARCH_ABI STREQUAL "arm64-v8a")
    target_link_options(outbreakbench PRIVATE -Wl,-z,max-page-size=16384)
  endif()
elseif(WIN32)
  add_executable(OutbreakBench WIN32 src/platform/win32_main.cpp src/platform/win32.rc)
  target_link_libraries(OutbreakBench PRIVATE obcore)
  if(MSVC)
    target_link_options(OutbreakBench PRIVATE /MANIFEST:NO)
  else()
    target_link_options(OutbreakBench PRIVATE -static -mwindows)
  endif()
  target_link_libraries(OutbreakBench PRIVATE user32 gdi32 shell32 ole32 advapi32 winmm)
else()
  add_executable(outbreakbench_cli src/platform/linux_main.cpp)
  target_link_libraries(outbreakbench_cli PRIVATE obcore)
endif()
