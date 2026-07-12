# Source-level migration invariants only. Behavioral input tests cover event
# conversion, focus transitions, and receiver dispatch separately.

if(NOT DEFINED XRAY_REPOSITORY_ROOT)
    message(FATAL_ERROR "XRAY_REPOSITORY_ROOT must name the repository root")
endif()

set(source_root "${XRAY_REPOSITORY_ROOT}/src")

function(read_source relative_path output_name)
    file(READ "${source_root}/${relative_path}" contents)
    set(${output_name} "${contents}" PARENT_SCOPE)
endfunction()

function(require_source variable_name needle description)
    string(FIND "${${variable_name}}" "${needle}" offset)
    if(offset EQUAL -1)
        message(FATAL_ERROR "Missing source invariant: ${description}")
    endif()
endfunction()

function(forbid_source_regex variable_name pattern description)
    if("${${variable_name}}" MATCHES "${pattern}")
        message(FATAL_ERROR "Forbidden source invariant: ${description}")
    endif()
endfunction()

# Scan every first-party source and target-definition format under src/. The
# only directory exclusion is the explicitly out-of-scope third-party tree.
file(GLOB_RECURSE source_candidates LIST_DIRECTORIES false "${source_root}/*")
list(SORT source_candidates)

set(first_party_files)
foreach(path IN LISTS source_candidates)
    file(RELATIVE_PATH relative_path "${source_root}" "${path}")
    if(relative_path MATCHES "^3rd party/")
        continue()
    endif()
    if(relative_path MATCHES "(^|/)CMakeLists\\.txt$|\\.(c|cc|cpp|cxx|h|H|hh|hpp|hxx|inl|ipp|ch|rc|cmake|sln|vcxproj|filters|props|targets|bat)$")
        list(APPEND first_party_files "${path}")
    endif()
endforeach()

if(NOT first_party_files)
    message(FATAL_ERROR "Input migration contract found no first-party source files")
endif()

set(forbidden_patterns
    "#[ \t]*include[ \t]*[<\"][A-Za-z0-9_./-]*dinput\\.h[>\"]"
    "DIRECTINPUT_VERSION"
    "DirectInput8Create"
    "(^|[^A-Za-z0-9_])(LPDIRECTINPUT[A-Za-z0-9_]*|IDirectInput[A-Za-z0-9_]*|DIDEVICE[A-Za-z0-9_]*|DIPROP[A-Za-z0-9_]*|DIDATAFORMAT)([^A-Za-z0-9_]|$)"
    "DIMOUSESTATE[A-Za-z0-9_]*[ \t*&]+[A-Za-z_][A-Za-z0-9_]*[ \t]*(=|\\[|\\;)"
    "GUID_SysMouse"
    "c_dfDIMouse2"
    "GetDeviceData[ \t]*\\("
    "(->|\\.)[ \t]*(Acquire|Unacquire|SetCooperativeLevel)[ \t]*\\("
    "[Dd][Ii][Nn][Pp][Uu][Tt]8"
    "SM_SWAPBUTTON"
    "ClipCursorToClient"
    "(^|[^A-Za-z0-9_])(::)?GetKeyState[ \t]*\\("
    "VK_(CAPITAL|NUMLOCK)"
    "ActivateKeyboardLayout"
    "SDL_CaptureMouse"
    "SDL_RaiseWindow"
    "activate_main_window"
    "activate_window[ \t]*\\("
    "(^|[^A-Za-z0-9_])g_exclusive([^A-Za-z0-9_]|$)"
    "(^|[^A-Za-z0-9_])exclusive_mode([^A-Za-z0-9_]|$)"
    "(^|[^A-Za-z0-9_:])(::)?ClientToScreen[ \t]*\\("
    "(^|[^A-Za-z0-9_:])(::)?SetCursorPos[ \t]*\\("
)
set(forbidden_descriptions
    "DirectInput header include"
    "DirectInput version macro"
    "DirectInput factory call"
    "DirectInput interface, device, or data type"
    "DirectInput mouse-state declaration"
    "DirectInput system mouse GUID"
    "DirectInput mouse data format"
    "DirectInput buffered-device polling"
    "DirectInput acquire, unacquire, or cooperative-level call"
    "dinput8 pragma or target link edge"
    "Win32 swapped-button policy"
    "Win32 client cursor clipping helper"
    "Win32 GetKeyState polling"
    "Win32 Caps Lock or Num Lock virtual-key polling"
    "Win32 keyboard-layout activation"
    "global SDL mouse capture escape hatch"
    "SDL window-raising escape hatch"
    "removed engine window-activation wrapper"
    "removed platform window-activation wrapper"
    "legacy exclusive-input flag"
    "legacy exclusive-input mode"
    "Win32 gameplay cursor recenter conversion"
    "Win32 gameplay cursor recenter call"
)

list(LENGTH forbidden_patterns forbidden_count)
math(EXPR forbidden_last "${forbidden_count} - 1")
foreach(path IN LISTS first_party_files)
    file(READ "${path}" active_contents)
    foreach(index RANGE 0 ${forbidden_last})
        list(GET forbidden_patterns ${index} pattern)
        list(GET forbidden_descriptions ${index} description)
        if(active_contents MATCHES "${pattern}")
            file(RELATIVE_PATH relative_path "${XRAY_REPOSITORY_ROOT}" "${path}")
            message(FATAL_ERROR "Forbidden ${description} in ${relative_path}: ${CMAKE_MATCH_0}")
        endif()
    endforeach()
endforeach()

# Gameplay consumes relative motion. Reintroducing even an SDL-backed recenter
# in Level_input would duplicate relative-mode ownership and cause edge jumps.
read_source("xrGame/Level_input.cpp" level_input)
forbid_source_regex(level_input
    "warp_main_window_cursor|ClientToScreen[ \t]*\\(|(^|[^A-Za-z0-9_:])(::)?SetCursorPos[ \t]*\\("
    "gameplay mouse recenter or warp")

# Representative positive ownership markers prevent this contract from being
# satisfied by deleting input behavior along with DirectInput.
read_source("xrEngine/Platform/SdlPlatformRuntime.cpp" sdl_backend)
read_source("xrEngine/Platform/SdlMouseTranslation.h" sdl_mouse_translation)
read_source("xrEngine/Platform/SdlKeyboardTranslation.cpp" sdl_keyboard_translation)
read_source("xrEngine/IInputReceiver.h" receiver_contract)
read_source("xrEngine/Xr_input.cpp" engine_input)
read_source("xrInputContract/InputCodes.h" input_codes)
read_source("xrInputContract/InputEvent.h" input_event)
read_source("xrInputSystem/InputSystem.cpp" input_system)

require_source(sdl_backend "convert_sdl_mouse_button_event(sdl_event.button)"
    "SDL mouse buttons enter the neutral event path")
require_source(sdl_backend "convert_sdl_mouse_motion_event("
    "SDL mouse motion enters the neutral event path")
require_source(sdl_backend "convert_sdl_mouse_wheel_event(sdl_event.wheel)"
    "SDL mouse wheel input enters the neutral event path")
require_source(sdl_mouse_translation "input::InputEvent::mouse_button_pressed"
    "SDL mouse translation produces neutral button events")
require_source(sdl_backend "SDL_SetWindowRelativeMouseMode"
    "SDL owns relative mouse mode")
require_source(sdl_backend "SDL_SetWindowMouseGrab"
    "SDL owns per-window mouse confinement")
require_source(sdl_backend "SDL_GetMouseState"
    "SDL owns client cursor queries")
require_source(sdl_backend "SDL_WarpMouseInWindow"
    "SDL owns client cursor warps")

require_source(receiver_contract "IR_WantsRelativeMouse"
    "the active receiver declares relative-mouse intent")
require_source(engine_input "m_ui_cursor_active && receiver"
    "UI visibility participates in cursor-policy authority")
require_source(engine_input "receiver->IR_WantsRelativeMouse()"
    "receiver intent selects relative mouse mode")

foreach(button RANGE 1 8)
    math(EXPR value "0x150 + ${button}" OUTPUT_FORMAT HEXADECIMAL)
    require_source(input_codes "MouseButton${button} = ${value}"
        "MOUSE_${button} keeps numeric binding value ${value}")
    require_source(input_codes "MOUSE_${button} = xray::input::code::MouseButton${button}"
        "MOUSE_${button} remains a project-owned compatibility alias")
endforeach()

require_source(input_event "has_num_lock_state"
    "neutral input events carry a Num Lock snapshot")
require_source(input_system "m_frame.m_num_lock_enabled = event.num_lock_enabled"
    "neutral input state owns the Num Lock snapshot")
require_source(sdl_keyboard_translation "event.mod & SDL_KMOD_NUM"
    "SDL supplies the Num Lock snapshot")

require_source(sdl_backend "convert_sdl_keyboard_event(sdl_event.key)"
    "SDL backend retains the physical keyboard path")
require_source(sdl_keyboard_translation "event.scancode"
    "SDL keyboard conversion consumes physical scancodes")
forbid_source_regex(sdl_keyboard_translation "event\\.key([^A-Za-z0-9_]|$)"
    "layout-derived SDL keycode in physical binding translation")

list(LENGTH first_party_files first_party_file_count)
message(STATUS "Input migration contract passed across ${first_party_file_count} first-party source/target files")
