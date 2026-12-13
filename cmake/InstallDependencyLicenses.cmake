set(vcpkg_target_share "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share")
set(vcpkg_host_share "${VCPKG_INSTALLED_DIR}/${ydi_host_triplet}/share")

# Static libraries and headers used by YDI_TTS or Saucer.
set(ydi_dependency_licenses saucer glaze utfcpp asio cxxopts coco curve-ereignis
    curve-lockpp curve-flagpp curve-rebind polo saucer-fill)
if(WIN32)
    list(APPEND ydi_dependency_licenses wil)
    install(FILES "${vcpkg_target_share}/webview2-sdk/copyright"
        DESTINATION "${ydi_data}/licenses/WebView2" RENAME LICENSE.txt)
    install(FILES "${vcpkg_target_share}/webview2-sdk/NOTICE.txt"
        DESTINATION "${ydi_data}/licenses/WebView2")
elseif(APPLE)
    list(APPEND ydi_dependency_licenses range-v3)
    install(FILES "${vcpkg_target_share}/saucer-fill/nontype-functional-LICENSE.txt"
        DESTINATION "${ydi_data}/licenses")
endif()
if(YDI_BUILD_TESTING)
    list(APPEND ydi_dependency_licenses doctest)
endif()
foreach(package IN LISTS ydi_dependency_licenses)
    install(FILES "${vcpkg_target_share}/${package}/copyright"
        DESTINATION "${ydi_data}/licenses" RENAME "${package}-LICENSE.txt")
endforeach()
install(FILES "${vcpkg_host_share}/saucer-embed/copyright"
    DESTINATION "${ydi_data}/licenses" RENAME saucer-embed-LICENSE.txt)
