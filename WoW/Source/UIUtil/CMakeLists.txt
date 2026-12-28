file(GLOB_RECURSE PRIVATE_SOURCES CONFIGURE_DEPENDS "*.cpp")

add_library(UIUtil STATIC
    ${PRIVATE_SOURCES}
)

target_include_directories(UIUtil
    PUBLIC
        ${CMAKE_SOURCE_DIR}
)

# Self-test harness only: MadosQAPad(leftX, leftY, rightX, rightY) stands in for a gamepad.
if(WIN32 AND MADOS_DEV_CLIENT_AUTOMATION)
    set_property(SOURCE GamePad.cpp APPEND PROPERTY COMPILE_DEFINITIONS MADOS_DEV_CLIENT_AUTOMATION)
endif()
