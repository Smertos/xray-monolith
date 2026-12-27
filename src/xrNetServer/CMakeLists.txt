xray_collect_vcxproj_sources(xrNetServer_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/xrNetServer.vcxproj"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

if(XRAY_PORTABLE)
    list(REMOVE_ITEM xrNetServer_sources
        "${CMAKE_CURRENT_SOURCE_DIR}/guids.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/NET_Client.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/NET_Server.cpp"
    )
    list(APPEND xrNetServer_sources
        "${CMAKE_CURRENT_SOURCE_DIR}/NET_Client_posix.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/NET_Server_posix.cpp"
    )
endif()

add_library(xrNetServer STATIC ${xrNetServer_sources})

xray_apply_target_defaults(xrNetServer)
xray_target_windows_library_definitions(xrNetServer XR_NETSERVER_EXPORTS FALSE)
xray_target_pch(xrNetServer "${CMAKE_CURRENT_SOURCE_DIR}/stdafx.h" "${CMAKE_CURRENT_SOURCE_DIR}/stdafx.cpp")

target_include_directories(xrNetServer
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${XRAY_SOURCE_DIR}/xrCore"
    PRIVATE
        "${XRAY_SDK_DIR}/include/dxsdk"
)

target_link_libraries(xrNetServer
    PUBLIC
        xrCore
)

xray_target_unity(xrNetServer 0 PREFIX_HEADER "${CMAKE_CURRENT_SOURCE_DIR}/stdafx.h")
xray_target_core_pch(xrNetServer)
