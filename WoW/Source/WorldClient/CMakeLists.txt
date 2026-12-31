file(GLOB_RECURSE PRIVATE_SOURCES CONFIGURE_DEPENDS "*.cpp")

add_library(WorldClient STATIC
    ${PRIVATE_SOURCES}
)

target_include_directories(WorldClient
    PUBLIC
        ${CMAKE_SOURCE_DIR}
)

# Sprays: the self-test harness's functions, in automation builds only.
if(WIN32 AND MADOS_DEV_CLIENT_AUTOMATION)
    set_property(SOURCE Sprays.cpp APPEND PROPERTY COMPILE_DEFINITIONS MADOS_DEV_CLIENT_AUTOMATION)
endif()

# Gear paint: the self-test harness's function, in automation builds only.
if(WIN32 AND MADOS_DEV_CLIENT_AUTOMATION)
    set_property(SOURCE GearPainting.cpp APPEND PROPERTY COMPILE_DEFINITIONS MADOS_DEV_CLIENT_AUTOMATION)
endif()
