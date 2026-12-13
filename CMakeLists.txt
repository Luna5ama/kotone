cmake_minimum_required(VERSION 3.25)
project(Kotone VERSION 0.1.0 LANGUAGES C CXX)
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
   ENTRY_SOURCE "src/plugin.cpp" BUNDLE_IDENTIFIER "dev.luna5ama.kotone" BUNDLE_VERSION "0.1.0"
   COPY_AFTER_BUILD FALSE WINDOWS_FOLDER_VST3 FALSE PLUGIN_FORMATS CLAP VST3)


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
