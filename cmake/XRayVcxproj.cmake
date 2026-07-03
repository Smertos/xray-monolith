include_guard(GLOBAL)

function(xray_resolve_source_path_case_insensitive out_var source_path)
    if(EXISTS "${source_path}")
        set(${out_var} "${source_path}" PARENT_SCOPE)
        return()
    endif()

    cmake_path(GET source_path ROOT_PATH _xray_root)
    cmake_path(GET source_path RELATIVE_PART _xray_relative)

    if(_xray_root)
        set(_xray_current "${_xray_root}")
    else()
        set(_xray_current ".")
    endif()

    string(REPLACE "/" ";" _xray_parts "${_xray_relative}")
    foreach(_xray_part IN LISTS _xray_parts)
        if(_xray_part STREQUAL "")
            continue()
        endif()

        file(GLOB _xray_candidates LIST_DIRECTORIES TRUE "${_xray_current}/*")
        string(TOLOWER "${_xray_part}" _xray_part_lower)
        set(_xray_next)

        foreach(_xray_candidate IN LISTS _xray_candidates)
            cmake_path(GET _xray_candidate FILENAME _xray_candidate_name)
            string(TOLOWER "${_xray_candidate_name}" _xray_candidate_lower)
            if(_xray_candidate_lower STREQUAL _xray_part_lower)
                set(_xray_next "${_xray_candidate}")
                break()
            endif()
        endforeach()

        if(NOT _xray_next)
            set(${out_var} "" PARENT_SCOPE)
            return()
        endif()

        set(_xray_current "${_xray_next}")
    endforeach()

    set(${out_var} "${_xray_current}" PARENT_SCOPE)
endfunction()

function(xray_collect_vcxproj_sources out_var project_file base_dir)
    if(NOT EXISTS "${project_file}")
        message(FATAL_ERROR "Visual Studio project not found: ${project_file}")
    endif()

    set(_xray_sources)
    set(_xray_source)
    set(_xray_in_compile_entry FALSE)
    set(_xray_excluded_from_build FALSE)

    file(STRINGS "${project_file}" _xray_vcxproj_lines)
    foreach(_xray_line IN LISTS _xray_vcxproj_lines)
        if(NOT _xray_in_compile_entry AND _xray_line MATCHES "<ClCompile[ \t\r\n]+Include=\"([^\"]+)\"")
            set(_xray_source "${CMAKE_MATCH_1}")
            set(_xray_excluded_from_build FALSE)

            if(_xray_line MATCHES "/>")
                set(_xray_in_compile_entry FALSE)
            else()
                set(_xray_in_compile_entry TRUE)
                continue()
            endif()
        elseif(_xray_in_compile_entry)
            if(_xray_line MATCHES "<ExcludedFromBuild[^>]*>[Tt][Rr][Uu][Ee]</ExcludedFromBuild>")
                set(_xray_excluded_from_build TRUE)
            endif()

            if(NOT _xray_line MATCHES "</ClCompile>")
                continue()
            endif()

            set(_xray_in_compile_entry FALSE)
        else()
            continue()
        endif()

        if(_xray_excluded_from_build)
            continue()
        endif()

        if(_xray_source MATCHES "\\.(c|cc|cpp|cxx)$")
            string(REPLACE "\\" "/" _xray_source "${_xray_source}")
            cmake_path(ABSOLUTE_PATH _xray_source
                BASE_DIRECTORY "${base_dir}"
                NORMALIZE
                OUTPUT_VARIABLE _xray_source_path
            )
            xray_resolve_source_path_case_insensitive(_xray_resolved_source "${_xray_source_path}")

            if(_xray_resolved_source)
                list(APPEND _xray_sources "${_xray_resolved_source}")
            else()
                message(WARNING "Skipping missing source from ${project_file}: ${_xray_source}")
            endif()
        endif()
    endforeach()

    list(REMOVE_DUPLICATES _xray_sources)
    set(${out_var} ${_xray_sources} PARENT_SCOPE)
endfunction()
