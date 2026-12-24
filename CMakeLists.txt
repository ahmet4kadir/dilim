cmake_minimum_required(VERSION 3.24)
project(DiskAtlas VERSION 0.1.0 LANGUAGES CXX RC)

if(NOT MSVC)
  message(FATAL_ERROR "DiskAtlas needs MSVC and the Windows SDK.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# Static runtime: the program is one file and needs no redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_library(atlas_options INTERFACE)
target_compile_definitions(atlas_options INTERFACE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00 NTDDI_VERSION=0x0A00000C
                           ATLAS_VERSION=L"${PROJECT_VERSION}")
target_compile_options(atlas_options INTERFACE /utf-8 /W4 /WX /permissive- /guard:cf $<$<CONFIG:Release>:/Gy /Gw>)
target_link_options(atlas_options INTERFACE /guard:cf /CETCOMPAT $<$<CONFIG:Release>:/OPT:REF /OPT:ICF /INCREMENTAL:NO>)

file(GLOB CORE_SOURCES CONFIGURE_DEPENDS src/core/*.cpp src/core/*.h)
add_library(atlas_core STATIC ${CORE_SOURCES})
target_link_libraries(atlas_core PUBLIC atlas_options user32)

file(GLOB PLATFORM_SOURCES CONFIGURE_DEPENDS src/platform/*.cpp src/platform/*.h)
add_library(atlas_platform STATIC ${PLATFORM_SOURCES})
target_link_libraries(atlas_platform PUBLIC atlas_core advapi32 ole32 shell32 shlwapi bcrypt uuid)

add_executable(atlas-cli tools/cli.cpp)
target_link_libraries(atlas-cli PRIVATE atlas_platform psapi)

if(EXISTS ${CMAKE_SOURCE_DIR}/src/app/main.cpp)
  file(GLOB APP_SOURCES CONFIGURE_DEPENDS src/app/*.cpp src/app/*.h)
  add_executable(DiskAtlas WIN32 ${APP_SOURCES} src/app/app.rc src/app/app.manifest)
  target_link_libraries(DiskAtlas PRIVATE atlas_platform d2d1 dwrite dwmapi windowscodecs)
endif()

include(CTest)
if(BUILD_TESTING AND EXISTS ${CMAKE_SOURCE_DIR}/tests/main.cpp)
  file(GLOB TEST_SOURCES CONFIGURE_DEPENDS tests/*.cpp tests/*.h)
  add_executable(atlas-tests ${TEST_SOURCES})
  target_include_directories(atlas-tests SYSTEM PRIVATE tests/vendor)
  target_link_libraries(atlas-tests PRIVATE atlas_platform)
  # One CTest entry per suite, so they can run side by side (ctest -j).
  foreach(suite text tree treemap ntfs protect usage rules history query platform delete)
    add_test(NAME ${suite} COMMAND atlas-tests --test-suite=${suite} --no-skipped-summary)
  endforeach()
endif()
