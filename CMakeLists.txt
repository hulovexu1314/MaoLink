cmake_minimum_required(VERSION 3.25)
project(MaoLink VERSION 2.7.0 LANGUAGES CXX RC)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTORCC ON)
option(MAOLINK_STATIC "Build a single-file Windows executable with static Qt and CRT" OFF)
if(MAOLINK_STATIC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  set(YAML_MSVC_SHARED_RT OFF CACHE BOOL "" FORCE)
  list(APPEND CMAKE_PREFIX_PATH "${CMAKE_CURRENT_SOURCE_DIR}/build-native/qt-static/sdk")
  add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:/Gy;/Gw;/Os>")
  add_link_options(/OPT:REF /OPT:ICF /INCREMENTAL:NO)
else()
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
  set(YAML_MSVC_SHARED_RT ON CACHE BOOL "" FORCE)
  list(APPEND CMAKE_PREFIX_PATH "${CMAKE_CURRENT_SOURCE_DIR}/build-native/sdk")
endif()
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Widgets Svg Concurrent)
set(EXPORT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../native-export")
set(BUILD_TESTING OFF CACHE BOOL "Skip third-party test targets" FORCE)
foreach(flag YAML_CPP_BUILD_TOOLS YAML_CPP_BUILD_CONTRIB YAML_CPP_BUILD_TESTS YAML_CPP_INSTALL YAML_BUILD_SHARED_LIBS)
  set(${flag} OFF CACHE BOOL "" FORCE)
endforeach()
add_subdirectory("${EXPORT_DIR}/third_party/yaml-cpp-yaml-cpp-0.9.0" yaml-cpp EXCLUDE_FROM_ALL)
add_executable(MaoLinkService WIN32 native/service_mode_host.cpp "${EXPORT_DIR}/formats.cpp")
set_target_properties(MaoLinkService PROPERTIES OUTPUT_NAME MaoLinkSvc)
set_property(TARGET MaoLinkService PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
target_include_directories(MaoLinkService PRIVATE "${EXPORT_DIR}" "${EXPORT_DIR}/third_party")
target_compile_definitions(MaoLinkService PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN
    WINVER=0x0A00 _WIN32_WINNT=0x0A00)
target_compile_options(MaoLinkService PRIVATE /utf-8 /W4 /EHsc /permissive- /guard:cf /bigobj)
target_link_options(MaoLinkService PRIVATE /guard:cf /DYNAMICBASE /NXCOMPAT /HIGHENTROPYVA /DEPENDENTLOADFLAG:0x800)
target_link_libraries(MaoLinkService PRIVATE advapi32 bcrypt shell32 ole32 winhttp iphlpapi ws2_32 crypt32 fwpuclnt)
set(HOST_HEADER "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/generated/service_mode_digest.hpp")
add_custom_command(OUTPUT "${HOST_HEADER}"
  COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/generated"
  COMMAND ${CMAKE_COMMAND} "-DHOST=$<TARGET_FILE:MaoLinkService>" "-DOUTPUT=${HOST_HEADER}"
          -P "${CMAKE_CURRENT_SOURCE_DIR}/scripts/service-digest.cmake"
  DEPENDS MaoLinkService scripts/service-digest.cmake VERBATIM)
add_library(maomaoyun_provider OBJECT native/account_provider.cpp)
target_include_directories(maomaoyun_provider PRIVATE native "${EXPORT_DIR}" "${EXPORT_DIR}/third_party")
target_compile_definitions(maomaoyun_provider PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN
    WINVER=0x0A00 _WIN32_WINNT=0x0A00)
target_compile_options(maomaoyun_provider PRIVATE /utf-8 /permissive- /W4 /EHsc /guard:cf /bigobj)
add_library(desktop STATIC
    $<TARGET_OBJECTS:maomaoyun_provider> native/box_import.cpp
    "${HOST_HEADER}" native/service_mode.cpp native/subscriptions.cpp native/net_tools.cpp
    native/runtime.cpp native/advanced.cpp native/diagnostics.cpp
    native/account.cpp native/account_network.cpp native/account_parser.cpp
    "${EXPORT_DIR}/formats.cpp" native/engine.cpp native/platform.cpp native/groups.cpp native/routing.cpp
    native/services.cpp native/window.cpp native/widgets.cpp native/pages.cpp native/client.cpp
    native/mm2.cpp native/quota.cpp native/appearance.cpp native/connections.cpp native/node_dns.cpp
    native/settings.cpp native/tray.cpp native/traffic.cpp native/terminal.cpp native/policy.cpp
    native/policy_editor.cpp native/preferences.cpp native/flags.cpp native/glass.cpp
    native/startup.cpp native/session_options.cpp native/updates.cpp native/core_store.cpp native/core_download.cpp)
target_include_directories(desktop PUBLIC native "${EXPORT_DIR}" "${EXPORT_DIR}/third_party")
target_include_directories(desktop PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/generated")
target_compile_definitions(desktop PUBLIC UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN
    WINVER=0x0A00 _WIN32_WINNT=0x0A00 QT_NO_KEYWORDS)
target_compile_options(desktop PUBLIC "$<$<COMPILE_LANGUAGE:CXX>:/utf-8;/permissive-;/W4;/EHsc;/MP4;/guard:cf;/bigobj>")
target_link_options(desktop PUBLIC /guard:cf /DYNAMICBASE /NXCOMPAT /HIGHENTROPYVA)
target_link_libraries(desktop PUBLIC Qt6::Widgets Qt6::Svg Qt6::Concurrent yaml-cpp::yaml-cpp
    winhttp wininet crypt32 bcrypt ws2_32 iphlpapi shlwapi shell32 ole32 advapi32)
set(APP_SOURCES native/main.cpp native/desktop.rc native/dpi.manifest native/assets.qrc native/flags.qrc)
add_executable(MaoLink WIN32 ${APP_SOURCES})
add_dependencies(MaoLink MaoLinkService)
target_link_libraries(MaoLink PRIVATE desktop)
set(CORE_NAME "mihomo-windows-amd64-compatible-v1.19.35.exe")
set(CORE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/compat-upstream/${CORE_NAME}")
set(CONCORD_PATH "${CMAKE_CURRENT_SOURCE_DIR}/compat-upstream/concord-v0.1.1.3-x86_64-pc-windows-msvc.exe")
if(NOT EXISTS "${CONCORD_PATH}")
  message(FATAL_ERROR "Missing Concord. Run scripts/get-concord.ps1 first.")
endif()
file(SHA256 "${CONCORD_PATH}" CONCORD_SHA)
if(NOT CONCORD_SHA STREQUAL "f1f4bdc92fa0b06cf4cd639998fe8493a400c2288c431529c981d642d58d674b")
  message(FATAL_ERROR "Unexpected Concord executable")
endif()
file(SHA256 "${CORE_PATH}" CORE_SHA)
if(NOT CORE_SHA STREQUAL "c9fd94ddd922bbf0151d046f3b3db4f4be02da9f8bfc32cf288acde0cd507f27")
  message(FATAL_ERROR "Unexpected Mihomo executable")
endif()
# Keep pinned release names in the download cache only. Both distributions
# stage the same short image names, including for configuration checks.
function(core_commands out destination)
  set(${out}
    COMMAND ${CMAKE_COMMAND} -E make_directory "${destination}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CORE_PATH}" "${destination}/mihomo.exe"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CONCORD_PATH}" "${destination}/concord.exe"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/compat-upstream/geo/Country.mmdb"
            "${CMAKE_CURRENT_SOURCE_DIR}/compat-upstream/geo/geosite.dat" "${destination}/"
    PARENT_SCOPE)
endfunction()
if(MAOLINK_STATIC)
  include(scripts/standalone.cmake)
else()
core_commands(stage_cores "$<TARGET_FILE_DIR:MaoLink>/core")
# Explicit opt-in only. This test performs live public HTTPS checks using a
# temporary loopback core. It never ships with either Windows distribution.
add_executable(MaoLiveCheck EXCLUDE_FROM_ALL native/tests/live_check.cpp native/assets.qrc)
target_link_libraries(MaoLiveCheck PRIVATE desktop)
add_dependencies(MaoLiveCheck MaoLink)
add_custom_command(TARGET MaoLink POST_BUILD
  ${stage_cores}
  COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:MaoLink> "$<TARGET_FILE_DIR:MaoLink>"
  COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:MaoLink>/platforms"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:Qt6::QWindowsIntegrationPlugin>" "$<TARGET_FILE_DIR:MaoLink>/platforms/"
  COMMAND_EXPAND_LISTS VERBATIM)
endif()
