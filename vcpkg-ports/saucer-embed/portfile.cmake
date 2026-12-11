set(VCPKG_POLICY_EMPTY_INCLUDE_FOLDER enabled)

vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO saucer/embed
    REF "v${VERSION}"
    SHA512 3a476afb3849321639e5076d71f967be047dfdf3fd1a878d321523b781e18da91a65b015397893fa54a42c4fdf172aa8fd4594d0b007e56a3590a6430c918667
    PATCHES
        installed-embed.patch
)

file(INSTALL "${SOURCE_PATH}/cmake/embed.cmake" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}/cmake")
file(INSTALL "${SOURCE_PATH}/data" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}")
file(WRITE "${CURRENT_PACKAGES_DIR}/share/${PORT}/saucer-embed-config.cmake"
    [=[include("${CMAKE_CURRENT_LIST_DIR}/cmake/embed.cmake")]=])
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE")
