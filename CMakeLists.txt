cmake_minimum_required(VERSION 3.20)
project(tanktics C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Debug)
endif()
add_compile_options(-Wall -Wno-unused-label -Wno-unused-variable -Wno-unused-but-set-variable)
set(TANKTICS_PLATFORM "sdl" CACHE STRING "sdl|android")
set(GEN_DIR ${CMAKE_SOURCE_DIR}/build/gen)
file(GLOB HIRES_SOURCES CONFIGURE_DEPENDS src/hires/*.c)

set(RUNTIME_CORE runtime/mem.c runtime/x87.c runtime/userops.c runtime/cpu_regs.c runtime/sha256.c)
add_library(rt_core STATIC ${RUNTIME_CORE})
target_include_directories(rt_core PUBLIC runtime win32)
target_link_libraries(rt_core PUBLIC m)

file(GLOB GEN_SOURCES CONFIGURE_DEPENDS ${GEN_DIR}/*.c)
if(GEN_SOURCES)
  add_library(gen STATIC ${GEN_SOURCES})
  target_include_directories(gen PUBLIC runtime win32 ${GEN_DIR})
  target_compile_options(gen PRIVATE -O1 -w)
  set_source_files_properties(${GEN_SOURCES} PROPERTIES COMPILE_OPTIONS "-O1;-w")
endif()

add_library(rt STATIC runtime/dispatch.c runtime/diag.c runtime/loader.c runtime/trace.c win32/imports.c)
target_sources(rt PRIVATE runtime/heap.c runtime/handles.c win32/kernel32.c win32/files.c win32/paths.c win32/user32.c win32/misc.c win32/msgq.c
    dx/com.c dx/ddraw.c dx/dinput.c dx/dmusic.c audio/mixer.c audio/mss32.c)
target_include_directories(rt PUBLIC runtime win32 platform dx audio)
find_package(Threads REQUIRED)
target_link_libraries(rt PUBLIC Threads::Threads)
add_library(plat_null STATIC platform/null.c platform/input.c platform/touch.c platform/stick.c platform/android_fb.c)
target_link_libraries(rt PUBLIC rt_core)
target_include_directories(plat_null PUBLIC platform)

if(TANKTICS_PLATFORM STREQUAL "android")
  set(ANDROID_NATIVE_APP_GLUE ${ANDROID_NDK}/sources/android/native_app_glue)
  add_library(tanktics SHARED
    src/app.c
    src/modules.c
    ${HIRES_SOURCES}
    platform/android.c
    platform/android_assets.c
    platform/android_fb.c
    platform/android_immersive.c
    platform/input.c
    platform/touch.c
    platform/stick.c
    ${ANDROID_NATIVE_APP_GLUE}/android_native_app_glue.c)
  target_include_directories(tanktics PRIVATE ${ANDROID_NATIVE_APP_GLUE} src)
  target_link_libraries(tanktics rt gen rt_core android log aaudio)
  target_link_options(tanktics PRIVATE -u ANativeActivity_onCreate -Wl,-z,max-page-size=16384)
else()
enable_testing()

add_executable(test_runtime_core tests/c/test_runtime_core.c)
target_include_directories(test_runtime_core PRIVATE runtime tests/c)
target_link_libraries(test_runtime_core rt_core)
add_test(NAME runtime_core COMMAND test_runtime_core)

add_executable(test_runtime_core_be tests/c/test_runtime_core.c ${RUNTIME_CORE})
target_include_directories(test_runtime_core_be PRIVATE runtime win32 tests/c)
target_compile_definitions(test_runtime_core_be PRIVATE GUEST_HOST_BIG_ENDIAN_TEST)
target_link_libraries(test_runtime_core_be m)
add_test(NAME runtime_core_be COMMAND test_runtime_core_be)

find_package(SDL2 REQUIRED)
add_library(plat_sdl STATIC platform/sdl.c platform/input.c platform/touch.c platform/stick.c platform/android_fb.c)
target_include_directories(plat_sdl PUBLIC platform win32 runtime audio)
target_link_libraries(plat_sdl PUBLIC SDL2::SDL2)

add_executable(test_loader tests/c/test_loader.c)
target_include_directories(test_loader PRIVATE runtime win32 tests/c)
target_link_libraries(test_loader rt gen rt plat_null)
add_test(NAME loader COMMAND test_loader ${CMAKE_SOURCE_DIR}/original/game/tankEngl.exe)

add_executable(test_heap tests/c/test_heap.c)
target_link_libraries(test_heap rt gen rt plat_null)
add_test(NAME heap COMMAND test_heap)

add_executable(test_msgq tests/c/test_msgq.c)
target_link_libraries(test_msgq rt gen rt plat_null)
add_test(NAME msgq COMMAND test_msgq)

add_executable(test_paths tests/c/test_paths.c win32/paths.c)
target_include_directories(test_paths PRIVATE win32 tests/c)
add_test(NAME paths COMMAND test_paths ${CMAKE_SOURCE_DIR}/original/game ${CMAKE_SOURCE_DIR}/original/cd)

add_executable(test_ddraw tests/c/test_ddraw.c)
target_link_libraries(test_ddraw rt gen rt plat_null)
add_test(NAME ddraw COMMAND test_ddraw)

add_executable(test_ddraw_bltfast tests/c/test_ddraw_bltfast.c)
target_link_libraries(test_ddraw_bltfast rt gen rt plat_null)
add_test(NAME ddraw_bltfast COMMAND test_ddraw_bltfast)

add_executable(test_dinput tests/c/test_dinput.c)
target_link_libraries(test_dinput rt gen rt plat_null)
add_test(NAME dinput COMMAND test_dinput)

add_executable(test_mouse_gain tests/c/test_mouse_gain.c)
target_link_libraries(test_mouse_gain plat_null)
target_include_directories(test_mouse_gain PRIVATE tests/c platform)
add_test(NAME mouse_gain COMMAND test_mouse_gain)

add_executable(test_touch tests/c/test_touch.c)
target_link_libraries(test_touch plat_null)
target_include_directories(test_touch PRIVATE tests/c platform)
add_test(NAME touch COMMAND test_touch)

add_executable(test_stick tests/c/test_stick.c platform/stick.c)
target_include_directories(test_stick PRIVATE tests/c platform)
target_link_libraries(test_stick m)
add_test(NAME stick COMMAND test_stick)

add_executable(test_user32 tests/c/test_user32.c)
target_link_libraries(test_user32 rt gen rt plat_null)
add_test(NAME user32 COMMAND test_user32)

add_executable(test_trace tests/c/test_trace.c)
target_link_libraries(test_trace rt gen rt plat_null)
add_test(NAME trace COMMAND test_trace)

add_executable(test_mixer tests/c/test_mixer.c audio/mixer.c)
target_include_directories(test_mixer PRIVATE audio tests/c)
target_link_libraries(test_mixer Threads::Threads m)
add_test(NAME mixer COMMAND test_mixer)

add_executable(test_mss32 tests/c/test_mss32.c)
target_link_libraries(test_mss32 rt gen rt plat_null)
add_test(NAME mss32 COMMAND test_mss32)

add_executable(test_x87_idiv tests/c/test_x87_idiv.c)
target_include_directories(test_x87_idiv PRIVATE runtime tests/c)
target_link_libraries(test_x87_idiv rt_core)
add_test(NAME x87_idiv COMMAND test_x87_idiv)

add_executable(test_leaks tests/c/test_leaks.c)
target_link_libraries(test_leaks rt gen rt plat_null)
add_test(NAME leaks COMMAND test_leaks)

add_executable(test_mem_range tests/c/test_mem_range.c)
target_link_libraries(test_mem_range rt gen rt plat_null)
add_test(NAME mem_range COMMAND test_mem_range)

add_executable(test_writefile tests/c/test_writefile.c)
target_link_libraries(test_writefile rt gen rt plat_null)
add_test(NAME writefile COMMAND test_writefile)

add_executable(test_findfile tests/c/test_findfile.c)
target_link_libraries(test_findfile rt gen rt plat_null)
add_test(NAME findfile COMMAND test_findfile ${CMAKE_SOURCE_DIR}/original/game)

add_executable(test_kernel_lcid tests/c/test_kernel_lcid.c)
target_link_libraries(test_kernel_lcid rt gen rt plat_null)
add_test(NAME kernel_lcid COMMAND test_kernel_lcid)

add_executable(test_sha256 tests/c/test_sha256.c runtime/sha256.c)
target_include_directories(test_sha256 PRIVATE runtime tests/c)
add_test(NAME sha256 COMMAND test_sha256)

add_executable(test_cpuid tests/c/test_cpuid.c)
target_include_directories(test_cpuid PRIVATE runtime tests/c)
target_link_libraries(test_cpuid rt_core)
add_test(NAME cpuid COMMAND test_cpuid)

add_executable(test_com_refs tests/c/test_com_refs.c)
target_link_libraries(test_com_refs rt gen rt plat_null)
add_test(NAME com_refs COMMAND test_com_refs)

add_executable(test_android_fb tests/c/test_android_fb.c platform/android_fb.c)
target_include_directories(test_android_fb PRIVATE platform tests/c)
add_test(NAME android_fb COMMAND test_android_fb)

add_executable(test_hires_geom tests/c/test_hires_geom.c ${HIRES_SOURCES})
target_include_directories(test_hires_geom PRIVATE runtime win32 src tests/c)
target_link_libraries(test_hires_geom rt gen rt plat_null)
add_test(NAME hires_geom COMMAND test_hires_geom)

add_executable(test_hires_diff tests/c/test_hires_diff.c tests/c/hires_diff.c src/modules.c ${HIRES_SOURCES})
target_include_directories(test_hires_diff PRIVATE runtime win32 src tests/c ${GEN_DIR})
target_link_libraries(test_hires_diff rt gen rt plat_null)
add_test(NAME hires_diff COMMAND test_hires_diff ${CMAKE_SOURCE_DIR}/original/game/tankEngl.exe)

add_executable(test_hires_wide tests/c/test_hires_wide.c tests/c/hires_diff.c src/modules.c ${HIRES_SOURCES})
target_include_directories(test_hires_wide PRIVATE runtime win32 src tests/c ${GEN_DIR})
target_link_libraries(test_hires_wide rt gen rt plat_null)
add_test(NAME hires_wide COMMAND test_hires_wide ${CMAKE_SOURCE_DIR}/original/game/tankEngl.exe)

add_executable(capture_shapes EXCLUDE_FROM_ALL tools/hires/capture_shapes.c tests/c/hires_diff.c src/modules.c ${HIRES_SOURCES})
target_compile_definitions(capture_shapes PRIVATE HIRES_CAPTURE_BUILD)
target_include_directories(capture_shapes PRIVATE runtime win32 src tests/c ${GEN_DIR})
target_link_libraries(capture_shapes rt gen rt plat_null)

add_executable(tanktics src/main.c src/modules.c src/app.c ${HIRES_SOURCES})
target_include_directories(tanktics PRIVATE src)
target_link_libraries(tanktics rt gen rt plat_sdl)
endif()
add_executable(test_hires_compose tests/c/test_hires_compose.c ${HIRES_SOURCES})
target_include_directories(test_hires_compose PRIVATE runtime win32 src tests/c)
target_link_libraries(test_hires_compose rt gen rt plat_null)
add_test(NAME hires_compose COMMAND test_hires_compose)
