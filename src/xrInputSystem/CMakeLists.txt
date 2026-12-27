add_library(xrInputSystem STATIC
    InputDispatcher.cpp
    InputDispatcher.h
    InputSystem.cpp
    InputSystem.h
    LegacyTextEncoding.cpp
    LegacyTextEncoding.h
)

target_link_libraries(xrInputSystem PUBLIC xrInputContract)

xray_apply_target_defaults(xrInputSystem)

target_include_directories(xrInputSystem
    PUBLIC
        "${XRAY_SOURCE_DIR}"
)

xray_target_unity(xrInputSystem 0)
