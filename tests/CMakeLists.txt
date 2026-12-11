add_executable(ydi_tests
    test_main.cpp
    test_protocol.cpp
    test_transaction.cpp
    test_controller.cpp
    test_preferences.cpp
)
target_link_libraries(ydi_tests PRIVATE ydi_core)
ydi_configure_target(ydi_tests)

foreach(suite IN ITEMS protocol transaction pacing controller preferences)
    add_test(NAME ydi_${suite} COMMAND ydi_tests ${suite})
    set_tests_properties(ydi_${suite} PROPERTIES TIMEOUT 15)
endforeach()

if(TARGET ydi_win32)
    target_sources(ydi_tests PRIVATE test_win32_platform.cpp)
    target_link_libraries(ydi_tests PRIVATE ydi_win32)
    add_test(NAME ydi_win32_platform COMMAND ydi_tests platform)
    set_tests_properties(ydi_win32_platform PROPERTIES TIMEOUT 15)
endif()
