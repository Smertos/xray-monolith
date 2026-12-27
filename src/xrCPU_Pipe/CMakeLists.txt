add_library(xrCPU_Pipe STATIC
    PLC.cpp
    StdAfx.cpp
    xrCPU_Pipe.cpp
    xrSkin2W.cpp
    xrSkin2W_SSE.cpp
    xrSkin2W_thread.cpp
)

if(XRAY_PORTABLE)
    target_sources(xrCPU_Pipe PRIVATE ttapi_posix.cpp)
else()
    target_sources(xrCPU_Pipe PRIVATE ttapi.cpp)
endif()

xray_apply_target_defaults(xrCPU_Pipe)
xray_target_windows_library_definitions(xrCPU_Pipe XRCPU_PIPE_EXPORTS TRUE)
xray_target_pch(xrCPU_Pipe "${CMAKE_CURRENT_SOURCE_DIR}/StdAfx.h" "${CMAKE_CURRENT_SOURCE_DIR}/StdAfx.cpp")
xray_target_resources(xrCPU_Pipe "${CMAKE_CURRENT_SOURCE_DIR}/xrCPU_Pipe.rc")

target_include_directories(xrCPU_Pipe
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${XRAY_SOURCE_DIR}/xrCore"
)

target_link_libraries(xrCPU_Pipe
    PUBLIC
        xrCore
)

xray_target_unity(xrCPU_Pipe 0 PREFIX_HEADER "${CMAKE_CURRENT_SOURCE_DIR}/StdAfx.h")
xray_target_core_pch(xrCPU_Pipe)
