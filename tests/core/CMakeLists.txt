xray_add_test_group(xray_core_tests TESTS
    xray.core_paths ../core_paths/CorePathTests.cpp
    xray.file_locator_threads ../file_locator_threads/FileLocatorThreadTests.cpp
    xray.frustum_clip ../frustum_clip/FrustumClipTests.cpp
    xray.r5_particles ../r5_particles/R5ParticleTests.cpp
    # Defines ENGINE_API, so it comes last in a unity file.
    xray.fixed_lists ../fixed_lists/FixedListTests.cpp
)

xray_apply_target_defaults(xray_core_tests)
target_sources(xray_core_tests PRIVATE EngineSymbols.cpp)
# The simulation of R5's particles needs neither the device nor the game.
set(_particles
    "${XRAY_SOURCE_DIR}/Layers/xrRenderPC_R5/R5ParticleDefinitions.cpp"
    "${XRAY_SOURCE_DIR}/Layers/xrRenderPC_R5/R5Particles.cpp"
)
target_sources(xray_core_tests PRIVATE ${_particles})
set_source_files_properties(${_particles} ../r5_particles/R5ParticleTests.cpp PROPERTIES
    SKIP_UNITY_BUILD_INCLUSION ON
    INCLUDE_DIRECTORIES "${XRAY_SOURCE_DIR}/Layers/xrRenderPC_R5;${XRAY_SOURCE_DIR}/xrParticles;${XRAY_SOURCE_DIR}/xrEngine;${XRAY_SOURCE_DIR}/Include;${XRAY_SOURCE_DIR}"
)
target_link_libraries(xray_core_tests PRIVATE xrCDB xrCore xrParticles)
