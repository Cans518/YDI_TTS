vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO Curve/ereignis
    REF "v${VERSION}"
    SHA512 f6a00270d02533aab41b3bddee0d7af8fc46e2f17bf832f7aa293a175631c4ed1ec92a345f7175d0785c90966d10bb0a4f8fba059e2d25eff2fdb357b8d64201
)

file(INSTALL "${SOURCE_PATH}/include/" DESTINATION "${CURRENT_PACKAGES_DIR}/include")
file(INSTALL "${CURRENT_PORT_DIR}/curve-ereignis-config.cmake" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}")
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE")
