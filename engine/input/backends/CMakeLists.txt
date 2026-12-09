target_sources(Input PRIVATE backend.h)

set_property(GLOBAL PROPERTY GAMEWIP_INPUT_BACKEND_NAMES "")
set_property(GLOBAL PROPERTY GAMEWIP_INPUT_BACKEND_KINDS "")
set_property(GLOBAL PROPERTY GAMEWIP_INPUT_BACKEND_SYMBOLS "")
set_property(GLOBAL PROPERTY GAMEWIP_INPUT_BACKEND_AVAILABLE "")
set_property(GLOBAL PROPERTY GAMEWIP_INPUT_BACKEND_ATTACHMENT_REQUIRED "")
set_property(GLOBAL PROPERTY GAMEWIP_INPUT_BACKEND_UNAVAILABLE_DETAILS "")

function(gamewip_register_input_backend)
    cmake_parse_arguments(PARSE_ARGV 0 backend "AVAILABLE;REQUIRES_ATTACHMENT" "NAME;KIND;ENTRY_POINT;UNAVAILABLE_DETAIL" "")

    if(backend_UNPARSED_ARGUMENTS OR backend_KEYWORDS_MISSING_VALUES)
        message(FATAL_ERROR "Invalid Input backend registration arguments: ${backend_UNPARSED_ARGUMENTS} ${backend_KEYWORDS_MISSING_VALUES}.")
    endif()
    foreach(required_argument IN ITEMS NAME KIND ENTRY_POINT UNAVAILABLE_DETAIL)
        if(NOT backend_${required_argument})
            message(FATAL_ERROR "gamewip_register_input_backend requires ${required_argument}.")
        endif()
    endforeach()

    get_property(backend_names GLOBAL PROPERTY GAMEWIP_INPUT_BACKEND_NAMES)
    get_property(backend_kinds GLOBAL PROPERTY GAMEWIP_INPUT_BACKEND_KINDS)
    if(backend_NAME IN_LIST backend_names OR backend_KIND IN_LIST backend_kinds)
        message(FATAL_ERROR "Input backend '${backend_NAME}' or kind '${backend_KIND}' is registered more than once.")
    endif()

    if(backend_AVAILABLE)
        set(backend_available_value TRUE)
    else()
        set(backend_available_value FALSE)
    endif()
    if(backend_REQUIRES_ATTACHMENT)
        set(backend_attachment_value TRUE)
    else()
        set(backend_attachment_value FALSE)
    endif()

    set_property(GLOBAL APPEND PROPERTY GAMEWIP_INPUT_BACKEND_NAMES "${backend_NAME}")
    set_property(GLOBAL APPEND PROPERTY GAMEWIP_INPUT_BACKEND_KINDS "${backend_KIND}")
    set_property(GLOBAL APPEND PROPERTY GAMEWIP_INPUT_BACKEND_SYMBOLS "${backend_ENTRY_POINT}")
    set_property(GLOBAL APPEND PROPERTY GAMEWIP_INPUT_BACKEND_AVAILABLE "${backend_available_value}")
    set_property(GLOBAL APPEND PROPERTY GAMEWIP_INPUT_BACKEND_ATTACHMENT_REQUIRED "${backend_attachment_value}")
    set_property(GLOBAL APPEND PROPERTY GAMEWIP_INPUT_BACKEND_UNAVAILABLE_DETAILS "${backend_UNAVAILABLE_DETAIL}")

    if(backend_AVAILABLE)
        message(STATUS "Input backend '${backend_NAME}': ${GAMEWIP_PLATFORM_ID} implementation available")
    else()
        message(STATUS "Input backend '${backend_NAME}': no ${GAMEWIP_PLATFORM_ID} implementation")
    endif()
endfunction()

file(GLOB backend_directories CONFIGURE_DEPENDS LIST_DIRECTORIES true RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/*")
list(SORT backend_directories)

foreach(backend_directory IN LISTS backend_directories)
    if(IS_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/${backend_directory}" AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${backend_directory}/CMakeLists.txt")
        add_subdirectory("${backend_directory}")
    endif()
endforeach()

get_property(backend_names GLOBAL PROPERTY GAMEWIP_INPUT_BACKEND_NAMES)
get_property(backend_kinds GLOBAL PROPERTY GAMEWIP_INPUT_BACKEND_KINDS)
get_property(backend_symbols GLOBAL PROPERTY GAMEWIP_INPUT_BACKEND_SYMBOLS)
get_property(backend_available GLOBAL PROPERTY GAMEWIP_INPUT_BACKEND_AVAILABLE)
get_property(backend_attachment_required GLOBAL PROPERTY GAMEWIP_INPUT_BACKEND_ATTACHMENT_REQUIRED)
get_property(backend_unavailable_details GLOBAL PROPERTY GAMEWIP_INPUT_BACKEND_UNAVAILABLE_DETAILS)

set(backend_catalog_declarations "")
set(backend_catalog_entries "")
list(LENGTH backend_names backend_count)
math(EXPR backend_last_index "${backend_count} - 1")
if(backend_count GREATER 0)
    foreach(index RANGE 0 ${backend_last_index})
        list(GET backend_names ${index} backend_name)
        list(GET backend_kinds ${index} backend_kind)
        list(GET backend_symbols ${index} backend_symbol)
        list(GET backend_available ${index} backend_is_available)
        list(GET backend_attachment_required ${index} backend_requires_attachment)
        list(GET backend_unavailable_details ${index} backend_unavailable_detail)

        if(backend_is_available)
            string(APPEND backend_catalog_declarations "GameWIP::Input::Internal::Backends::Module ${backend_symbol}() noexcept;\n")
            string(APPEND backend_catalog_entries "        ${backend_symbol}(),\n")
        else()
            if(backend_requires_attachment)
                set(backend_requires_attachment_cpp true)
            else()
                set(backend_requires_attachment_cpp false)
            endif()
            string(REPLACE "\\" "\\\\" backend_unavailable_detail_cpp "${backend_unavailable_detail}")
            string(REPLACE "\"" "\\\"" backend_unavailable_detail_cpp "${backend_unavailable_detail_cpp}")
            string(
                APPEND backend_catalog_entries
                "        GameWIP::Input::Internal::Backends::Module{.backend = GameWIP::Input::Types::BackendKind::${backend_kind}, .platformAvailable = false, .requiresAttachment = ${backend_requires_attachment_cpp}, .unavailableDetail = \"${backend_unavailable_detail_cpp}\"},\n"
            )
        endif()
    endforeach()
endif()

set(backend_catalog_directory "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${backend_catalog_directory}")
set(backend_catalog_source "${backend_catalog_directory}/backend_catalog.cpp")
file(
    CONFIGURE
    OUTPUT "${backend_catalog_source}"
    CONTENT
        "/// @file backend_catalog.cpp\n/// @brief Build-generated, deterministic Input backend module catalog.\n\n#include \"input/backends/backend.h\"\n\n#include <array>\n\n${backend_catalog_declarations}\nnamespace GameWIP::Input::Internal::Backends\n{\n    std::span<const Module> modules() noexcept\n    {\n        static const std::array<Module, ${backend_count}> catalog{{\n${backend_catalog_entries}        }};\n        return catalog;\n    }\n} // namespace GameWIP::Input::Internal::Backends\n"
    @ONLY
)

target_sources(Input PRIVATE "${backend_catalog_source}")
