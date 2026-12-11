cmake_minimum_required(VERSION 3.28)
option(YDI_BUILD_APP "Build Saucer desktop app" ON)
option(YDI_BUILD_TESTING "Build unit/workflow tests" ON)

if(CMAKE_HOST_WIN32)
    set(VCPKG_HOST_TRIPLET x64-windows CACHE STRING "vcpkg host triplet")
    set(VCPKG_TARGET_TRIPLET x64-windows-static-md CACHE STRING "vcpkg target triplet")
endif()
set(VCPKG_MANIFEST_NO_DEFAULT_FEATURES ON)
if(YDI_BUILD_APP)
    list(APPEND VCPKG_MANIFEST_FEATURES app)
endif()
if(CMAKE_HOST_WIN32)
    list(APPEND VCPKG_MANIFEST_FEATURES platform)
endif()
if(YDI_BUILD_TESTING)
    list(APPEND VCPKG_MANIFEST_FEATURES tests)
endif()
# Keep vcpkg's writable directories under the project build directory.
list(APPEND VCPKG_INSTALL_OPTIONS
    "--downloads-root=${CMAKE_BINARY_DIR}/vcpkg-cache/downloads"
    "--x-buildtrees-root=${CMAKE_BINARY_DIR}/vcpkg-cache/buildtrees"
    "--x-packages-root=${CMAKE_BINARY_DIR}/vcpkg-cache/packages")
list(REMOVE_DUPLICATES VCPKG_INSTALL_OPTIONS)

if(VCPKG_TARGET_TRIPLET STREQUAL "x64-windows-static")
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

project(YDI_TTS VERSION 1.2.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

function(ydi_configure_target target)
    target_compile_features(${target} PRIVATE cxx_std_23)
    set_property(TARGET ${target} PROPERTY CXX_SCAN_FOR_MODULES OFF)
    if(MSVC)
        target_compile_options(${target} PRIVATE
            $<$<COMPILE_LANGUAGE:CXX>:/utf-8;/W4;/permissive-;/Zc:__cplusplus>)
    endif()
endfunction()

find_package(glaze CONFIG REQUIRED)
find_package(utf8cpp CONFIG REQUIRED)
if(WIN32)
    find_package(wil CONFIG REQUIRED)
endif()

if(YDI_BUILD_APP)
    if(NOT WIN32 OR NOT MSVC OR NOT CMAKE_CXX_COMPILER_ARCHITECTURE_ID STREQUAL "x64"
       OR MSVC_VERSION LESS 1944)
        message(FATAL_ERROR "YDI_BUILD_APP requires Windows x64 and Visual Studio 2022 (MSVC 19.44 or newer)")
    endif()
    enable_language(RC)
    find_package(saucer 8.0.5 EXACT CONFIG REQUIRED)
    find_package(cxxopts CONFIG REQUIRED)
    find_package(saucer-embed CONFIG REQUIRED
        PATHS "${VCPKG_INSTALLED_DIR}/${VCPKG_HOST_TRIPLET}/share/saucer-embed"
        NO_DEFAULT_PATH)
endif()

add_subdirectory(src)
if(YDI_BUILD_TESTING)
    enable_testing()
    add_subdirectory(tests)
endif()
