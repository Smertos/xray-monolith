add_library(xrAPI STATIC
    stdafx.cpp
    xrAPI.cpp
    stdafx.h
    ../../Include/xrAPI/xrAPI.h
)

xray_apply_target_defaults(xrAPI)
xray_target_windows_library_definitions(xrAPI XRAPI_EXPORTS TRUE)
xray_target_pch(xrAPI "${CMAKE_CURRENT_SOURCE_DIR}/stdafx.h" "${CMAKE_CURRENT_SOURCE_DIR}/stdafx.cpp")

target_include_directories(xrAPI
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${XRAY_SOURCE_DIR}/Include"
)
