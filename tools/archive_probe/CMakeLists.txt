add_executable(xray_archive_probe
    main.cpp
)

xray_apply_target_defaults(xray_archive_probe)

target_include_directories(xray_archive_probe
    PRIVATE
        "${XRAY_SOURCE_DIR}/xrCore"
)

target_link_libraries(xray_archive_probe
    PRIVATE
        xrCore
        OptickCore
        ${XRAY_DEFAULT_IMPORT_TARGETS}
        ole32
        user32
)
