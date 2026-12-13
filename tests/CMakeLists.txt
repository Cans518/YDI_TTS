find_package(doctest CONFIG REQUIRED)
add_executable(ydi_tests
    test_main.cpp
    test_protocol.cpp
    test_transaction.cpp
    test_controller.cpp
    test_mock_transport.cpp
    test_preferences.cpp
)
target_link_libraries(ydi_tests PRIVATE ydi_core ydi_mock doctest::doctest)
ydi_configure_target(ydi_tests)

foreach(suite IN ITEMS protocol transaction pacing controller preferences mock)
    add_test(NAME ydi_${suite} COMMAND ydi_tests --test-suite=${suite} --success=false)
    set_tests_properties(ydi_${suite} PROPERTIES TIMEOUT 15)
endforeach()

if(TARGET ydi_win32)
    target_sources(ydi_tests PRIVATE test_win32_platform.cpp)
    target_link_libraries(ydi_tests PRIVATE ydi_win32 WIL::WIL)
    add_test(NAME ydi_win32_platform COMMAND ydi_tests --test-suite=platform --success=false)
    set_tests_properties(ydi_win32_platform PROPERTIES TIMEOUT 15)
elseif(UNIX)
    target_sources(ydi_tests PRIVATE test_posix.cpp)
    target_link_libraries(ydi_tests PRIVATE ydi_posix)
    add_test(NAME ydi_posix_platform COMMAND ydi_tests --test-suite=platform --success=false)
    set_tests_properties(ydi_posix_platform PROPERTIES TIMEOUT 15)
endif()
