add_test(
    NAME xray.input_migration_contract
    COMMAND "${CMAKE_COMMAND}"
        "-DXRAY_REPOSITORY_ROOT=${CMAKE_SOURCE_DIR}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/InputMigrationContract.cmake"
)
