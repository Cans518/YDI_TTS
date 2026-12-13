if(NOT TARGET saucer::fill)
    if(APPLE)
        include(CMakeFindDependencyMacro)
        find_dependency(range-v3 CONFIG)
        get_filename_component(_saucer_fill_prefix "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
    endif()
    add_library(saucer::fill INTERFACE IMPORTED)
    set_target_properties(saucer::fill PROPERTIES
        INTERFACE_COMPILE_FEATURES cxx_std_23
        INTERFACE_COMPILE_DEFINITIONS FILL_NAMESPACE=std)
    if(APPLE)
        set_target_properties(saucer::fill PROPERTIES
            INTERFACE_INCLUDE_DIRECTORIES "${_saucer_fill_prefix}/include"
            INTERFACE_LINK_LIBRARIES range-v3::range-v3
            INTERFACE_COMPILE_OPTIONS "$<$<COMPILE_LANGUAGE:CXX,OBJCXX>:-include;${_saucer_fill_prefix}/include/saucer-fill/osx_fill.hpp>")
        unset(_saucer_fill_prefix)
    endif()
endif()
