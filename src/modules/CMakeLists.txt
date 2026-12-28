# Experiment: every header of the project is compiled once, in one of these
# module units, and the sources import the modules instead of including it.
include("${CMAKE_CURRENT_SOURCE_DIR}/modules.cmake")

set(XRAY_MODULE_LAUNCHER "" CACHE STRING "Program that runs the compiler for module units")
if(XRAY_MODULE_CACHE)
    list(PREPEND XRAY_MODULE_LAUNCHER python3 -IS "${XRAY_SOURCE_DIR}/../tools/modules_experiment/module_cache.py")
    # CMake compiles std without a launcher, and at -O3 Clang 23 writes a
    # different file each time, so every importer would miss. This target
    # compiles it through the cache instead of CMake's own.
    file(READ "${XRAY_STDLIB_MODULES_JSON}" _json)
    file(REAL_PATH "${XRAY_STDLIB_MODULES_JSON}" _std)
    cmake_path(GET _std PARENT_PATH _folder)
    set(_units "")
    foreach(_index IN ITEMS 0 1)
        string(JSON _unit GET "${_json}" modules ${_index} source-path)
        cmake_path(ABSOLUTE_PATH _unit BASE_DIRECTORY "${_folder}" NORMALIZE)
        file(REAL_PATH "${_unit}" _unit)
        list(APPEND _units "${_unit}")
    endforeach()
    cmake_path(GET _unit PARENT_PATH _folder)
    add_library(xrStdModule STATIC)
    target_sources(xrStdModule PUBLIC FILE_SET CXX_MODULES BASE_DIRS "${_folder}" FILES ${_units})
    xray_apply_target_defaults(xrStdModule)
    set_target_properties(xrStdModule PROPERTIES CXX_SCAN_FOR_MODULES ON CXX_COMPILER_LAUNCHER "${XRAY_MODULE_LAUNCHER}")
    target_compile_options(xrStdModule PRIVATE -Wno-reserved-module-identifier)
endif()

# xrCore uses only its own module, so that a program can link it alone.
add_library(xrCoreModules STATIC)
target_sources(xrCoreModules PUBLIC
    FILE_SET CXX_MODULES BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${XR_CORE_MODULE_UNITS}
)
xray_apply_target_defaults(xrCoreModules)
set_target_properties(xrCoreModules PROPERTIES CXX_SCAN_FOR_MODULES ON)
if(TARGET xrStdModule)
    target_link_libraries(xrCoreModules PUBLIC xrStdModule)
endif()
target_compile_definitions(xrCoreModules PRIVATE XR_MODULES XR_MODULE_UNIT)
target_include_directories(xrCoreModules BEFORE PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/shim" "${CMAKE_CURRENT_SOURCE_DIR}" "${XRAY_SOURCE_DIR}" "${XRAY_SOURCE_DIR}/xrCore")

add_library(xrModules STATIC)
target_sources(xrModules PUBLIC
    FILE_SET CXX_MODULES BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${XR_MODULE_UNITS}
)
xray_apply_target_defaults(xrModules)
target_link_libraries(xrModules PUBLIC xrCoreModules)
set_target_properties(xrModules PROPERTIES CXX_SCAN_FOR_MODULES ON)
if(XRAY_MODULE_LAUNCHER)
    set_target_properties(xrCoreModules xrModules PROPERTIES CXX_COMPILER_LAUNCHER "${XRAY_MODULE_LAUNCHER}")
endif()
target_compile_definitions(xrModules PRIVATE
    XR_MODULES XR_MODULE_UNIT LUABIND_NO_EXCEPTIONS STATIC_RENDERER_R5 XRGAME_EXPORTS dSINGLE
    VK_NO_PROTOTYPES XRAY_R5_V1 AL_LIBTYPE_STATIC
)
set(_third "${XRAY_SOURCE_DIR}/3rd party")
target_include_directories(xrModules BEFORE PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/shim"
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${XRAY_SOURCE_DIR}"
    "${XRAY_SOURCE_DIR}/xrGame"
    "${XRAY_SOURCE_DIR}/xrCore"
    "${XRAY_SOURCE_DIR}/xrEngine"
    "${XRAY_SOURCE_DIR}/xrServerEntities"
    "${XRAY_SOURCE_DIR}/xrCDB"
    "${XRAY_SOURCE_DIR}/xrNetServer"
    "${XRAY_SOURCE_DIR}/xrPhysics"
    "${XRAY_SOURCE_DIR}/xrXMLParser"
    "${XRAY_SOURCE_DIR}/xrSound"
    "${XRAY_SOURCE_DIR}/Layers/xrAPI"
    "${XRAY_SOURCE_DIR}/Layers/xrRenderPC_R5"
    "${XRAY_SOURCE_DIR}/Include"
    "${XRAY_SOURCE_DIR}/xrShaderCompiler"
    "${_third}/luabind"
    "${_third}/luabind/luabind/src"
    "${_third}/ode/ode/src"
    "${_third}/cximage"
    "${_third}/optick"
    "${XRAY_SDK_DIR}/include"
)
# Only their headers: a library that the modules link cannot import them, and
# several of these depend on xrCore.
foreach(_library IN ITEMS CxImage OptickCore crypto imgui lua51 luabind ode OpenAL::OpenAL SDL3::SDL3 xray::vulkan_headers xray::volk)
    if(TARGET ${_library})
        target_include_directories(xrModules PRIVATE $<TARGET_PROPERTY:${_library},INTERFACE_INCLUDE_DIRECTORIES>)
    endif()
endforeach()

# CMake leaves sources that import modules out of a unity build, so this groups
# them like XRAY_UNITY_BUILD does, with the same exceptions.
set(XRAY_MODULE_GROUP "0" CACHE STRING "Sources that import modules per translation unit, at most")
function(xray_group_sources target)
    get_target_property(_sources ${target} SOURCES)
    get_target_property(_dir ${target} SOURCE_DIR)
    get_target_property(_batch ${target} UNITY_BUILD_BATCH_SIZE)
    if(_batch STREQUAL "_batch-NOTFOUND")
        return()
    endif()
    if(_batch EQUAL 0 OR XRAY_MODULE_GROUP LESS _batch)
        set(_batch ${XRAY_MODULE_GROUP})
    endif()
    set(_own "")
    foreach(_source IN LISTS _sources)
        cmake_path(ABSOLUTE_PATH _source BASE_DIRECTORY "${_dir}" NORMALIZE)
        get_source_file_property(_skip "${_source}" TARGET_DIRECTORY ${target} SKIP_UNITY_BUILD_INCLUSION)
        get_source_file_property(_header "${_source}" TARGET_DIRECTORY ${target} HEADER_FILE_ONLY)
        if(_source MATCHES "\\.cpp$" AND NOT _skip AND NOT _header AND NOT _source MATCHES "R5VulkanMemory.cpp$")
            list(APPEND _own "${_source}")
        endif()
    endforeach()
    list(LENGTH _own _count)
    if(_count LESS 2)
        return()
    endif()
    set(_outputs "")
    # Groups of nearly the same size
    math(EXPR _groups "(${_count} + ${_batch} - 1) / ${_batch}")
    math(EXPR _size "(${_count} + ${_groups} - 1) / ${_groups}")
    set(_folder "${CMAKE_CURRENT_BINARY_DIR}/groups/${target}")
    foreach(_index RANGE 1 ${_groups})
        math(EXPR _first "(${_index} - 1) * ${_size}")
        list(SUBLIST _own ${_first} ${_size} _group)
        if(NOT _group)
            continue()
        endif()
        list(JOIN _group "\n" _text)
        file(CONFIGURE OUTPUT "${_folder}/${_index}.txt" CONTENT "${_text}\n" @ONLY)
        add_custom_command(OUTPUT "${_folder}/group_${_index}.cxx"
            COMMAND python3 "${XRAY_SOURCE_DIR}/../tools/modules_experiment/group.py"
                "${_folder}/group_${_index}.cxx" "${_folder}/${_index}.txt"
            DEPENDS ${_group} "${_folder}/${_index}.txt" "${XRAY_SOURCE_DIR}/../tools/modules_experiment/group.py"
            VERBATIM)
        target_sources(${target} PRIVATE "${_folder}/group_${_index}.cxx")
        set_source_files_properties("${_folder}/group_${_index}.cxx" TARGET_DIRECTORY ${target} PROPERTIES GENERATED ON)
        list(APPEND _outputs "${_folder}/group_${_index}.cxx")
    endforeach()
    add_custom_target(${target}Groups DEPENDS ${_outputs})
    add_dependencies(${target} ${target}Groups)
    set_source_files_properties(${_own} TARGET_DIRECTORY ${target} PROPERTIES HEADER_FILE_ONLY ON)
endfunction()

function(xray_import_modules)
    foreach(_target IN LISTS ARGN)
        if(NOT TARGET ${_target})
            continue()
        endif()
        if(XRAY_MODULE_GROUP)
            xray_group_sources(${_target})
        endif()
        set_target_properties(${_target} PROPERTIES
            CXX_SCAN_FOR_MODULES ON
            UNITY_BUILD OFF DISABLE_PRECOMPILE_HEADERS ON
        )
        target_compile_definitions(${_target} PRIVATE XR_MODULES)
        target_include_directories(${_target} BEFORE PRIVATE
            "${XRAY_SOURCE_DIR}/modules/shim" "${XRAY_SOURCE_DIR}/modules")
        if(_target STREQUAL "xrCore")
            target_link_libraries(${_target} PRIVATE xrCoreModules)
        else()
            target_link_libraries(${_target} PRIVATE xrModules)
        endif()
    endforeach()
endfunction()
