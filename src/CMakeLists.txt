add_library(ydi_core STATIC
    core/tts_protocol.cpp
    core/frame_log.cpp
    core/serial_transaction.cpp
    core/tts_controller.cpp
    core/preferences.cpp
)
target_include_directories(ydi_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(ydi_core PUBLIC cxx_std_23)
set_property(TARGET ydi_core PROPERTY CXX_SCAN_FOR_MODULES OFF)

if(YDI_BUILD_APP)
    message(FATAL_ERROR "The Saucer desktop app is scheduled for Batch 2")
endif()
