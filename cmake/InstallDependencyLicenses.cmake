set(vcpkg_target_share "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share")
set(vcpkg_host_share "${VCPKG_INSTALLED_DIR}/${VCPKG_HOST_TRIPLET}/share")

# Static libraries and headers used by YDI_TTS or Saucer.
foreach(package IN ITEMS saucer glaze coco curve-ereignis curve-lockpp curve-flagpp curve-rebind polo saucer-fill)
    install(FILES "${vcpkg_target_share}/${package}/copyright"
        DESTINATION licenses RENAME "${package}-LICENSE.txt")
endforeach()
install(FILES "${vcpkg_host_share}/saucer-embed/copyright"
    DESTINATION licenses RENAME saucer-embed-LICENSE.txt)
install(FILES "${vcpkg_target_share}/webview2-sdk/copyright"
    DESTINATION licenses/WebView2 RENAME LICENSE.txt)
install(FILES "${vcpkg_target_share}/webview2-sdk/NOTICE.txt"
    DESTINATION licenses/WebView2)
