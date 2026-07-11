# Source-level migration invariants only. This does not replace behavioral
# tests for SDL event conversion or engine receiver dispatch.
file(READ "${XRAY_REPOSITORY_ROOT}/src/xrEngine/xr_input.h" input_header)
file(READ "${XRAY_REPOSITORY_ROOT}/src/xrEngine/Xr_input.cpp" input_source)
file(READ "${XRAY_REPOSITORY_ROOT}/src/xrEngine/Platform/SdlPlatformRuntime.cpp" sdl_backend)
file(READ "${XRAY_REPOSITORY_ROOT}/src/xrEngine/Platform/SdlKeyboardTranslation.cpp" sdl_keyboard_translation)
file(READ "${XRAY_REPOSITORY_ROOT}/src/xrEngine/CMakeLists.txt" engine_cmake)

set(input_combined "${input_header}${input_source}")

function(require_source variable_name needle description)
    string(FIND "${${variable_name}}" "${needle}" offset)
    if(offset EQUAL -1)
        message(FATAL_ERROR "Missing source invariant: ${description}")
    endif()
endfunction()

function(forbid_source variable_name needle description)
    string(FIND "${${variable_name}}" "${needle}" offset)
    if(NOT offset EQUAL -1)
        message(FATAL_ERROR "Forbidden source invariant: ${description}")
    endif()
endfunction()

require_source(input_header "LPDIRECTINPUT8 pDI" "DirectInput root retained for mouse")
require_source(input_header "LPDIRECTINPUTDEVICE8 pMouse" "DirectInput mouse device retained")
require_source(input_source "GUID_SysMouse" "system mouse creation retained")
require_source(input_source "c_dfDIMouse2" "DirectInput mouse format retained")
require_source(input_source "pMouse->GetDeviceData" "DirectInput mouse polling retained")
require_source(engine_cmake "dinput8" "xrEngine still links DirectInput for mouse")

forbid_source(input_combined "pKeyboard" "DirectInput keyboard device pointer")
forbid_source(input_combined "GUID_SysKeyboard" "DirectInput keyboard creation")
forbid_source(input_combined "c_dfDIKeyboard" "DirectInput keyboard format")
forbid_source(input_combined "GetDeviceState(sizeof(KBState" "DirectInput keyboard polling")
forbid_source(input_combined "GetKeyboardState(" "Win32 keyboard layout polling")
forbid_source(input_combined "ToUnicode(" "Win32 layout-derived text conversion")

require_source(sdl_backend "convert_sdl_keyboard_event(sdl_event.key)"
    "SDL backend routes keyboard events through the reviewed converter")
require_source(sdl_keyboard_translation "event.scancode"
    "SDL keyboard converter consumes physical scancodes")
forbid_source(sdl_keyboard_translation "event.key"
    "SDL keyboard converter consumes layout-derived keycodes")
