vcpkg_check_linkage(ONLY_STATIC_LIBRARY)

vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO saucer/saucer
    REF "v${VERSION}"
    SHA512 3ef7bb840747024f04d095140dbf4a832578ecd3686c7dec2dd154d68821da9e61e1e80456f70ae9c53330dce469432efa83e05be3fec49cc5b1b1d79d8513d0
    PATCHES
        use-vcpkg-packages.patch
        webview2-creation-errors.patch
        cocoa-borderless-and-quit.patch
)

configure_file("${CURRENT_PORT_DIR}/saucer-config.cmake.in"
               "${SOURCE_PATH}/template/saucer-config.cmake.in" COPYONLY)
set(options -Dsaucer_backend=Default -Dsaucer_serializer=Glaze -Dsaucer_no_compiler_version_check=ON)
if(VCPKG_TARGET_IS_OSX)
    list(APPEND options -DCMAKE_OBJCXX_STANDARD=23)
endif()
vcpkg_cmake_configure(SOURCE_PATH "${SOURCE_PATH}" OPTIONS ${options})
vcpkg_cmake_install()
vcpkg_cmake_config_fixup()
file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include")
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE")
