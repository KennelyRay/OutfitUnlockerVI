cmake_minimum_required(VERSION 3.21)
project(VertixWardrobe VERSION 0.15.0 LANGUAGES CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "ViceHook plugins are x64 only")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")  # static CRT: no VC++ redist needed

# The SDK folder of the ViceHook 0.29.2 release zip (tools/fetch-sdk.ps1 puts it here).
set(VICEHOOK_SDK "${CMAKE_SOURCE_DIR}/third_party/vicehook-sdk" CACHE PATH "ViceHook SDK folder (inc/ and lib/)")
if(NOT EXISTS "${VICEHOOK_SDK}/lib/ViceHook.lib")
  message(FATAL_ERROR "ViceHook SDK not found in ${VICEHOOK_SDK}. Run tools/fetch-sdk.ps1 first.")
endif()

add_library(VertixWardrobe SHARED
  src/plugin.cpp
  src/log.cpp
  src/paths.cpp
  src/config.cpp
  src/runner.cpp
  src/gates.cpp
  src/entitlement.cpp
  src/game_state.cpp
  src/probe.cpp
  src/capture.cpp
  src/perf.cpp
  src/preview.cpp
  src/fitcam.cpp
  src/holdcam.cpp
  src/unlock.cpp
  src/unlocked.cpp
  src/style.cpp
  src/toast.cpp
  src/obtain.cpp
  src/shopdata.cpp
  src/icons.cpp
  src/lists.cpp
  src/looks.cpp
  src/padicons.cpp
  src/pictures.cpp
  src/menu.cpp
  src/gamedata.cpp
  src/catalog.cpp
  src/browse.cpp
)
# /bigobj: src/data/catalog_meta.inc is a 6,312-row table
set_source_files_properties(src/catalog.cpp PROPERTIES COMPILE_OPTIONS "/bigobj")
set_target_properties(VertixWardrobe PROPERTIES SUFFIX ".asi")
target_include_directories(VertixWardrobe PRIVATE "${VICEHOOK_SDK}/inc" src)
target_link_libraries(VertixWardrobe PRIVATE "${VICEHOOK_SDK}/lib/ViceHook.lib" version winhttp windowscodecs ole32)
target_compile_definitions(VertixWardrobe PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE
  WU_VERSION="${PROJECT_VERSION}")
target_compile_options(VertixWardrobe PRIVATE /W4 /WX /utf-8 /permissive-)

# vhsim, ViceHook's plugin simulator (runs the plugin with no game): build/vhsim/vhsim.exe
option(VICEHOOK_SIM "Build vhsim, the plugin simulator" ON)
if(VICEHOOK_SIM AND EXISTS "${VICEHOOK_SDK}/sim/CMakeLists.txt")
  add_subdirectory("${VICEHOOK_SDK}/sim" vhsim-build)
endif()
