xray_add_test_group(xray_core_tests TESTS
    xray.crash_log ../crash_log/CrashLogTests.cpp
    xray.core_paths ../core_paths/CorePathTests.cpp
    xray.file_locator_threads ../file_locator_threads/FileLocatorThreadTests.cpp
    xray.freeze_detector ../freeze_detector/FreezeDetectorTests.cpp
    xray.shared_strings ../shared_strings/SharedStringTests.cpp
    xray.frustum_clip ../frustum_clip/FrustumClipTests.cpp
    xray.ppmd ../ppmd/PpmdTests.cpp
    xray.r5_particles ../r5_particles/R5ParticleTests.cpp
    xray.r5_material_recipes ../r5_material_recipes/R5MaterialRecipeTests.cpp
    # Defines ENGINE_API, so it comes last in a unity file.
    xray.fixed_lists ../fixed_lists/FixedListTests.cpp
)

xray_apply_target_defaults(xray_core_tests)
target_sources(xray_core_tests PRIVATE EngineSymbols.cpp)
# Parts of R5 that need neither the device nor the game.
set(_r5_sources
    "${XRAY_SOURCE_DIR}/Layers/xrRenderPC_R5/R5MaterialRecipes.cpp"
    "${XRAY_SOURCE_DIR}/Layers/xrRenderPC_R5/R5ParticleDefinitions.cpp"
    "${XRAY_SOURCE_DIR}/Layers/xrRenderPC_R5/R5Particles.cpp"
)
target_sources(xray_core_tests PRIVATE ${_r5_sources})
set_source_files_properties(${_r5_sources}
    ../r5_material_recipes/R5MaterialRecipeTests.cpp
    ../r5_particles/R5ParticleTests.cpp
    PROPERTIES
        SKIP_UNITY_BUILD_INCLUSION ON
        INCLUDE_DIRECTORIES "${XRAY_SOURCE_DIR}/Layers/xrRenderPC_R5;${XRAY_SOURCE_DIR}/xrParticles;${XRAY_SOURCE_DIR}/xrEngine;${XRAY_SOURCE_DIR}/Include;${XRAY_SOURCE_DIR}"
)
target_link_libraries(xray_core_tests PRIVATE xrCDB xrCore xrParticles)

if(XRAY_MODULES)
    # The module library refers to these, also for a program that needs neither.
    target_link_libraries(xray_core_tests PRIVATE xrSound luabind)
endif()
