cmake_minimum_required(VERSION 3.20)
project(MiaoMi CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")   # 不必另外安裝執行階段

# 版本號取自 CHANGELOG.md 第一個 ## [x.y.z]
file(STRINGS CHANGELOG.md _line REGEX "^## \\[[0-9]+\\.[0-9]+\\.[0-9]+\\]" LIMIT_COUNT 1)
string(REGEX MATCH "[0-9]+\\.[0-9]+\\.[0-9]+" MIAOMI_VERSION "${_line}")
string(REPLACE "." "," MIAOMI_COMMA "${MIAOMI_VERSION}")

add_library(core STATIC core/table.cpp core/coach.cpp core/engine.cpp core/keys.cpp)
target_include_directories(core PUBLIC core)
if(MSVC)
  target_compile_options(core PUBLIC /utf-8 /W4 /permissive-)
else()
  target_compile_options(core PUBLIC -Wall -Wextra)
endif()

enable_testing()
add_executable(core_tests tests/core_tests.cpp)
target_link_libraries(core_tests core)
add_test(NAME core COMMAND core_tests ${CMAKE_SOURCE_DIR}/data)

if(WIN32)
  enable_language(RC)
  add_library(MiaoMi SHARED ime/dll.cpp ime/service.cpp ime/shared.cpp ime/ui.cpp ime/miaomi.rc ime/miaomi.def)
  target_compile_definitions(MiaoMi PRIVATE UNICODE _UNICODE _WIN32_WINNT=0x0A00)
  set_source_files_properties(ime/miaomi.rc PROPERTIES COMPILE_DEFINITIONS "MIAOMI_VERSION=\"${MIAOMI_VERSION}\";MIAOMI_VERSION_COMMA=${MIAOMI_COMMA}"
    INCLUDE_DIRECTORIES ${CMAKE_SOURCE_DIR}/ime)
  target_link_libraries(MiaoMi core d2d1 dwrite windowscodecs shcore ole32 oleaut32 uuid advapi32 user32 gdi32)
  add_executable(e2e tests/e2e.cpp)
  target_compile_definitions(e2e PRIVATE UNICODE _UNICODE _WIN32_WINNT=0x0A00)
  target_link_libraries(e2e core ole32 oleaut32 uuid advapi32 user32 gdi32)
endif()
