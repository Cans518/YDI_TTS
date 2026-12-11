add_library(ydi_core STATIC
    core/tts_protocol.cpp
    core/frame_log.cpp
    core/serial_transaction.cpp
    core/tts_controller.cpp
    core/preferences.cpp
)
target_include_directories(ydi_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(ydi_core PUBLIC cxx_std_23)
ydi_configure_target(ydi_core)

if(WIN32 AND (YDI_BUILD_APP OR YDI_BUILD_TESTING))
    add_library(ydi_win32 STATIC
        platform/win32_serial_port.cpp
        platform/win32_port_enumerator.cpp
        platform/win32_scheduler.cpp
        platform/win32_window_helper.cpp
    )
    target_link_libraries(ydi_win32 PUBLIC ydi_core PRIVATE setupapi advapi32 dwmapi shell32 comctl32 ole32 uuid)
    target_compile_definitions(ydi_win32 PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
    ydi_configure_target(ydi_win32)
endif()

if(YDI_BUILD_APP)
    add_executable(YDI_TTS WIN32
        app/main.cpp
        app/bridge_state.cpp
        app/saucer_host.cpp
        ../resources/app.rc
    )
    target_include_directories(YDI_TTS PRIVATE "${PROJECT_SOURCE_DIR}/resources")
    # Saucer's public native() header includes WebView2.h from its private NuGet target.
    get_target_property(saucer_build_dir saucer BINARY_DIR)
    set(webview2_sdk "${saucer_build_dir}/nuget/packages/Microsoft.Web.WebView2.${saucer_webview2_version}")
    target_include_directories(YDI_TTS SYSTEM PRIVATE
        "${webview2_sdk}/build/native/include")
    target_compile_definitions(YDI_TTS PRIVATE YDI_VERSION="${PROJECT_VERSION}")
    file(GLOB_RECURSE ydi_assets CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/assets/*")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${ydi_assets})
    saucer_embed("${PROJECT_SOURCE_DIR}/assets"
        DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/embedded")
    file(GLOB_RECURSE ydi_embedded_headers "${CMAKE_CURRENT_BINARY_DIR}/embedded/*.hpp")
    set_property(SOURCE app/saucer_host.cpp APPEND PROPERTY OBJECT_DEPENDS "${ydi_embedded_headers}")
    target_link_libraries(saucer_embedded PRIVATE saucer::saucer)
    target_link_libraries(YDI_TTS PRIVATE ydi_win32 saucer::saucer saucer::embedded shlwapi)
    ydi_configure_target(YDI_TTS)

    install(TARGETS YDI_TTS RUNTIME DESTINATION .)
    install(FILES "${PROJECT_SOURCE_DIR}/LICENSE" DESTINATION .)
    install(FILES
        "${PROJECT_SOURCE_DIR}/resources/licenses/THIRD_PARTY.md"
        "${PROJECT_SOURCE_DIR}/resources/licenses/font-OFL.txt"
        "${PROJECT_SOURCE_DIR}/resources/licenses/remixicon-LICENSE.txt"
        DESTINATION licenses)
    get_target_property(saucer_source_dir saucer SOURCE_DIR)
    install(FILES "${saucer_source_dir}/LICENSE" DESTINATION licenses RENAME saucer-LICENSE.txt)
    foreach(dependency IN ITEMS glaze lockpp flagpp rebind ereignis polo saucer-fill saucer-embed coco)
        set(license_file LICENSE)
        if(dependency STREQUAL "coco")
            set(license_file LICENSE.md)
        endif()
        install(FILES "${CPM_PACKAGE_${dependency}_SOURCE_DIR}/${license_file}"
            DESTINATION licenses RENAME "${dependency}-LICENSE.txt")
    endforeach()
    install(FILES "${webview2_sdk}/LICENSE.txt" "${webview2_sdk}/NOTICE.txt" DESTINATION licenses/WebView2)
endif()
