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
    set(FLOWIME_SQLITE_TARGET sqlite3_static)
else()
    set(FLOWIME_SQLITE_TARGET SQLite::SQLite3)
endif()

set(FLOWIME_CORE_SOURCES
    core/src/pinyin.cpp
    core/src/aux_code.cpp
    core/src/s2t.cpp
    core/src/lexicon.cpp
    core/src/user_db.cpp
    core/src/reranker.cpp
    core/src/sync.cpp
    core/src/decoder.cpp
    core/src/extensions.cpp
    core/src/engine.cpp
    core/src/flowime_c.cpp
)

# Static core library (for tools & tests)
add_library(flowime_core STATIC ${FLOWIME_CORE_SOURCES})
target_include_directories(flowime_core PUBLIC core/include)
target_link_libraries(flowime_core PUBLIC ${FLOWIME_SQLITE_TARGET})
if(MSVC)
    target_compile_options(flowime_core PRIVATE /W3 /utf-8 /O2)
    target_compile_definitions(flowime_core PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

# Shared C-ABI DLL (for Windows TSF & Settings GUI)
add_library(flowime SHARED ${FLOWIME_CORE_SOURCES})
target_include_directories(flowime PUBLIC core/include)
target_link_libraries(flowime PRIVATE ${FLOWIME_SQLITE_TARGET})
target_compile_definitions(flowime PRIVATE FLOWIME_BUILD_DLL)
if(MSVC)
    target_compile_options(flowime PRIVATE /W3 /utf-8 /O2)
    target_compile_definitions(flowime PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

# Lexicon & 3-gram ARPA compiler CLI
add_executable(dict_compiler core/tools/dict_compiler.cpp)
target_link_libraries(dict_compiler PRIVATE flowime_core)
if(MSVC)
    target_compile_options(dict_compiler PRIVATE /W3 /utf-8 /O2)
endif()

# Core unit tests & latency benchmark
add_executable(test_core core/tests/test_core.cpp)
target_link_libraries(test_core PRIVATE flowime_core)
if(MSVC)
    target_compile_options(test_core PRIVATE /W3 /utf-8 /O2)
endif()

# Windows native platform targets: TSF COM IME DLL + Native Settings & Live Playground App
if(WIN32)
    add_library(FlowIMETSF SHARED
        platforms/windows/tsf/FlowIMETSF.cpp
        platforms/windows/tsf/FlowIMETSF.def
    )
    target_include_directories(FlowIMETSF PRIVATE core/include)
    target_compile_definitions(FlowIMETSF PRIVATE FLOWIME_USE_DLL UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
    target_link_libraries(FlowIMETSF PRIVATE flowime ole32 oleaut32 uuid user32 gdi32 gdiplus dwmapi advapi32)
    if(MSVC)
        target_compile_options(FlowIMETSF PRIVATE /W3 /utf-8 /O2)
    endif()

    add_executable(FlowIMESettings WIN32
        platforms/windows/settings/FlowIMESettingsWin.cpp
    )
    target_include_directories(FlowIMESettings PRIVATE core/include)
    target_compile_definitions(FlowIMESettings PRIVATE FLOWIME_USE_DLL UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
    target_link_libraries(FlowIMESettings PRIVATE flowime user32 gdi32 dwmapi comdlg32 comctl32 shell32 shlwapi ole32)
    if(MSVC)
        target_compile_options(FlowIMESettings PRIVATE /W3 /utf-8 /O2)
    endif()
endif()
