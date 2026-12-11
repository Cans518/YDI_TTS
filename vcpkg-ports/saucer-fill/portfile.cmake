set(VCPKG_POLICY_EMPTY_INCLUDE_FOLDER enabled)

vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO saucer/fill
    REF "v${VERSION}"
    SHA512 ad3136a54bbe58f7ebc0acab224f8fa27321a493cd296bf38e53cd4f5f541ca4e3f729389e75cca6cbb6c5e0fa5571263258068dae8c30eb4e33ca5d0af43e26
)

file(INSTALL "${CURRENT_PORT_DIR}/saucer-fill-config.cmake" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}")
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE")
