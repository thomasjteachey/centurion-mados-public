# Claude BOTS: one source file, which takes in the server's own (Shared/) and the stand-ins for its classes (Host/).
add_library(Playerbot STATIC
    PlayerbotDecisions.cpp
)

target_include_directories(Playerbot PRIVATE
    ${CMAKE_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/Host
    ${CMAKE_CURRENT_SOURCE_DIR}/Shared
)

if (MSVC)
    target_compile_options(Playerbot PRIVATE /Zc:lambda /bigobj)
endif ()
