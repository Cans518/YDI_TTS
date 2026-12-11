if(TARGET cr::polo)
    return()
endif()

get_filename_component(_prefix "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
add_library(cr::polo INTERFACE IMPORTED)
set_target_properties(cr::polo PROPERTIES
    INTERFACE_COMPILE_FEATURES cxx_std_23
    INTERFACE_INCLUDE_DIRECTORIES "${_prefix}/include")
unset(_prefix)
