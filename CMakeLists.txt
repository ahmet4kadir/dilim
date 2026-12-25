cmake_minimum_required(VERSION 3.24)
project(Dilim VERSION 0.1.0 LANGUAGES CXX RC)

if(NOT MSVC)
  message(FATAL_ERROR "Dilim needs MSVC and the Windows SDK.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# Static runtime: the program is one file and needs no redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_library(dilim_options INTERFACE)
target_compile_definitions(dilim_options INTERFACE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00 NTDDI_VERSION=0x0A00000C
                           DILIM_VERSION=L"${PROJECT_VERSION}")
target_compile_options(dilim_options INTERFACE /utf-8 /W4 /WX /permissive- /guard:cf $<$<CONFIG:Release>:/Gy /Gw>)
target_link_options(dilim_options INTERFACE /guard:cf /CETCOMPAT $<$<CONFIG:Release>:/OPT:REF /OPT:ICF /INCREMENTAL:NO>)

file(GLOB CORE_SOURCES CONFIGURE_DEPENDS src/core/*.cpp src/core/*.h)
add_library(dilim_core STATIC ${CORE_SOURCES})
target_link_libraries(dilim_core PUBLIC dilim_options user32)

file(GLOB PLATFORM_SOURCES CONFIGURE_DEPENDS src/platform/*.cpp src/platform/*.h)
add_library(dilim_platform STATIC ${PLATFORM_SOURCES})
target_link_libraries(dilim_platform PUBLIC dilim_core advapi32 ole32 oleaut32 shell32 shlwapi bcrypt uuid wuguid dwmapi psapi version setupapi cfgmgr32 delayimp)
# Only two pages need these. Loading them late keeps the idle program small.
target_link_options(dilim_platform PUBLIC /DELAYLOAD:setupapi.dll /DELAYLOAD:version.dll)

file(GLOB MCP_SOURCES CONFIGURE_DEPENDS src/mcp/*.cpp src/mcp/*.h)
add_library(dilim_mcp STATIC ${MCP_SOURCES})
target_link_libraries(dilim_mcp PUBLIC dilim_platform)

add_executable(dilim-cli tools/cli.cpp)
target_link_libraries(dilim-cli PRIVATE dilim_platform psapi)

if(EXISTS ${CMAKE_SOURCE_DIR}/src/app/main.cpp)
  file(GLOB APP_SOURCES CONFIGURE_DEPENDS src/app/*.cpp src/app/*.h)
  add_executable(Dilim WIN32 ${APP_SOURCES} src/app/app.rc src/app/app.manifest)
  target_link_libraries(Dilim PRIVATE dilim_mcp d2d1 dwrite dwmapi windowscodecs uiautomationcore)
  target_link_options(Dilim PRIVATE /DELAYLOAD:uiautomationcore.dll)
endif()

include(CTest)
if(BUILD_TESTING AND EXISTS ${CMAKE_SOURCE_DIR}/tests/main.cpp)
  file(GLOB TEST_SOURCES CONFIGURE_DEPENDS tests/*.cpp tests/*.h)
  add_executable(dilim-tests ${TEST_SOURCES})
  target_include_directories(dilim-tests SYSTEM PRIVATE tests/vendor)
  target_link_libraries(dilim-tests PRIVATE dilim_mcp)
# Raw strings inside the test macros need the standard preprocessor.
target_compile_options(dilim-tests PRIVATE /Zc:preprocessor)
  target_compile_definitions(dilim-tests PRIVATE DILIM_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
  # One CTest entry per suite, so they can run side by side (ctest -j).
  foreach(suite text tree treemap ntfs protect usage rules history query memory drivers health startup platform delete move export json mcp)
    add_test(NAME ${suite} COMMAND dilim-tests --test-suite=${suite} --no-skipped-summary)
  endforeach()
endif()
