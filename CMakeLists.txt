cmake_minimum_required(VERSION 3.28)
project(YDI_TTS VERSION 1.2.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(YDI_BUILD_APP "Build Saucer desktop app" OFF)
option(YDI_BUILD_TESTING "Build unit/workflow tests" ON)

if(MSVC)
    add_compile_options(/utf-8 /W4 /permissive- /Zc:__cplusplus)
endif()

add_subdirectory(src)
if(YDI_BUILD_TESTING)
    enable_testing()
    add_subdirectory(tests)
endif()
