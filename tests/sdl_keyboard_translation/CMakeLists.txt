add_executable(xray_sdl_keyboard_translation_tests
    SdlKeyboardTranslationTests.cpp
    "${XRAY_SOURCE_DIR}/xrEngine/Platform/SdlKeyboardTranslation.cpp"
)

target_link_libraries(xray_sdl_keyboard_translation_tests
    PRIVATE
        xrInputContract
        ${XRAY_SDL3_TARGET}
)
target_compile_features(xray_sdl_keyboard_translation_tests PRIVATE cxx_std_17)

set_target_properties(xray_sdl_keyboard_translation_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

if(NOT CMAKE_CROSSCOMPILING OR CMAKE_CROSSCOMPILING_EMULATOR)
    add_test(NAME xray.sdl_keyboard_translation COMMAND xray_sdl_keyboard_translation_tests)
endif()

add_executable(xray_sdl_mouse_translation_tests SdlMouseTranslationTests.cpp)
target_link_libraries(xray_sdl_mouse_translation_tests
    PRIVATE
        xrInputContract
        ${XRAY_SDL3_TARGET}
)
target_compile_features(xray_sdl_mouse_translation_tests PRIVATE cxx_std_17)

set_target_properties(xray_sdl_mouse_translation_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

if(NOT CMAKE_CROSSCOMPILING OR CMAKE_CROSSCOMPILING_EMULATOR)
    add_test(NAME xray.sdl_mouse_translation COMMAND xray_sdl_mouse_translation_tests)
endif()
