add_library(InputExtensions INTERFACE)
add_library(GameWIP::InputExtensions ALIAS InputExtensions)

set_property(GLOBAL PROPERTY GAMEWIP_INPUT_EXTENSION_NAMES "")
set_property(GLOBAL PROPERTY GAMEWIP_INPUT_EXTENSION_HEADERS "")
set_property(GLOBAL PROPERTY GAMEWIP_INPUT_EXTENSION_ENTRY_POINTS "")

# Each extension directory owns its target and registration details.
function(gamewip_register_input_extension)
    cmake_parse_arguments(PARSE_ARGV 0 extension "" "NAME;TARGET;HEADER;ENTRY_POINT" "")

    if(extension_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "Unknown input extension arguments: ${extension_UNPARSED_ARGUMENTS}.")
    endif()
    if(extension_KEYWORDS_MISSING_VALUES)
        message(FATAL_ERROR "Input extension arguments need values: ${extension_KEYWORDS_MISSING_VALUES}.")
    endif()

    foreach(required_argument IN ITEMS NAME TARGET HEADER ENTRY_POINT)
        if(NOT extension_${required_argument})
            message(FATAL_ERROR "gamewip_register_input_extension requires ${required_argument}.")
        endif()
    endforeach()

    if(NOT TARGET "${extension_TARGET}")
        message(FATAL_ERROR "Input extension target '${extension_TARGET}' does not exist.")
    endif()

    get_property(extension_names GLOBAL PROPERTY GAMEWIP_INPUT_EXTENSION_NAMES)
    if(extension_NAME IN_LIST extension_names)
        message(FATAL_ERROR "Input extension '${extension_NAME}' is registered more than once.")
    endif()

    target_link_libraries(InputExtensions INTERFACE "${extension_TARGET}")
    set_property(GLOBAL APPEND PROPERTY GAMEWIP_INPUT_EXTENSION_NAMES "${extension_NAME}")
    set_property(GLOBAL APPEND PROPERTY GAMEWIP_INPUT_EXTENSION_HEADERS "${extension_HEADER}")
    set_property(GLOBAL APPEND PROPERTY GAMEWIP_INPUT_EXTENSION_ENTRY_POINTS "${extension_ENTRY_POINT}")
endfunction()

if(GAMEWIP_BUILD_INPUT_EXTENSIONS)
    file(GLOB extension_directories CONFIGURE_DEPENDS LIST_DIRECTORIES true RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/*")
    list(SORT extension_directories)

    foreach(extension_directory IN LISTS extension_directories)
        if(
            IS_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/${extension_directory}"
            AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${extension_directory}/CMakeLists.txt"
        )
            add_subdirectory("${extension_directory}")
        endif()
    endforeach()
endif()
