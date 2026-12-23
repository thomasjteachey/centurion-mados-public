file(GLOB_RECURSE PRIVATE_SOURCES CONFIGURE_DEPENDS "*.cpp")

# Compile the client-owned settings into the executable.
foreach(script IN ITEMS Options ComboPoints GamePadOptions QuickKeybind)
    set(path "${CMAKE_CURRENT_SOURCE_DIR}/Centurion/${script}.lua")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${path}")
    file(READ "${path}" "CENTURION_${script}")
    # Keep individual literals below MSVC's length limit.
    string(REPLACE "\n" "\n)centurion\"\nR\"centurion(" "CENTURION_${script}" "${CENTURION_${script}}")
endforeach()
configure_file(Centurion/Scripts.h.in CenturionScripts.h @ONLY)

if (NOT WIN32)
    list(FILTER PRIVATE_SOURCES EXCLUDE REGEX "/UILCD/Windows/")
endif ()

add_library(Ui STATIC
    ${PRIVATE_SOURCES}
)

target_include_directories(Ui
    PRIVATE
        ${CMAKE_CURRENT_BINARY_DIR}
    PUBLIC
        ${CMAKE_SOURCE_DIR}
)

target_link_libraries(Ui PRIVATE Gxu)

if (WIN32)
    target_link_libraries(Ui
        PRIVATE
            lgLcd
    )
endif ()
