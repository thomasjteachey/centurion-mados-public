file(GLOB_RECURSE PRIVATE_SOURCES CONFIGURE_DEPENDS "*.cpp")

add_library(WorldClient STATIC
    ${PRIVATE_SOURCES}
)

target_include_directories(WorldClient
    PUBLIC
        ${CMAKE_SOURCE_DIR}
)

# Arena screen: Microsoft's WebView2 loader, linked in; the browser itself is part of Windows. C++/WinRT needs the
# compiler's standard conformance and exceptions, in this one file.
if(WOWDECOMP_ARCH_64)
    target_link_libraries(WorldClient PUBLIC "${CMAKE_SOURCE_DIR}/ThirdParty/WebView2/x64/WebView2LoaderStatic.lib" ole32 oleaut32 shlwapi version)
endif()

# Sprays: the self-test harness's functions, in automation builds only.
if(WIN32 AND MADOS_DEV_CLIENT_AUTOMATION)
    set_property(SOURCE Sprays.cpp APPEND PROPERTY COMPILE_DEFINITIONS MADOS_DEV_CLIENT_AUTOMATION)
endif()

# Gear paint: the self-test harness's function, in automation builds only.
if(WIN32 AND MADOS_DEV_CLIENT_AUTOMATION)
    set_property(SOURCE GearPainting.cpp APPEND PROPERTY COMPILE_DEFINITIONS MADOS_DEV_CLIENT_AUTOMATION)
endif()

# Inn pictures: the self-test harness's two functions, in automation builds only.
if(WIN32 AND MADOS_DEV_CLIENT_AUTOMATION)
    set_property(SOURCE InnPictures.cpp APPEND PROPERTY COMPILE_DEFINITIONS MADOS_DEV_CLIENT_AUTOMATION)
endif()
