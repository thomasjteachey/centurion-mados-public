file(GLOB_RECURSE PRIVATE_SOURCES CONFIGURE_DEPENDS "*.cpp")

add_library(Glue STATIC
    ${PRIVATE_SOURCES}
)

target_include_directories(Glue
    PUBLIC
        ${CMAKE_SOURCE_DIR}
)

target_link_libraries(Glue PUBLIC Playerbot)

option(MADOS_DEV_CLIENT_AUTOMATION "Enable terminal-driven Centurion Dev benchmark login" OFF)
if(WIN32 AND MADOS_DEV_CLIENT_AUTOMATION)
    set_property(SOURCE CGlueMgr.cpp APPEND PROPERTY COMPILE_DEFINITIONS MADOS_DEV_CLIENT_AUTOMATION)
endif()
