cmake_minimum_required(VERSION 3.20)
project(FlowIME VERSION 2.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# SQLite3 dependency (use system SQLite3 on macOS/Linux, or FetchContent amalgamation on Windows)
find_package(SQLite3 QUIET)
if(NOT SQLite3_FOUND)
    include(FetchContent)
    FetchContent_Declare(
        sqlite3_amalgamation
        URL https://www.sqlite.org/2024/sqlite-amalgamation-3460100.zip
    )
    FetchContent_MakeAvailable(sqlite3_amalgamation)
    add_library(sqlite3_static STATIC "${sqlite3_amalgamation_SOURCE_DIR}/sqlite3.c")
    target_include_directories(sqlite3_static PUBLIC "${sqlite3_amalgamation_SOURCE_DIR}")
    target_compile_definitions(sqlite3_static PRIVATE
        SQLITE_OMIT_DEPRECATED
        SQLITE_OMIT_LOAD_EXTENSION
        SQLITE_OMIT_PROGRESS_CALLBACK
        SQLITE_OMIT_TCL_VARIABLE
        SQLITE_OMIT_UTF16
        SQLITE_OMIT_SHARED_CACHE
        SQLITE_DQS=0
    )
    set(FLOWIME_SQLITE_TARGET sqlite3_static)
else()
    set(FLOWIME_SQLITE_TARGET SQLite::SQLite3)
endif()

set(FLOWIME_CORE_SHARED_SOURCES
    core/src/pinyin.cpp
    core/src/context_router.cpp
    core/src/aux_code.cpp
    core/src/s2t.cpp
    core/src/lexicon.cpp
    core/src/user_db.cpp
    core/src/reranker.cpp
    core/src/sync.cpp
    core/src/decoder.cpp
    core/src/extensions.cpp
    core/src/engine.cpp
)

# Compile core C++20 translation units ONCE and reuse for both static and shared targets
add_library(flowime_core_objs OBJECT ${FLOWIME_CORE_SHARED_SOURCES})
set_target_properties(flowime_core_objs PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(flowime_core_objs PUBLIC core/include)
target_link_libraries(flowime_core_objs PRIVATE ${FLOWIME_SQLITE_TARGET})
if(MSVC)
    target_compile_options(flowime_core_objs PRIVATE /W3 /utf-8)
    target_compile_definitions(flowime_core_objs PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

# Static core library (for tools & tests)
add_library(flowime_core STATIC $<TARGET_OBJECTS:flowime_core_objs> core/src/flowime_c.cpp)
target_include_directories(flowime_core PUBLIC core/include)
target_link_libraries(flowime_core PUBLIC ${FLOWIME_SQLITE_TARGET})
if(MSVC)
    target_compile_options(flowime_core PRIVATE /W3 /utf-8)
    target_compile_definitions(flowime_core PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

# Shared C-ABI DLL (for Windows TSF & Settings GUI)
add_library(flowime SHARED $<TARGET_OBJECTS:flowime_core_objs> core/src/flowime_c.cpp)
target_include_directories(flowime PUBLIC core/include)
target_link_libraries(flowime PRIVATE ${FLOWIME_SQLITE_TARGET})
target_compile_definitions(flowime PRIVATE FLOWIME_BUILD_DLL)
if(MSVC)
    target_compile_options(flowime PRIVATE /W3 /utf-8)
    target_compile_definitions(flowime PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_link_options(flowime PRIVATE $<$<CONFIG:Release>:/OPT:REF /OPT:ICF>)
endif()

# Lexicon & 3-gram ARPA compiler CLI
add_executable(dict_compiler core/tools/dict_compiler.cpp)
target_link_libraries(dict_compiler PRIVATE flowime_core)
if(MSVC)
    target_compile_options(dict_compiler PRIVATE /W3 /utf-8)
    target_link_options(dict_compiler PRIVATE $<$<CONFIG:Release>:/OPT:REF /OPT:ICF>)
endif()

# Core unit tests & latency benchmark
add_executable(test_core core/tests/test_core.cpp)
target_link_libraries(test_core PRIVATE flowime_core)
if(MSVC)
    target_compile_options(test_core PRIVATE /W3 /utf-8)
endif()

# 1,114-case mega accuracy & warm-DB stress benchmark
add_executable(bench_mega_stress core/tests/bench_mega_stress.cpp)
target_link_libraries(bench_mega_stress PRIVATE flowime_core)
if(MSVC)
    target_compile_options(bench_mega_stress PRIVATE /W3 /utf-8)
endif()

include(CTest)
if(BUILD_TESTING)
    add_test(NAME flowime_core COMMAND test_core
        "${CMAKE_CURRENT_BINARY_DIR}/data" "${CMAKE_CURRENT_SOURCE_DIR}/data/sample_import_tech.txt")
endif()

# Windows native platform targets: TSF COM IME DLL + Modern WebView2 Settings & Playground App
if(WIN32)
    option(FLOWIME_BUILD_WIN_SETTINGS "Build Windows WebView2 Settings App" ON)

    add_library(FlowIMETSF SHARED
        platforms/windows/tsf/FlowIMETSF.cpp
        platforms/windows/tsf/FlowIMETSF.def
    )
    target_include_directories(FlowIMETSF PRIVATE core/include platforms/windows/common)
    target_compile_definitions(FlowIMETSF PRIVATE FLOWIME_USE_DLL UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
    target_link_libraries(FlowIMETSF PRIVATE flowime ole32 oleaut32 uuid user32 gdi32 d2d1 dwrite dwmapi advapi32 shell32 winhttp)
    if(MSVC)
        target_compile_options(FlowIMETSF PRIVATE /W3 /utf-8)
        target_link_options(FlowIMETSF PRIVATE $<$<CONFIG:Release>:/OPT:REF /OPT:ICF>)
    endif()

    if(FLOWIME_BUILD_WIN_SETTINGS)
        include(FetchContent)
        FetchContent_Declare(
            webview2_sdk
            URL https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/1.0.4370.26/microsoft.web.webview2.1.0.4370.26.nupkg
            DOWNLOAD_NAME webview2_sdk.zip
            DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        )
        FetchContent_MakeAvailable(webview2_sdk)

        if(CMAKE_SIZEOF_VOID_P EQUAL 4)
            set(FLOWIME_WV2_ARCH "x86")
        else()
            set(FLOWIME_WV2_ARCH "x64")
        endif()

        set(FLOWIME_WIN_UI_HTML "${CMAKE_CURRENT_SOURCE_DIR}/platforms/windows/settings/settings_ui.html")
        set(FLOWIME_WIN_UI_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
        set(FLOWIME_WIN_UI_HPP "${FLOWIME_WIN_UI_GEN_DIR}/settings_ui_embed.hpp")
        add_custom_command(
            OUTPUT "${FLOWIME_WIN_UI_HPP}"
            COMMAND ${CMAKE_COMMAND}
                "-DINPUT_HTML=${FLOWIME_WIN_UI_HTML}"
                "-DOUTPUT_DIR=${FLOWIME_WIN_UI_GEN_DIR}"
                "-DOUTPUT_HPP=${FLOWIME_WIN_UI_HPP}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/platforms/windows/settings/embed_html.cmake"
            DEPENDS "${FLOWIME_WIN_UI_HTML}" "${CMAKE_CURRENT_SOURCE_DIR}/platforms/windows/settings/embed_html.cmake"
            COMMENT "Embedding Windows Settings HTML UI"
        )

        add_executable(FlowIMESettings WIN32
            platforms/windows/settings/FlowIMESettingsWin.cpp
            platforms/windows/resources/FlowIME.rc
            "${FLOWIME_WIN_UI_HPP}"
        )
        target_include_directories(FlowIMESettings PRIVATE
            core/include
            platforms/windows/common
            "${FLOWIME_WIN_UI_GEN_DIR}"
            "${webview2_sdk_SOURCE_DIR}/build/native/include"
        )
        target_compile_definitions(FlowIMESettings PRIVATE FLOWIME_USE_DLL UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
        target_link_libraries(FlowIMESettings PRIVATE
            flowime
            "${webview2_sdk_SOURCE_DIR}/build/native/${FLOWIME_WV2_ARCH}/WebView2LoaderStatic.lib"
            user32 gdi32 dwmapi comdlg32 comctl32 shell32 shlwapi ole32 uuid advapi32 version winhttp
        )
        if(MSVC)
            target_compile_options(FlowIMESettings PRIVATE /W3 /utf-8)
            target_link_options(FlowIMESettings PRIVATE $<$<CONFIG:Release>:/OPT:REF /OPT:ICF>)
        endif()
    endif()
endif()
