# Both editions use the same statically linked desktop library. Only the resource
# set and availability of the optional sing-box runtime differ.
get_target_property(qt_type Qt6::Core TYPE)
if(NOT qt_type STREQUAL "STATIC_LIBRARY")
  message(FATAL_ERROR "MAOLINK_STATIC requires a static Qt SDK. Use build-static-qt.ps1 and a fresh build directory.")
endif()
target_compile_definitions(desktop PUBLIC MAOLINK_STANDALONE)
target_compile_definitions(MaoLinkService PRIVATE MAOLINK_STANDALONE)
add_executable(EmbedNative scripts/embed-native.cpp)
target_compile_options(EmbedNative PRIVATE /utf-8 /EHsc /W4)
target_link_libraries(EmbedNative PRIVATE cabinet bcrypt)

set(geo "${CMAKE_CURRENT_SOURCE_DIR}/compat-upstream/geo")
file(SHA256 "${geo}/Country.mmdb" country_hash)
file(SHA256 "${geo}/geosite.dat" sites_hash)
if(NOT country_hash STREQUAL "875730720c3fb8523f9a868d11a94e08041f9bc4487cb80d2d207497b76a9294" OR
   NOT sites_hash STREQUAL "f29ef6fa36cf87a34a9892f87cc9b27e37d162a1afca024fdd746b8ca3277729")
  message(FATAL_ERROR "Unexpected geographic data")
endif()
set(notices "${CMAKE_CURRENT_SOURCE_DIR}/native/licenses")
set(licenses "${notices}/GPL-3.0.txt" "${notices}/LGPL-3.0.txt" "${notices}/Qt-NOTICE.txt"
             "${notices}/Qt-Attributions.txt" "${notices}/flag-icons.txt")
set(lucide "${CMAKE_CURRENT_SOURCE_DIR}/native/licenses/lucide.txt")
set(export_notice "${EXPORT_DIR}/licenses.txt")

function(embed_edition target edition)
  set(dir "${CMAKE_CURRENT_BINARY_DIR}/bundle-${edition}")
  set(stage "${dir}/stage")
  set(inputs "${CORE_PATH}" "${geo}/Country.mmdb" "${geo}/geosite.dat")
  if(edition STREQUAL "lite")
    set(options --lite)
    target_compile_definitions(${target} PRIVATE MAOLINK_LITE)
  else()
    list(APPEND inputs "${SING_PATH}")
    list(APPEND licenses "${notices}/sing-box.txt")
  endif()
  add_custom_command(OUTPUT "${dir}/standalone.rc" "${dir}/standalone_data.hpp"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${stage}/core" "${stage}/licenses"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:MaoLinkService>" "${stage}/"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${inputs} "${stage}/core/"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${licenses} "${stage}/licenses/"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${lucide}" "${stage}/licenses/lucide.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${export_notice}" "${stage}/licenses/native-export.txt"
    COMMAND EmbedNative "${stage}" "${dir}" ${options}
    DEPENDS EmbedNative MaoLinkService ${inputs} ${licenses} "${lucide}" "${export_notice}"
    VERBATIM)
  target_include_directories(${target} PRIVATE "${dir}")
  target_sources(${target} PRIVATE native/standalone.cpp "${dir}/standalone.rc" "${dir}/standalone_data.hpp")
  target_link_libraries(${target} PRIVATE cabinet)
  qt_import_plugins(${target} NO_DEFAULT INCLUDE Qt6::QWindowsIntegrationPlugin)
  set_target_properties(${target} PROPERTIES OUTPUT_NAME MaoLink
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${edition}")
endfunction()

add_executable(MaoLinkLite WIN32 ${APP_SOURCES})
target_link_libraries(MaoLinkLite PRIVATE desktop)
embed_edition(MaoLink full)
embed_edition(MaoLinkLite lite)
add_custom_target(Standalone DEPENDS MaoLink MaoLinkLite)
