add_library(xrInputContract INTERFACE)

target_sources(xrInputContract
    INTERFACE
        InputCodes.h
        InputEvent.h
)

target_include_directories(xrInputContract
    INTERFACE
        "${XRAY_SOURCE_DIR}"
)
