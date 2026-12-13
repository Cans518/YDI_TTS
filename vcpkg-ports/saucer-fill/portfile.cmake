vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO saucer/fill
    REF "v${VERSION}"
    SHA512 ad3136a54bbe58f7ebc0acab224f8fa27321a493cd296bf38e53cd4f5f541ca4e3f729389e75cca6cbb6c5e0fa5571263258068dae8c30eb4e33ca5d0af43e26
)

file(INSTALL "${CURRENT_PORT_DIR}/saucer-fill-config.cmake" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}")
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE")
if(VCPKG_TARGET_IS_OSX)
    vcpkg_from_github(
        OUT_SOURCE_PATH NONTYPE_SOURCE_PATH
        REPO zhihaoy/nontype_functional
        REF v1.0.2
        SHA512 7dbbd57b58dc615f757650e1433749fba19dddfe2b026fbb635d433b37f9f872f3dee02f383a98156a9950485806cc8402e1983129e211c40c4ba1ffcb0100d2
    )
    file(INSTALL "${NONTYPE_SOURCE_PATH}/include/" DESTINATION "${CURRENT_PACKAGES_DIR}/include")
    file(INSTALL "${CURRENT_PORT_DIR}/osx_fill.hpp" DESTINATION "${CURRENT_PACKAGES_DIR}/include/saucer-fill")
    file(INSTALL "${NONTYPE_SOURCE_PATH}/LICENSE"
        DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}" RENAME nontype-functional-LICENSE.txt)
else()
    set(VCPKG_POLICY_EMPTY_INCLUDE_FOLDER enabled)
endif()
