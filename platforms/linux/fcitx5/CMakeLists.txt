cmake_minimum_required(VERSION 3.20)
project(fcitx5-flowime VERSION 0.20.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(GNUInstallDirs)

find_package(Fcitx5Core REQUIRED)
find_package(SQLite3 REQUIRED)

get_filename_component(FLOWIME_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)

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

add_library(flowime_fcitx5_core STATIC ${FLOWIME_CORE_SOURCES})
set_target_properties(flowime_fcitx5_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(flowime_fcitx5_core PUBLIC "${FLOWIME_ROOT}/core/include")
target_link_libraries(flowime_fcitx5_core PUBLIC SQLite::SQLite3)

add_library(flowime MODULE src/flowime_fcitx5.cpp)
set_target_properties(flowime PROPERTIES PREFIX "")
target_include_directories(flowime PRIVATE "${FLOWIME_ROOT}/core/include")
target_link_libraries(flowime PRIVATE flowime_fcitx5_core Fcitx5::Core)

install(TARGETS flowime DESTINATION "${CMAKE_INSTALL_LIBDIR}/fcitx5")
install(FILES data/flowime-addon.conf RENAME flowime.conf DESTINATION "${CMAKE_INSTALL_DATADIR}/fcitx5/addon")
install(FILES data/flowime.conf DESTINATION "${CMAKE_INSTALL_DATADIR}/fcitx5/inputmethod")
