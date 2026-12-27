add_library(xrXMLParser STATIC
    StdAfx.cpp
    tinyxml.cpp
    tinyxmlerror.cpp
    tinyxmlparser.cpp
    xrXMLParser.cpp
)

xray_apply_target_defaults(xrXMLParser)
xray_target_windows_library_definitions(xrXMLParser XRXMLPARSER_EXPORTS FALSE)
xray_target_pch(xrXMLParser "${CMAKE_CURRENT_SOURCE_DIR}/stdafx.h" "${CMAKE_CURRENT_SOURCE_DIR}/StdAfx.cpp")

target_include_directories(xrXMLParser
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${XRAY_SOURCE_DIR}/xrCore"
        "${XRAY_SOURCE_DIR}/xrCDB"
)

target_link_libraries(xrXMLParser
    PUBLIC
        xrCDB
        xrCore
)

xray_target_unity(xrXMLParser 0 PREFIX_HEADER "${CMAKE_CURRENT_SOURCE_DIR}/stdafx.h")
xray_target_core_pch(xrXMLParser)
