# The supported MSVC toolset provides jthread, move_only_function and join_with.
if(NOT TARGET saucer::fill)
    add_library(saucer::fill INTERFACE IMPORTED)
    set_target_properties(saucer::fill PROPERTIES
        INTERFACE_COMPILE_FEATURES cxx_std_23
        INTERFACE_COMPILE_DEFINITIONS FILL_NAMESPACE=std)
endif()
