cmake_minimum_required(VERSION 3.25)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS src/Version.h)
file(STRINGS src/Version.h version_line REGEX "^#define KOTONE_VERSION ")
string(REGEX MATCH "[0-9]+[.][0-9]+[.][0-9]+" version "${version_line}")
project(Kotone VERSION ${version} LANGUAGES C CXX RC)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_CXX_STANDARD 20)
set(CLAP_SDK_ROOT "${SDKS}/clap" CACHE PATH "")
set(VST3_SDK_ROOT "${SDKS}/vst3" CACHE PATH "")
set(CLAP_WRAPPER_COPY_AFTER_BUILD OFF CACHE BOOL "")
set(CLAP_WRAPPER_BUILD_VST3 ON CACHE BOOL "")
set_source_files_properties(src/plugin.cpp tests/check.cpp PROPERTIES COMPILE_OPTIONS "/utf-8;/Zc:char8_t")
add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX)
add_subdirectory("${SDKS}/wrapper" wrapper)
add_library(voice INTERFACE)
target_include_directories(voice INTERFACE "${SDKS}/clap/include")
make_clapfirst_plugins(TARGET_NAME Kotone IMPL_TARGET voice OUTPUT_NAME "Kotone"
   ENTRY_SOURCE "src/plugin.cpp" BUNDLE_IDENTIFIER "dev.luna5ama.kotone" BUNDLE_VERSION "${PROJECT_VERSION}"
   COPY_AFTER_BUILD FALSE WINDOWS_FOLDER_VST3 FALSE PLUGIN_FORMATS CLAP VST3)
include(cmake/HostMenu.cmake)
configure_file(src/version.rc.in version.rc @ONLY)
target_sources(Kotone_vst3 PRIVATE "${CMAKE_BINARY_DIR}/version.rc")


set(JSON_HEADER "${CMAKE_BINARY_DIR}/json.hpp")
if(NOT EXISTS "${JSON_HEADER}")
  file(DOWNLOAD https://raw.githubusercontent.com/nlohmann/json/v3.12.0/single_include/nlohmann/json.hpp "${JSON_HEADER}" TLS_VERIFY ON EXPECTED_HASH SHA256=aaf127c04cb31c406e5b04a63f1ae89369fccde6d8fa7cdda1ed4f32dfc5de63)
endif()
target_include_directories(voice INTERFACE "${CMAKE_BINARY_DIR}")
add_executable(check tests/check.cpp)
target_link_libraries(check PRIVATE voice)
target_compile_options(check PRIVATE /UNDEBUG)

# Keep Wasm support in the plug-in binary, including when LLVM-C.dll is absent.
set(WASMTIME_NAME wasmtime-v48.0.11-x86_64-windows-c-api)
set(WASMTIME_ROOT "${CMAKE_BINARY_DIR}/${WASMTIME_NAME}" CACHE PATH "Wasmtime C API SDK")
if(NOT EXISTS "${WASMTIME_ROOT}/lib/wasmtime.lib")
  if(NOT WASMTIME_ROOT STREQUAL "${CMAKE_BINARY_DIR}/${WASMTIME_NAME}")
    message(FATAL_ERROR "Missing Wasmtime C API in WASMTIME_ROOT")
  endif()
  file(DOWNLOAD "https://github.com/bytecodealliance/wasmtime/releases/download/v48.0.11/${WASMTIME_NAME}.zip"
       "${CMAKE_BINARY_DIR}/wasmtime.zip" TLS_VERIFY ON
       EXPECTED_HASH SHA256=ac85fed2dc7cfed8daab447afc436968e1ac18028a03ae39fd4d33ebd4c4c06d)
  file(ARCHIVE_EXTRACT INPUT "${CMAKE_BINARY_DIR}/wasmtime.zip" DESTINATION "${CMAKE_BINARY_DIR}")
endif()
target_include_directories(voice SYSTEM INTERFACE "${WASMTIME_ROOT}/include")
target_compile_definitions(voice INTERFACE WASM_API_EXTERN= WASI_API_EXTERN=)
target_link_libraries(voice INTERFACE "${WASMTIME_ROOT}/lib/wasmtime.lib"
    ws2_32 advapi32 userenv ntdll shell32 ole32 bcrypt)

# WebView2 shows the panel. The newest API used needs Runtime 131, which Edge
# updates by itself on Windows 10 and 11.
set(WEBVIEW2_VERSION 1.0.2903.40)
set(WEBVIEW2_ROOT "${CMAKE_BINARY_DIR}/webview2-${WEBVIEW2_VERSION}")
if(NOT EXISTS "${WEBVIEW2_ROOT}/build/native/x64/WebView2LoaderStatic.lib")
  file(DOWNLOAD "https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/${WEBVIEW2_VERSION}/microsoft.web.webview2.${WEBVIEW2_VERSION}.nupkg"
       "${CMAKE_BINARY_DIR}/webview2.zip" TLS_VERIFY ON
       EXPECTED_HASH SHA256=ef128016dd1e51c59178c827ed5b8aa3322c57afa8675d930f8109505542ad74)
  file(ARCHIVE_EXTRACT INPUT "${CMAKE_BINARY_DIR}/webview2.zip" DESTINATION "${WEBVIEW2_ROOT}")
endif()
target_include_directories(voice SYSTEM INTERFACE "${WEBVIEW2_ROOT}/build/native/include")
target_link_libraries(voice INTERFACE "${WEBVIEW2_ROOT}/build/native/x64/WebView2LoaderStatic.lib")

# Bundle the panel page and embed it as a resource.
find_program(NODE node REQUIRED)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/arp_defs.inc"
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/arp.py" "${CMAKE_BINARY_DIR}/arp_defs.inc"
  DEPENDS tools/arp.py VERBATIM)
set(EDITOR "${CMAKE_SOURCE_DIR}/src/editor")
# Two build trees can be bundling the editor at once. npm ci replaces
# node_modules, so keep the dependency tree private to the build directory.
set(EDITOR_WORK "${CMAKE_BINARY_DIR}/panel")
configure_file("${EDITOR}/package.json" "${EDITOR_WORK}/package.json" COPYONLY)
configure_file("${EDITOR}/package-lock.json" "${EDITOR_WORK}/package-lock.json" COPYONLY)
file(GLOB EDITOR_SOURCES CONFIGURE_DEPENDS
     "${EDITOR}/*.jsx" "${EDITOR}/*.js" "${EDITOR}/*.css" "${EDITOR}/bundle.mjs")
add_custom_command(OUTPUT "${EDITOR_WORK}/node_modules/.package-lock.json"
  COMMAND cmd /c npm ci --no-audit --no-fund
  WORKING_DIRECTORY "${EDITOR_WORK}"
  DEPENDS "${EDITOR_WORK}/package.json" "${EDITOR_WORK}/package-lock.json" VERBATIM)
add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/editor.html"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${EDITOR_SOURCES} "${EDITOR_WORK}"
  COMMAND "${NODE}" bundle.mjs "${CMAKE_BINARY_DIR}/editor.html"
  WORKING_DIRECTORY "${EDITOR_WORK}" VERBATIM
  DEPENDS "${EDITOR_WORK}/node_modules/.package-lock.json" ${EDITOR_SOURCES})
add_custom_target(editor DEPENDS "${CMAKE_BINARY_DIR}/arp_defs.inc" "${CMAKE_BINARY_DIR}/editor.html")
file(CONFIGURE OUTPUT editor.rc CONTENT "EDITOR RCDATA \"editor.html\"\n")
foreach(target Kotone_vst3 Kotone_clap check)
  if(TARGET ${target})
    add_dependencies(${target} editor)
    target_sources(${target} PRIVATE "${CMAKE_BINARY_DIR}/editor.rc")
  endif()
endforeach()

# Static ZIP reader/writer for instrument packages and single-preset exports.
set(MINIZ_DIR "${CMAKE_BINARY_DIR}/miniz-3.1.0")
if(NOT EXISTS "${MINIZ_DIR}/miniz.c")
  file(DOWNLOAD https://codeload.github.com/richgel999/miniz/zip/refs/tags/3.1.0
       "${CMAKE_BINARY_DIR}/miniz-3.1.0.zip" TLS_VERIFY ON
       EXPECTED_HASH SHA256=89ce8fc6012b1f48407bb1422dd75701bb639e00fc235090cd8b47283fe6197b)
  file(ARCHIVE_EXTRACT INPUT "${CMAKE_BINARY_DIR}/miniz-3.1.0.zip" DESTINATION "${CMAKE_BINARY_DIR}")
endif()
file(CONFIGURE OUTPUT "${MINIZ_DIR}/miniz_export.h" CONTENT "#define MINIZ_EXPORT\n")
add_library(kotone_zip STATIC "${MINIZ_DIR}/miniz.c" "${MINIZ_DIR}/miniz_zip.c"
    "${MINIZ_DIR}/miniz_tinfl.c" "${MINIZ_DIR}/miniz_tdef.c")
target_include_directories(kotone_zip SYSTEM PUBLIC "${MINIZ_DIR}")
target_compile_definitions(kotone_zip PUBLIC MINIZ_NO_ZLIB_COMPATIBLE_NAMES)
target_link_libraries(voice INTERFACE kotone_zip)
