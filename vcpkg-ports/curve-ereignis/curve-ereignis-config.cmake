if(TARGET cr::ereignis)
    return()
endif()

include(CMakeFindDependencyMacro)
find_dependency(coco CONFIG)

get_filename_component(_prefix "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
add_library(cr::ereignis INTERFACE IMPORTED)
set_target_properties(cr::ereignis PROPERTIES
    INTERFACE_LINK_LIBRARIES cr::coco
    INTERFACE_COMPILE_FEATURES cxx_std_23
    INTERFACE_INCLUDE_DIRECTORIES "${_prefix}/include")
unset(_prefix)
