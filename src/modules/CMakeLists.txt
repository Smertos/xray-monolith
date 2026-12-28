# Experiment: every header of the project is compiled once, in one of these
# module units, and the sources import the modules instead of including it.
include("${CMAKE_CURRENT_SOURCE_DIR}/modules.cmake")

# xrCore uses only its own module, so that a program can link it alone.
add_library(xrCoreModules STATIC)
target_sources(xrCoreModules PUBLIC
    FILE_SET CXX_MODULES BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${XR_CORE_MODULE_UNITS}
)
xray_apply_target_defaults(xrCoreModules)
set_target_properties(xrCoreModules PROPERTIES CXX_SCAN_FOR_MODULES ON CXX_MODULE_STD ON)
target_compile_definitions(xrCoreModules PRIVATE XR_MODULES XR_MODULE_UNIT)
target_include_directories(xrCoreModules BEFORE PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/shim" "${CMAKE_CURRENT_SOURCE_DIR}" "${XRAY_SOURCE_DIR}" "${XRAY_SOURCE_DIR}/xrCore")

add_library(xrModules STATIC)
target_sources(xrModules PUBLIC
    FILE_SET CXX_MODULES BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${XR_MODULE_UNITS}
)
xray_apply_target_defaults(xrModules)
target_link_libraries(xrModules PUBLIC xrCoreModules)
set_target_properties(xrModules PROPERTIES CXX_SCAN_FOR_MODULES ON CXX_MODULE_STD ON)
set(XRAY_MODULE_LAUNCHER "" CACHE STRING "Program that runs the compiler for module units")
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

function(xray_import_modules)
    foreach(_target IN LISTS ARGN)
        if(NOT TARGET ${_target})
            continue()
        endif()
        set_target_properties(${_target} PROPERTIES
            CXX_SCAN_FOR_MODULES ON CXX_MODULE_STD ON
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
