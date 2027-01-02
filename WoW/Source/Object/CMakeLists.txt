file(GLOB_RECURSE PRIVATE_SOURCES CONFIGURE_DEPENDS "*.cpp")

add_library(Object STATIC
    ${PRIVATE_SOURCES}
)

target_include_directories(Object
    PUBLIC
        ${CMAKE_SOURCE_DIR}
)

# Claude RAGDOLL: the self-test harness's secure-call hook, in automation builds only.
if(WIN32 AND MADOS_DEV_CLIENT_AUTOMATION)
    set_property(SOURCE ObjectClient/UnitRagdoll.cpp ObjectClient/KillCam.cpp ObjectClient/PlayOfTheGame.cpp ObjectClient/UnitLoose.cpp ObjectClient/UnitCloth.cpp ObjectClient/BodyShape.cpp ObjectClient/UnitBattleWear.cpp ObjectClient/UnitCrunch.cpp ObjectClient/UnitFart.cpp ObjectClient/UnitSilly.cpp ObjectClient/UnitBloodSpray.cpp ObjectClient/Missile_C.cpp ObjectClient/UndrawnObjects.cpp APPEND PROPERTY COMPILE_DEFINITIONS MADOS_DEV_CLIENT_AUTOMATION)
endif()
