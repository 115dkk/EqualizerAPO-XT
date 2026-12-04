cmake_minimum_required(VERSION 3.22)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
project(EqualizerApoXtAndroidSession LANGUAGES C CXX)

if(ANDROID)
    if(NOT ANDROID_ABI STREQUAL "arm64-v8a")
        message(FATAL_ERROR "android/session requires Android arm64-v8a")
    endif()
    if(ANDROID_PLATFORM_LEVEL LESS 30 OR NOT ANDROID_STL STREQUAL "c++_shared")
        message(FATAL_ERROR "android/session requires API 30 or newer and c++_shared")
    endif()
    set(EAPO_LINUX_HOST OFF)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(EAPO_LINUX_HOST ON)
else()
    message(FATAL_ERROR "android/session supports Android or a Linux host")
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
get_filename_component(EAPO_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
if(ANDROID)
    # The phone's compiler adds a Termux RPATH by default. Stock NDK clang does not
    # recognize this switch, so keep the build portable by checking it first.
    include(CheckCXXCompilerFlag)
    check_cxx_compiler_flag("-fno-termux-rpath" EAPO_HAS_TERMUX_RPATH_SWITCH)
    set(EAPO_DEPS "${EAPO_ROOT}/deps/android/${ANDROID_ABI}")
    set(EAPO_ENGINE_LIBRARY "${EAPO_ROOT}/build-android-engine/libeapoxt_engine.so"
        CACHE FILEPATH "Previously built Android engine")
else()
    set(EAPO_DEPS "${EAPO_ROOT}/deps/host/${CMAKE_SYSTEM_PROCESSOR}")
    set(EAPO_ENGINE_LIBRARY "${EAPO_ROOT}/build-host-engine/libeapoxt_engine.so"
        CACHE FILEPATH "Previously built Linux host engine")
endif()
if(NOT EXISTS "${EAPO_ENGINE_LIBRARY}")
    message(FATAL_ERROR "Build android/engine first: ${EAPO_ENGINE_LIBRARY}")
endif()
add_library(eapoxt_engine SHARED IMPORTED)
set_target_properties(eapoxt_engine PROPERTIES IMPORTED_LOCATION "${EAPO_ENGINE_LIBRARY}")

# Mirror the engine's dependency rule, but inspect the imported binary as well:
# a populated prefix alone does not mean the engine was built with the host.
execute_process(COMMAND "${CMAKE_READELF}" -d "${EAPO_ENGINE_LIBRARY}"
    OUTPUT_VARIABLE EAPO_ENGINE_DYNAMIC RESULT_VARIABLE EAPO_READELF_RESULT)
if(NOT EAPO_READELF_RESULT EQUAL 0)
    message(FATAL_ERROR "Could not inspect the imported engine's VST dependency")
endif()
set(EAPO_ANDROID_VST_ISOLATED OFF)
if(EAPO_ENGINE_DYNAMIC MATCHES "NEEDED[^\n]*libvst_audio_ffi[.]so")
    if(NOT EXISTS "${EAPO_DEPS}/include/vst_audio.h" OR NOT EXISTS "${EAPO_DEPS}/lib/libvst_audio_ffi.so")
        message(FATAL_ERROR "The imported engine requires the vst-audio dependency prefix")
    endif()
    set(EAPO_ANDROID_VST_ISOLATED ON)
endif()
message(STATUS "Session isolated VST host: ${EAPO_ANDROID_VST_ISOLATED}")

execute_process(COMMAND "${CMAKE_READELF}" --dyn-syms -W "${EAPO_ENGINE_LIBRARY}"
    OUTPUT_VARIABLE EAPO_ENGINE_SYMBOLS RESULT_VARIABLE EAPO_SYMBOLS_RESULT)
if(NOT EAPO_SYMBOLS_RESULT EQUAL 0)
    message(FATAL_ERROR "Could not inspect the imported engine's dynamic symbols")
endif()
set(EAPO_VST_WINE_HOST OFF)
if(EAPO_ENGINE_SYMBOLS MATCHES "HostEditClient")
    set(EAPO_VST_WINE_HOST ON)
endif()
message(STATUS "Session Wine VST host: ${EAPO_VST_WINE_HOST}")

add_library(session_core STATIC SessionCore.cpp VstSelfTest.cpp VstEditCore.cpp)
if(EAPO_VST_WINE_HOST)
    target_compile_definitions(session_core PRIVATE EAPO_VST_WINE_HOST)
endif()
if(EAPO_ANDROID_VST_ISOLATED)
    target_compile_definitions(session_core PUBLIC EAPO_VST_ISOLATED)
endif()
set_target_properties(session_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_definitions(session_core PUBLIC MUP_USE_WIDE_STRING)
target_include_directories(session_core PUBLIC
    ${CMAKE_CURRENT_LIST_DIR}
    ${EAPO_ROOT}
    ${EAPO_ROOT}/SubwooferRoutingCore/include
    ${EAPO_DEPS}/include
    ${EAPO_DEPS}/include/muparserx/parser
)
target_link_libraries(session_core PUBLIC eapoxt_engine)

if(ANDROID)
    add_library(eapoxt_session SHARED AAudioOutput.cpp SessionJni.cpp VstEditJni.cpp)
    if(EAPO_VST_WINE_HOST)
        target_compile_definitions(eapoxt_session PRIVATE EAPO_VST_WINE_HOST)
    endif()
    target_link_libraries(eapoxt_session PRIVATE session_core aaudio android log)
endif()
add_executable(session_core_tests SessionCoreTests.cpp SessionAllocationGate.cpp)
target_link_libraries(session_core_tests PRIVATE session_core)
add_executable(vst_edit_core_tests VstEditCoreTests.cpp)
if(EAPO_VST_WINE_HOST)
    target_compile_definitions(vst_edit_core_tests PRIVATE EAPO_VST_WINE_HOST)
endif()
target_link_libraries(vst_edit_core_tests PRIVATE session_core)
if(EAPO_ANDROID_VST_ISOLATED)
    target_compile_definitions(session_core_tests PRIVATE EAPO_VST_TEST_PREFIX="${EAPO_DEPS}")
endif()
# Export allocation interceptors so engine DSO allocations on the render thread
# also enter the gate (the same new/delete approach as AndroidAllocationGate).
target_link_options(session_core_tests PRIVATE -Wl,--export-dynamic)

# Two small programs for what the app's Kotlin and Java side shares with this
# library: the JSON the service passes on, and the ring the capture helper
# writes. CaptureRingConsumer reads a file the Java producer wrote, so the
# layout is checked from both languages (see the host job in android.yml).
set(EAPO_APP_TESTS "${EAPO_ROOT}/Editor/android/tests/native")
add_executable(session_stats_json_test "${EAPO_APP_TESTS}/SessionStatsJsonTest.cpp")
target_link_libraries(session_stats_json_test PRIVATE session_core)
add_executable(capture_ring_consumer "${EAPO_APP_TESTS}/CaptureRingConsumer.cpp")
target_include_directories(capture_ring_consumer PRIVATE ${EAPO_ROOT})

set(EAPO_SESSION_TARGETS session_core session_core_tests vst_edit_core_tests session_stats_json_test capture_ring_consumer)
if(ANDROID)
    list(APPEND EAPO_SESSION_TARGETS eapoxt_session)
endif()
foreach(target ${EAPO_SESSION_TARGETS})
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wno-unknown-pragmas -ffp-contract=fast)
    if(ANDROID)
        target_link_directories(${target} PRIVATE
            "${CMAKE_SYSROOT}/usr/lib/aarch64-linux-android/${ANDROID_PLATFORM_LEVEL}")
        target_link_options(${target} PRIVATE -Wl,-z,max-page-size=16384 -Wl,--no-undefined -Wl,--as-needed)
        if(EAPO_HAS_TERMUX_RPATH_SWITCH)
            target_link_options(${target} PRIVATE -fno-termux-rpath)
        endif()
    endif()
endforeach()
