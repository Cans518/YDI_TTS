add_library(ydi_core STATIC
    core/tts_protocol.cpp
    core/frame_log.cpp
    core/serial_transaction.cpp
    core/tts_controller.cpp
    core/preferences.cpp
)
target_include_directories(ydi_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(ydi_core PUBLIC cxx_std_23)
target_link_libraries(ydi_core PRIVATE glaze::glaze utf8cpp::utf8cpp)
if(WIN32)
    target_link_libraries(ydi_core PRIVATE WIL::WIL)
endif()
ydi_configure_target(ydi_core)

if(YDI_BUILD_TESTING)
    add_library(ydi_mock STATIC app/mock_transport.cpp)
    target_link_libraries(ydi_mock PUBLIC ydi_core)
    ydi_configure_target(ydi_mock)
endif()

if(YDI_BUILD_APP OR (WIN32 AND YDI_BUILD_TESTING))
    find_package(asio CONFIG REQUIRED)
    find_package(Threads REQUIRED)
    add_library(ydi_scheduler STATIC platform/asio_scheduler.cpp)
    target_link_libraries(ydi_scheduler PUBLIC ydi_core PRIVATE asio::asio Threads::Threads)
    target_compile_definitions(ydi_scheduler PRIVATE ASIO_STANDALONE)
    if(WIN32)
        target_compile_definitions(ydi_scheduler PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
    endif()
    ydi_configure_target(ydi_scheduler)
endif()

if(WIN32 AND (YDI_BUILD_APP OR YDI_BUILD_TESTING))
    add_library(ydi_win32 STATIC
        platform/win32_serial_port.cpp
        platform/win32_port_enumerator.cpp
        platform/win32_window_helper.cpp
        platform/external_url.cpp
    )
    target_link_libraries(ydi_win32 PUBLIC ydi_core ydi_scheduler PRIVATE
        asio::asio WIL::WIL utf8cpp::utf8cpp setupapi advapi32 dwmapi shell32 comctl32 ole32 uuid)
    target_compile_definitions(ydi_win32 PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_definitions(ydi_win32 PRIVATE ASIO_STANDALONE _WIN32_WINNT=0x0A00)
    ydi_configure_target(ydi_win32)
endif()

if(UNIX)
    find_package(Iconv REQUIRED)
    target_link_libraries(ydi_core PRIVATE Iconv::Iconv)
    if(YDI_BUILD_APP OR YDI_BUILD_TESTING)
        find_package(Threads REQUIRED)
        add_library(ydi_posix STATIC platform/posix_serial_port.cpp)
        target_link_libraries(ydi_posix PUBLIC ydi_core PRIVATE Threads::Threads)
        ydi_configure_target(ydi_posix)
    endif()
endif()
if(YDI_BUILD_APP)
    add_library(ydi_app OBJECT
        app/bridge_state.cpp
        app/saucer_host.cpp
    )
    if(WIN32)
        target_sources(ydi_app PRIVATE platform/win32_platform.cpp ../resources/app.rc)
        target_include_directories(ydi_app PRIVATE "${PROJECT_SOURCE_DIR}/resources")
        target_link_libraries(ydi_app PUBLIC ydi_win32 WIL::WIL)
    else()
        target_sources(ydi_app PRIVATE platform/external_url.cpp platform/posix_platform.cpp)
        target_link_libraries(ydi_app PRIVATE ydi_posix Threads::Threads)
        if(APPLE)
            target_sources(ydi_app PRIVATE platform/macos_platform.mm)
            set_property(TARGET ydi_app PROPERTY OBJCXX_STANDARD 23)
            set_property(TARGET ydi_app PROPERTY OBJCXX_STANDARD_REQUIRED ON)
            set_property(TARGET ydi_app PROPERTY OBJCXX_EXTENSIONS OFF)
            set_source_files_properties(platform/macos_platform.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
        else()
            find_package(X11 REQUIRED)
            target_sources(ydi_app PRIVATE platform/linux_platform.cpp)
            target_link_libraries(ydi_app PRIVATE PkgConfig::libadwaita PkgConfig::webkitgtk X11::X11)
        endif()
    endif()
    target_compile_definitions(ydi_app PUBLIC YDI_VERSION="${YDI_DISPLAY_VERSION}")
    file(GLOB_RECURSE ydi_assets CONFIGURE_DEPENDS "${ydi_frontend_dist}/*")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${ydi_assets})
    set(content_dir "${CMAKE_CURRENT_BINARY_DIR}/embedded/saucer/embedded/files")
    file(GLOB_RECURSE generated_files RELATIVE "${content_dir}" "${content_dir}/*.cpp" "${content_dir}/*.hpp")
    foreach(generated IN LISTS generated_files)
        string(REGEX REPLACE "\\.(cpp|hpp)$" "" asset "${generated}")
        if(NOT EXISTS "${ydi_frontend_dist}/${asset}")
            file(REMOVE "${content_dir}/${generated}")
        endif()
    endforeach()
    saucer_embed("${ydi_frontend_dist}" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/embedded")
    file(GLOB_RECURSE ydi_embedded_headers "${CMAKE_CURRENT_BINARY_DIR}/embedded/*.hpp")
    set_property(SOURCE app/saucer_host.cpp APPEND PROPERTY OBJECT_DEPENDS "${ydi_embedded_headers}")
    target_link_libraries(saucer_embedded PRIVATE saucer::saucer)
    ydi_configure_target(saucer_embedded)
    target_link_libraries(ydi_app PUBLIC ydi_core ydi_scheduler saucer::saucer saucer::embedded
        glaze::glaze cxxopts::cxxopts utf8cpp::utf8cpp)
    ydi_configure_target(ydi_app)

    add_executable(YDI_TTS WIN32 MACOSX_BUNDLE app/main.cpp)
    target_link_libraries(YDI_TTS PRIVATE ydi_app)
    ydi_configure_target(YDI_TTS)

    set(ydi_data .)
    if(APPLE)
        set_target_properties(YDI_TTS PROPERTIES MACOSX_BUNDLE_GUI_IDENTIFIER cn.ydich.tts
            MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
            MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}")
        set(ydi_data YDI_TTS.app/Contents/Resources)
    elseif(WIN32)
        set(webview2_loader "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin/WebView2Loader.dll")
        if(EXISTS "${webview2_loader}")
            install(FILES "${webview2_loader}" DESTINATION .)
        endif()
    endif()
    install(TARGETS YDI_TTS RUNTIME DESTINATION . BUNDLE DESTINATION .)
    install(FILES "${PROJECT_SOURCE_DIR}/LICENSE" DESTINATION "${ydi_data}")
    install(FILES
        "${PROJECT_SOURCE_DIR}/resources/licenses/THIRD_PARTY.md"
        "${PROJECT_SOURCE_DIR}/resources/licenses/remixicon-LICENSE.txt"
        DESTINATION "${ydi_data}/licenses")
    install(DIRECTORY "${ydi_frontend_dist}/licenses/" DESTINATION "${ydi_data}/licenses/frontend")
    include("${PROJECT_SOURCE_DIR}/cmake/InstallDependencyLicenses.cmake")
endif()
