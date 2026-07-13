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

function(forbid_source_regex variable_name pattern description)
    if("${${variable_name}}" MATCHES "${pattern}")
        message(FATAL_ERROR "Forbidden source invariant: ${description}")
    endif()
endfunction()

function(require_code_regex variable_name pattern description)
    if(NOT "${${variable_name}}" MATCHES "${pattern}")
        message(FATAL_ERROR "Missing active source invariant: ${description}")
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
    "(^|\n)[ \t]*#[ \t]*include[ \t]*[<\"][A-Za-z0-9_./-]*[Dd][Ii][Nn][Pp][Uu][Tt]\\.[Hh][>\"]"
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

# Input itself must stay renderer- and native-window-independent. The DX11/R4
# bridge may retain its typed HWND at the renderer boundary, so only the input
# declaration, implementation, and the CInput construction lines are checked.
read_source("xrEngine/xr_input.h" input_header)
read_source("xrEngine/Xr_input.cpp" engine_input)
file(STRINGS "${source_root}/xrEngine/x_ray.cpp" input_initialization
    REGEX "CInput|pInput")
file(STRINGS "${source_root}/xrEngine/x_ray.cpp" input_construction
    REGEX "^[ \t]*pInput[ \t]*=[ \t]*xr_new<CInput>[ \t]*\\([ \t]*\\)[ \t]*;")
set(input_boundary "${input_header}\n${engine_input}")
forbid_source_regex(input_boundary
    "(^|[^A-Za-z0-9_])(HWND|LPHWND|hWnd|window_handle|native_handle)([^A-Za-z0-9_]|$)|m_hWnd|win32_native_window_handle|Get(Active|Foreground)Window[ \t]*\\("
    "native-window type or handle in CInput")
forbid_source_regex(input_initialization
    "(^|[^A-Za-z0-9_])(HWND|LPHWND|hWnd|window_handle|native_handle)([^A-Za-z0-9_]|$)|m_hWnd|win32_native_window_handle|Get(Active|Foreground)Window[ \t]*\\(|SetCooperativeLevel"
    "native-window or cooperative-handle dependency in CInput initialization")
if(NOT input_construction)
    message(FATAL_ERROR "Missing active source invariant: CInput is constructed without a native-window argument")
endif()
require_code_regex(engine_input
    "is_legacy_async_keyboard_code[ 	]*\\([ 	]*dik[ 	]*\\)"
    "CInput async keyboard lookup uses the bounds-checked compatibility classifier")
require_code_regex(engine_input
    "legacy_async_mouse_button_index[ 	]*\\([ 	]*dik[ 	]*\\)"
    "CInput async mouse lookup uses the bounded compatibility classifier")

# Gameplay consumes relative motion. Reintroducing even an SDL-backed recenter
# in Level_input would duplicate relative-mode ownership and cause edge jumps.
read_source("xrGame/Level_input.cpp" level_input)
forbid_source_regex(level_input
    "warp_main_window_cursor|ClientToScreen[ \t]*\\(|(^|[^A-Za-z0-9_:])(::)?SetCursorPos[ \t]*\\("
    "gameplay mouse recenter or warp")
require_code_regex(level_input
    "CurrentGameUI[ \t]*\\(\\)[ \t]*&&[ \t]*CurrentGameUI[ \t]*\\(\\)->IR_UIOnMouseMove"
    "level loading guards UI mouse motion until the game UI exists")
require_code_regex(level_input
    "CurrentGameUI[ \t]*\\(\\)[ \t]*&&[ \t]*CurrentGameUI[ \t]*\\(\\)->IR_UIOnMouseWheel"
    "level loading guards UI mouse wheel input until the game UI exists")

# Representative positive ownership markers prevent this contract from being
# satisfied by deleting input behavior along with DirectInput.
read_source("xrEngine/Platform/SdlPlatformRuntime.cpp" sdl_backend)
read_source("xrEngine/Platform/SdlMouseTranslation.h" sdl_mouse_translation)
read_source("xrEngine/Platform/SdlKeyboardTranslation.cpp" sdl_keyboard_translation)
read_source("xrEngine/IInputReceiver.h" receiver_contract)
read_source("xrInputContract/InputCodes.h" input_codes)
read_source("xrInputContract/InputEvent.h" input_event)
read_source("xrInputSystem/InputSystem.cpp" input_system)

require_code_regex(sdl_backend
    "case[ \t]+SDL_EVENT_WINDOW_FOCUS_GAINED[ \t]*:[ \t\r\n]*if[ \t]*\\(!is_main_window_event\\(sdl_event\\.window\\.windowID\\)\\)[ \t]*break[ \t]*;"
    "SDL focus gain is restricted to the main window")
require_code_regex(sdl_backend
    "case[ \t]+SDL_EVENT_WINDOW_FOCUS_LOST[ \t]*:[ \t\r\n]*if[ \t]*\\(!is_main_window_event\\(sdl_event\\.window\\.windowID\\)\\)[ \t]*break[ \t]*;"
    "SDL focus loss is restricted to the main window")
require_code_regex(sdl_backend
    "case[ \t]+SDL_EVENT_TEXT_INPUT[ \t]*:[ \t\r\n]*if[ \t]*\\(!is_main_window_event\\(sdl_event\\.text\\.windowID\\)\\)[ \t]*break[ \t]*;"
    "SDL committed text is restricted to the main window")
require_code_regex(sdl_backend
    "case[ \t]+SDL_EVENT_TEXT_EDITING[ \t]*:[ \t\r\n]*if[ \t]*\\(!is_main_window_event\\(sdl_event\\.edit\\.windowID\\)\\)[ \t]*break[ \t]*;"
    "SDL text composition is restricted to the main window")
require_code_regex(sdl_backend
    "(^|\n)[ \t]*case[ \t]+SDL_EVENT_MOUSE_BUTTON_DOWN[ \t]*:"
    "SDL backend actively handles mouse-button events")
require_code_regex(sdl_backend
    "(^|\n)[ \t]*if[ \t]*\\(auto const converted[ \t]*=[ \t]*detail::convert_sdl_mouse_button_event[ \t]*\\(sdl_event\\.button\\)\\)[ \t\r\n]*\\{[^}]*event\\.input[ \t]*=[ \t]*\\*converted[ \t]*;"
    "SDL mouse buttons are converted and published through the neutral event path")
require_code_regex(sdl_backend
    "(^|\n)[ \t]*event\\.input[ \t]*=[ \t]*detail::convert_sdl_mouse_motion_event[ \t]*\\("
    "SDL mouse motion enters the neutral event path")
require_code_regex(sdl_backend
    "(^|\n)[ \t]*if[ \t]*\\(auto const converted[ \t]*=[ \t]*detail::convert_sdl_mouse_wheel_event[ \t]*\\(sdl_event\\.wheel\\)\\)"
    "SDL mouse wheel input enters the neutral event path")
require_code_regex(sdl_mouse_translation
    "(^|\n)[ \t]*return[ \t]+input::InputEvent::mouse_button_pressed[ \t]*\\("
    "SDL mouse translation produces neutral button events")
require_code_regex(sdl_backend
    "(^|\n)[ \t]*(bool const |bool )?success[ \t]*=[ \t]*SDL_SetWindowRelativeMouseMode[ \t]*\\("
    "SDL owns relative mouse mode")
require_code_regex(sdl_backend
    "(^|\n)[ \t]*success[ \t]*=[^\n]*SDL_SetWindowMouseGrab[ \t]*\\("
    "SDL owns per-window mouse confinement")
require_code_regex(sdl_backend
    "(^|\n)[ \t]*SDL_GetMouseState[ \t]*\\("
    "SDL owns client cursor queries")
require_code_regex(sdl_backend
    "(^|\n)[ \t]*(return[ \t]+)?SDL_WarpMouseInWindow[ \t]*\\("
    "SDL owns client cursor warps")

require_code_regex(receiver_contract
    "(^|\n)[ \t]*virtual[ \t]+bool[ \t]+IR_WantsRelativeMouse[ \t]*\\(\\)[ \t]*const"
    "the active receiver declares relative-mouse intent")
require_code_regex(engine_input
    "(^|\n)[ \t]*if[ \t]*\\([ \t]*m_ui_cursor_active[ \t]*\\)"
    "UI visibility participates in cursor-policy authority")
require_code_regex(engine_input
    "receiver->IR_WantsRelativeMouse[ \t]*\\(\\)[ \t]*\\?"
    "receiver intent selects relative mouse mode")

foreach(button RANGE 1 8)
    math(EXPR value "0x150 + ${button}" OUTPUT_FORMAT HEXADECIMAL)
    require_code_regex(input_codes
        "(^|\n)inline constexpr int MouseButton${button}[ \t]*=[ \t]*${value}[ \t]*;"
        "MOUSE_${button} keeps numeric binding value ${value}")
    require_code_regex(input_codes
        "(^|\n)inline constexpr int MOUSE_${button}[ \t]*=[ \t]*xray::input::code::MouseButton${button}[ \t]*;"
        "MOUSE_${button} remains a project-owned compatibility alias")
endforeach()

require_code_regex(input_event
    "(^|\n)[ \t]*bool[ \t]+has_num_lock_state[ \t]*=[ \t]*false[ \t]*;"
    "neutral input events carry a Num Lock snapshot")
require_code_regex(input_system
    "(^|\n)[ \t]*m_frame\\.m_num_lock_enabled[ \t]*=[ \t]*event\\.num_lock_enabled[ \t]*;"
    "neutral input state owns the Num Lock snapshot")
require_code_regex(sdl_keyboard_translation
    "(^|\n)[ \t]*bool const num_lock_enabled[ \t]*=[ \t]*\\(event\\.mod[ \t]*&[ \t]*SDL_KMOD_NUM\\)[ \t]*!=[ \t]*0[ \t]*;"
    "SDL supplies the Num Lock snapshot")

require_code_regex(sdl_backend
    "(^|\n)[ \t]*if[ \t]*\\(auto converted[ \t]*=[ \t]*detail::convert_sdl_keyboard_event[ \t]*\\(sdl_event\\.key\\)\\)"
    "SDL backend retains the physical keyboard path")
require_code_regex(sdl_keyboard_translation
    "(^|\n)[ \t]*input::PhysicalKey const key[ \t]*=[ \t]*translate_sdl_scancode[ \t]*\\(event\\.scancode\\)[ \t]*;"
    "SDL keyboard conversion consumes physical scancodes")
forbid_source_regex(sdl_keyboard_translation "event\\.key([^A-Za-z0-9_]|$)"
    "layout-derived SDL keycode in physical binding translation")

list(LENGTH first_party_files first_party_file_count)
message(STATUS "Input migration contract passed across ${first_party_file_count} first-party source/target files")
