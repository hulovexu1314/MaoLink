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
             "${notices}/Qt-Attributions.txt" "${notices}/flag-icons.txt" "${notices}/Concord.txt"
             "${notices}/Wintun.txt")
set(lucide "${CMAKE_CURRENT_SOURCE_DIR}/native/licenses/lucide.txt")
set(project_license "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
set(export_notice "${EXPORT_DIR}/licenses.txt")

set(dir "${CMAKE_CURRENT_BINARY_DIR}/bundle-cores")
set(stage "${dir}/stage")
set(inputs "${CORE_PATH}" "${CONCORD_PATH}" "${geo}/Country.mmdb" "${geo}/geosite.dat")
add_custom_command(OUTPUT "${dir}/standalone.rc" "${dir}/standalone_data.hpp"
  COMMAND ${CMAKE_COMMAND} -E make_directory "${stage}/core" "${stage}/licenses"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:MaoLinkService>" "${stage}/"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${inputs} "${stage}/core/"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${project_license}" "${stage}/licenses/MaoLink.txt"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${licenses} "${stage}/licenses/"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${lucide}" "${stage}/licenses/lucide.txt"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${export_notice}" "${stage}/licenses/native-export.txt"
  COMMAND EmbedNative "${stage}" "${dir}"
  DEPENDS EmbedNative MaoLinkService ${inputs} "${project_license}" ${licenses} "${lucide}" "${export_notice}"
  VERBATIM)
target_include_directories(MaoLink PRIVATE "${dir}")
target_sources(MaoLink PRIVATE native/standalone.cpp "${dir}/standalone.rc" "${dir}/standalone_data.hpp")
target_link_libraries(MaoLink PRIVATE cabinet)
qt_import_plugins(MaoLink NO_DEFAULT INCLUDE Qt6::QWindowsIntegrationPlugin)
set_target_properties(MaoLink PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/standalone")
add_custom_target(Standalone DEPENDS MaoLink)
