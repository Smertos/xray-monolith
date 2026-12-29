# cmake -DSOURCE_DIR=... -DOUTPUT=... -P write_commit.cmake
# Writes the commit of the source into a C++ file, only if it changed.
find_package(Git QUIET)
set(_commit "unknown")
if(Git_FOUND)
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" -c "safe.directory=*" describe --always --dirty --abbrev=12 --exclude=*
        WORKING_DIRECTORY "${SOURCE_DIR}"
        OUTPUT_VARIABLE _output
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
        RESULT_VARIABLE _result
    )
    if(_result EQUAL 0 AND _output)
        set(_commit "${_output}")
    endif()
endif()
file(CONFIGURE OUTPUT "${OUTPUT}" CONTENT "extern const char* const xray_source_commit = \"${_commit}\";\n")
