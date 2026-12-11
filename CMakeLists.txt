cmake_minimum_required(VERSION 3.28)
project(YDI_TTS VERSION 1.2.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(YDI_BUILD_APP "Build Saucer desktop app" ON)
option(YDI_BUILD_TESTING "Build unit/workflow tests" ON)

function(ydi_configure_target target)
    target_compile_features(${target} PRIVATE cxx_std_23)
    set_property(TARGET ${target} PROPERTY CXX_SCAN_FOR_MODULES OFF)
    if(MSVC)
        target_compile_options(${target} PRIVATE
            $<$<COMPILE_LANGUAGE:CXX>:/utf-8;/W4;/permissive-;/Zc:__cplusplus>)
    endif()
endfunction()

if(YDI_BUILD_APP)
    if(NOT WIN32 OR NOT MSVC OR NOT CMAKE_CXX_COMPILER_ARCHITECTURE_ID STREQUAL "x64"
       OR MSVC_VERSION LESS 1944)
        message(FATAL_ERROR "YDI_BUILD_APP requires Windows x64 and Visual Studio 2022 (MSVC 19.44 or newer)")
    endif()
    enable_language(RC)
    include(FetchContent)
    # Keep CPM downloads and the WebView2 package in the build tree.
    set(CPM_SOURCE_CACHE "${CMAKE_BINARY_DIR}/cpm" CACHE PATH "CPM source cache")
    if(CMAKE_VERSION VERSION_LESS 3.31)
        # Saucer 8.0.5 pins embed 1.1.1, whose script sets CMP0174 unconditionally.
        # We pass nonempty arguments, so the policy has no effect on our invocation.
        FetchContent_Declare(ydi_saucer_embed
            GIT_REPOSITORY https://github.com/saucer/embed.git
            GIT_TAG v1.1.1
            GIT_SHALLOW TRUE
        )
        FetchContent_GetProperties(ydi_saucer_embed)
        if(NOT ydi_saucer_embed_POPULATED)
            FetchContent_Populate(ydi_saucer_embed)
        endif()
        set(embed_script "${ydi_saucer_embed_SOURCE_DIR}/cmake/embed.cmake")
        file(READ "${embed_script}" embed_source)
        if(embed_source MATCHES "^cmake_policy")
            string(REPLACE "cmake_policy(SET CMP0174 NEW)"
                "if(POLICY CMP0174)\n    cmake_policy(SET CMP0174 NEW)\nendif()"
                embed_source "${embed_source}")
            file(WRITE "${embed_script}" "${embed_source}")
        endif()
        set(CPM_saucer-embed_SOURCE "${ydi_saucer_embed_SOURCE_DIR}")
    endif()
    FetchContent_Declare(saucer
        GIT_REPOSITORY https://github.com/saucer/saucer.git
        GIT_TAG v8.0.5
        GIT_SHALLOW TRUE
        SYSTEM
        EXCLUDE_FROM_ALL
    )
    FetchContent_MakeAvailable(saucer)
    include(cmake/PatchSaucerWebView2.cmake)
    ydi_patch_saucer_webview2("${saucer_SOURCE_DIR}/src/wv2.webview.impl.cpp")
endif()

add_subdirectory(src)
if(YDI_BUILD_TESTING)
    enable_testing()
    add_subdirectory(tests)
endif()
