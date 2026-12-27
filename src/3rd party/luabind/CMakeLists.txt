xray_collect_vcxproj_sources(luabind_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/luabind.vcxproj"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

add_library(luabind STATIC ${luabind_sources})

xray_apply_target_defaults(luabind)

target_compile_definitions(luabind
    PUBLIC
        LUABIND_NO_EXCEPTIONS
    PRIVATE
        LUABIND_BUILDING
        _HAS_ITERATOR_DEBUGGING=0
)

if(XRAY_PORTABLE)
    target_compile_definitions(luabind PRIVATE __cdecl=)
endif()

if(XRAY_COMPILER_FAMILY STREQUAL "gcc" OR XRAY_COMPILER_FAMILY STREQUAL "clang")
    target_compile_options(luabind PRIVATE
        $<$<COMPILE_LANGUAGE:CXX>:SHELL:-include cstring -include limits>
        $<$<COMPILE_LANGUAGE:CXX>:-UUSE_LUAJIT_ONE>
        $<$<COMPILE_LANGUAGE:CXX>:-UMBCS>
    )
endif()

target_include_directories(luabind
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/luabind/src"
        "${XRAY_SOURCE_DIR}/3rd party/luajit-2/src"
        "${XRAY_SDK_DIR}/include"
        "${XRAY_SDK_DIR}/include/luabind"
)

target_link_libraries(luabind
    PUBLIC
        lua51
)

xray_target_unity(luabind 0 SKIP luabind/src/class_rep.cpp)
