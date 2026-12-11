set(vcpkg_target_share "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share")
set(vcpkg_host_share "${VCPKG_INSTALLED_DIR}/${VCPKG_HOST_TRIPLET}/share")

# Static libraries and headers used by YDI_TTS or Saucer.
foreach(package IN ITEMS saucer glaze utfcpp asio cxxopts wil coco curve-ereignis curve-lockpp curve-flagpp curve-rebind polo saucer-fill)
    install(FILES "${vcpkg_target_share}/${package}/copyright"
        DESTINATION licenses RENAME "${package}-LICENSE.txt")
endforeach()
if(YDI_BUILD_TESTING)
    install(FILES "${vcpkg_target_share}/doctest/copyright"
        DESTINATION licenses RENAME doctest-LICENSE.txt)
endif()
install(FILES "${vcpkg_host_share}/saucer-embed/copyright"
    DESTINATION licenses RENAME saucer-embed-LICENSE.txt)
install(FILES "${vcpkg_target_share}/webview2-sdk/copyright"
    DESTINATION licenses/WebView2 RENAME LICENSE.txt)
install(FILES "${vcpkg_target_share}/webview2-sdk/NOTICE.txt"
    DESTINATION licenses/WebView2)
