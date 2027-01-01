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

find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(centurion_gameplay "${CMAKE_CURRENT_SOURCE_DIR}/Centurion/Gameplay")
set(centurion_order "${centurion_gameplay}/LoadOrder.txt")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${centurion_order}")
file(STRINGS "${centurion_order}" centurion_modules)
list(TRANSFORM centurion_modules PREPEND "${centurion_gameplay}/")
set(centurion_bindings "${centurion_gameplay}/Bindings.xml")
set(centurion_generator "${CMAKE_CURRENT_SOURCE_DIR}/Centurion/embed_gameplay.py")
set(centurion_header "${CMAKE_CURRENT_BINARY_DIR}/CenturionGameplay.h")
add_custom_command(
    OUTPUT "${centurion_header}"
    COMMAND Python3::Interpreter "${centurion_generator}" "${centurion_order}" "${centurion_header}"
    DEPENDS "${centurion_generator}" "${centurion_order}" "${centurion_bindings}" ${centurion_modules}
    VERBATIM
)

if (NOT WIN32)
    list(FILTER PRIVATE_SOURCES EXCLUDE REGEX "/UILCD/Windows/")
endif ()

add_library(Ui STATIC
    ${PRIVATE_SOURCES}
    "${centurion_header}"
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

# Self-test harness only: PetMoveTo(x, y, z) clicks the spot itself, PetMoveTo('hover', x, y, z) holds the reticle there.
# GameUI.cpp reads the built-in scripts from the folder MADOS_DEV_UI_DIR names, when it is set.
if(WIN32 AND MADOS_DEV_CLIENT_AUTOMATION)
    set_property(SOURCE GameUI.cpp PetInfo_Scripts.cpp WorldFrame.cpp CombatInput.cpp VictoryPodium.cpp APPEND PROPERTY COMPILE_DEFINITIONS MADOS_DEV_CLIENT_AUTOMATION)
    # MadosQAGraphicsProfile(type) and MadosQAGpuLoad(passes): the raid/battleground switch and a GPU load on demand.
    set_property(SOURCE CenturionGraphicsProfile.cpp APPEND PROPERTY COMPILE_DEFINITIONS MADOS_DEV_CLIENT_AUTOMATION)
endif()
