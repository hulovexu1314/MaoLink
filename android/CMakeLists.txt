cmake_minimum_required(VERSION 3.25)
project(MaoLinkAndroid LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)

set(SHARED "${CMAKE_CURRENT_LIST_DIR}/../native")
set(EXPORT_DIR "${CMAKE_CURRENT_LIST_DIR}/../../native-export")
set(BUILD_TESTING OFF CACHE BOOL "Skip third-party test targets" FORCE)
foreach(flag YAML_CPP_BUILD_TOOLS YAML_CPP_BUILD_CONTRIB YAML_CPP_BUILD_TESTS YAML_CPP_INSTALL YAML_BUILD_SHARED_LIBS)
    set(${flag} OFF CACHE BOOL "" FORCE)
endforeach()
add_subdirectory("${EXPORT_DIR}/third_party/yaml-cpp-yaml-cpp-0.9.0" yaml-cpp EXCLUDE_FROM_ALL)
add_library(QtCore SHARED IMPORTED)
set_target_properties(QtCore PROPERTIES
    IMPORTED_LOCATION "${QT_MOBILE}/lib/libQt6Core_${ANDROID_ABI}.so"
    INTERFACE_INCLUDE_DIRECTORIES "${QT_MOBILE}/include;${QT_MOBILE}/include/QtCore;${QT_MOBILE}/mkspecs/android-clang")
add_library(maolink SHARED app/src/main/cpp/bridge.cpp app/src/main/cpp/process.cpp
    app/src/main/cpp/profile_crypto.cpp "${SHARED}/mm2.cpp"
    "${SHARED}/account_parser.cpp" "${SHARED}/box_import.cpp" "${SHARED}/routing.cpp"
    "${SHARED}/groups.cpp" "${SHARED}/node_dns.cpp" "${SHARED}/policy.cpp" "${EXPORT_DIR}/formats.cpp")
target_include_directories(maolink PRIVATE app/src/main/cpp "${SHARED}" "${EXPORT_DIR}" "${EXPORT_DIR}/third_party")
target_compile_definitions(maolink PRIVATE QT_NO_KEYWORDS QT_CORE_LIB QT_NO_DEBUG)
target_compile_options(maolink PRIVATE -Wall -Wextra -Os)
target_link_options(maolink PRIVATE -Wl,-z,max-page-size=16384 -Wl,--gc-sections -Wl,--exclude-libs,ALL)
target_link_libraries(maolink PRIVATE QtCore yaml-cpp::yaml-cpp)
