cmake_minimum_required(VERSION 3.22.1)
project(flowime_jni LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

get_filename_component(FLOWIME_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../../../../.." ABSOLUTE)

include(FetchContent)
FetchContent_Declare(
    sqlite3_amalgamation
    URL https://www.sqlite.org/2024/sqlite-amalgamation-3460100.zip
)
FetchContent_MakeAvailable(sqlite3_amalgamation)

add_library(sqlite3_android STATIC "${sqlite3_amalgamation_SOURCE_DIR}/sqlite3.c")
target_include_directories(sqlite3_android PUBLIC "${sqlite3_amalgamation_SOURCE_DIR}")

set(FLOWIME_CORE_SOURCES
    "${FLOWIME_ROOT}/core/src/pinyin.cpp"
    "${FLOWIME_ROOT}/core/src/context_router.cpp"
    "${FLOWIME_ROOT}/core/src/aux_code.cpp"
    "${FLOWIME_ROOT}/core/src/s2t.cpp"
    "${FLOWIME_ROOT}/core/src/lexicon.cpp"
    "${FLOWIME_ROOT}/core/src/user_db.cpp"
    "${FLOWIME_ROOT}/core/src/reranker.cpp"
    "${FLOWIME_ROOT}/core/src/sync.cpp"
    "${FLOWIME_ROOT}/core/src/decoder.cpp"
    "${FLOWIME_ROOT}/core/src/extensions.cpp"
    "${FLOWIME_ROOT}/core/src/engine.cpp"
    "${FLOWIME_ROOT}/core/src/flowime_c.cpp"
)

add_library(flowime_jni SHARED
    flowime_jni.cpp
    ${FLOWIME_CORE_SOURCES}
)

target_include_directories(flowime_jni PRIVATE
    "${FLOWIME_ROOT}/core/include"
)
target_link_libraries(flowime_jni PRIVATE
    sqlite3_android
    log
)
