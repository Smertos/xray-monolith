# Source-routing invariants complement the behavioral QuitLifecycle test. They
# keep desktop exit separate from the orderly disconnect pipeline.
file(READ "${XRAY_REPOSITORY_ROOT}/src/xrEngine/device.cpp" device_source)
file(READ "${XRAY_REPOSITORY_ROOT}/src/xrEngine/device.h" device_header)
file(READ "${XRAY_REPOSITORY_ROOT}/src/xrEngine/xr_ioc_cmd.cpp" console_source)
file(READ "${XRAY_REPOSITORY_ROOT}/src/xrEngine/Device_wndproc.cpp" wndproc_source)
file(READ "${XRAY_REPOSITORY_ROOT}/src/xrEngine/x_ray.cpp" application_source)

# CMake's regex engine does not portably interpret \t/\r/\n regex escapes as
# whitespace. Build the bracket expression with the actual characters instead.
string(ASCII 9 horizontal_tab)
string(ASCII 10 line_feed)
string(ASCII 13 carriage_return)
set(ws "[ ${horizontal_tab}${line_feed}${carriage_return}]")

# Source text is always passed by variable name. This preserves semicolons and
# list-looking source text as a single value inside every helper.
function(slice_between output source_variable start_marker end_marker description)
    set(source "${${source_variable}}")
    string(FIND "${source}" "${start_marker}" start_offset)
    if(start_offset EQUAL -1)
        message(FATAL_ERROR "Missing source section start: ${description}")
    endif()

    string(SUBSTRING "${source}" ${start_offset} -1 source_from_start)
    string(FIND "${source_from_start}" "${end_marker}" relative_end_offset)
    if(relative_end_offset EQUAL -1)
        message(FATAL_ERROR "Missing source section end: ${description}")
    endif()

    string(SUBSTRING "${source_from_start}" 0 ${relative_end_offset} section)
    set(${output} "${section}" PARENT_SCOPE)
endfunction()

function(substring_from output source_variable start_marker description)
    set(source "${${source_variable}}")
    string(FIND "${source}" "${start_marker}" start_offset)
    if(start_offset EQUAL -1)
        message(FATAL_ERROR "Missing source subsection: ${description}")
    endif()
    string(SUBSTRING "${source}" ${start_offset} -1 section)
    set(${output} "${section}" PARENT_SCOPE)
endfunction()

function(require_source source_variable needle description)
    string(FIND "${${source_variable}}" "${needle}" offset)
    if(offset EQUAL -1)
        message(FATAL_ERROR "Missing source invariant: ${description}")
    endif()
endfunction()

function(forbid_source source_variable needle description)
    string(FIND "${${source_variable}}" "${needle}" offset)
    if(NOT offset EQUAL -1)
        message(FATAL_ERROR "Forbidden source invariant: ${description}")
    endif()
endfunction()

function(require_regex source_variable pattern description)
    string(REGEX MATCH "${pattern}" match "${${source_variable}}")
    if(match STREQUAL "")
        message(FATAL_ERROR "Missing source invariant: ${description}")
    endif()
endfunction()

function(forbid_regex source_variable pattern description)
    string(REGEX MATCH "${pattern}" match "${${source_variable}}")
    if(NOT match STREQUAL "")
        message(FATAL_ERROR "Forbidden source invariant: ${description}")
    endif()
endfunction()

function(require_match_count source_variable pattern expected description)
    string(REGEX MATCHALL "${pattern}" matches "${${source_variable}}")
    list(LENGTH matches count)
    if(NOT count EQUAL expected)
        message(FATAL_ERROR "Invalid source count (${count}, expected ${expected}): ${description}")
    endif()
endfunction()

function(require_regex_order source_variable first_pattern second_pattern description)
    string(REGEX MATCH "${first_pattern}" first_match "${${source_variable}}")
    string(REGEX MATCH "${second_pattern}" second_match "${${source_variable}}")
    if(first_match STREQUAL "" OR second_match STREQUAL "")
        message(FATAL_ERROR "Missing ordered source invariant: ${description}")
    endif()
    string(FIND "${${source_variable}}" "${first_match}" first_offset)
    string(FIND "${${source_variable}}" "${second_match}" second_offset)
    if(first_offset GREATER_EQUAL second_offset)
        message(FATAL_ERROR "Invalid source ordering: ${description}")
    endif()
endfunction()

function(require_order source_variable first second description)
    string(FIND "${${source_variable}}" "${first}" first_offset)
    string(FIND "${${source_variable}}" "${second}" second_offset)
    if(first_offset EQUAL -1 OR second_offset EQUAL -1 OR
        first_offset GREATER_EQUAL second_offset)
        message(FATAL_ERROR "Invalid source ordering: ${description}")
    endif()
endfunction()

function(forbid_direct_kernel_events source_variable description)
    forbid_source(${source_variable} "Engine.Event.Defer(\"KERNEL:disconnect\")"
        "${description} defers disconnect directly")
    forbid_source(${source_variable} "Engine.Event.Defer(\"KERNEL:quit\")"
        "${description} defers quit directly")
endfunction()

slice_between(request_quit device_source
    "bool CRenderDevice::RequestQuit()"
    "bool CRenderDevice::CompleteQuit()"
    "CRenderDevice::RequestQuit")
require_source(request_quit "return m_quit_lifecycle.TryDesktopExit();"
    "desktop quit transitions directly to the process-exit state")
forbid_source(request_quit "Engine.Event.Defer(\"KERNEL:disconnect\")"
    "desktop quit performs gameplay disconnect teardown")
require_source(request_quit "Engine.Event.Defer(\"KERNEL:quit\")"
    "the in-game editor retains its orderly quit event")

slice_between(complete_quit device_source
    "bool CRenderDevice::CompleteQuit()"
    "void CRenderDevice::message_loop()"
    "CRenderDevice::CompleteQuit")
require_source(complete_quit "return m_quit_lifecycle.Complete();"
    "CompleteQuit delegates the idempotent completion transition")

slice_between(console_quit console_source
    "class CCC_Quit"
    "#ifdef DEBUG_MEMORY_MANAGER"
    "CCC_Quit")
require_source(console_quit "Device.RequestQuit()"
    "the console quit command uses Device.RequestQuit")
forbid_direct_kernel_events(console_quit "CCC_Quit")

slice_between(sdl_quit device_source
    "case xray::platform::PlatformEventType::QuitRequested:"
    "case xray::platform::PlatformEventType::FocusGained:"
    "SDL QuitRequested routing")
require_source(sdl_quit "RequestQuit()"
    "SDL QuitRequested uses Device.RequestQuit")
forbid_direct_kernel_events(sdl_quit "SDL QuitRequested")

slice_between(window_close wndproc_source
    "case WM_CLOSE:"
    "case WM_HOTKEY:"
    "WM_CLOSE routing")
require_source(window_close "RequestQuit()"
    "WM_CLOSE uses Device.RequestQuit")
forbid_direct_kernel_events(window_close "WM_CLOSE")

slice_between(quit_completion application_source
    "if (E == eQuit)"
    "else if (E == eStart)"
    "KERNEL:quit completion")
require_regex(quit_completion
    "if${ws}*\\(${ws}*!${ws}*Device\\.CompleteQuit${ws}*\\(${ws}*\\)${ws}*\\)${ws}*(return${ws}*;|\\{${ws}*return${ws}*;${ws}*\\})"
    "KERNEL:quit returns immediately when CompleteQuit rejects a duplicate")
slice_between(editor_completion quit_completion
    "#ifdef INGAME_EDITOR"
    "#endif // INGAME_EDITOR"
    "editor-only quit completion")
require_regex(editor_completion
    "if${ws}*\\(${ws}*Device\\.editor${ws}*\\(${ws}*\\)${ws}*\\)${ws}*PostQuitMessage${ws}*\\(${ws}*0${ws}*\\)"
    "PostQuitMessage is guarded by the editor check")
require_match_count(editor_completion
    "PostQuitMessage${ws}*\\(" 1
    "the editor completion block owns one Win32 quit call")

slice_between(message_loop device_source
    "void CRenderDevice::message_loop()"
    "void CRenderDevice::process_platform_events()"
    "CRenderDevice::message_loop")
require_source(message_loop "while (!m_quit_lifecycle.IsComplete())"
    "the SDL message loop terminates on completed quit lifecycle")
require_match_count(message_loop "m_quit_lifecycle\\.IsComplete${ws}*\\(" 2
    "the message loop checks completion before and after event draining")
require_order(message_loop
    "while (!m_quit_lifecycle.IsComplete())"
    "process_platform_events();"
    "the message loop drains platform events inside the lifecycle loop")
require_order(message_loop
    "process_platform_events();"
    "on_idle();"
    "the message loop processes quit events before the next idle tick")
substring_from(message_loop_body message_loop
    "while (!m_quit_lifecycle.IsComplete())"
    "message-loop body")
require_regex(message_loop_body
    "process_platform_events${ws}*\\(${ws}*\\)${ws}*;${ws}*if${ws}*\\(${ws}*m_quit_lifecycle\\.IsComplete${ws}*\\(${ws}*\\)${ws}*\\)${ws}*break${ws}*;"
    "desktop exit skips the next idle/render tick")
forbid_regex(message_loop_body "return${ws}*;"
    "the lifecycle loop bypasses completion with return")
forbid_regex(message_loop_body "continue${ws}*;"
    "the lifecycle loop bypasses idle processing with continue")

# The lifecycle is default-constructed once as device state and is never reset
# or recreated by Run/message_loop. Removing the three reviewed method calls
# must leave no lifecycle references in the complete device implementation.
set(device_lifecycle_residue "${device_source}")
string(REPLACE "m_quit_lifecycle.TryRequest()" "" device_lifecycle_residue "${device_lifecycle_residue}")
string(REPLACE "m_quit_lifecycle.TryDesktopExit()" "" device_lifecycle_residue "${device_lifecycle_residue}")
string(REPLACE "m_quit_lifecycle.Complete()" "" device_lifecycle_residue "${device_lifecycle_residue}")
string(REPLACE "m_quit_lifecycle.IsComplete()" "" device_lifecycle_residue "${device_lifecycle_residue}")
string(REPLACE "m_quit_lifecycle.IsDesktopExit()" "" device_lifecycle_residue "${device_lifecycle_residue}")
forbid_source(device_lifecycle_residue "m_quit_lifecycle"
    "device implementation resets, reassigns, or recreates the quit lifecycle")
require_source(device_header "xray::engine::QuitLifecycle m_quit_lifecycle;"
    "the device declares one default-constructed quit lifecycle")
require_match_count(device_header "m_quit_lifecycle" 1
    "the device header contains one lifecycle state")
slice_between(device_run device_source
    "void CRenderDevice::Run()"
    "u32 app_inactive_time"
    "CRenderDevice::Run")
require_source(device_run "message_loop();"
    "Run enters the lifecycle-controlled message loop")
require_order(device_run "message_loop();" "if (DesktopExitRequested())"
    "Run checks fast desktop exit immediately after the message loop")
require_order(device_run "if (DesktopExitRequested())" "seqAppEnd.Process(rp_AppEnd);"
    "desktop exit bypasses application-end teardown")
forbid_regex(device_run "\\*${ws}*this${ws}*="
    "Run reconstructs the render device and loses a pre-loop quit request")
forbid_regex(device_run "new${ws}*\\(${ws}*this${ws}*\\)"
    "Run reconstructs the render device and loses a pre-loop quit request")

substring_from(startup application_source
    "void Startup()"
    "Startup desktop-exit handoff")
require_order(startup "Device.Run();" "if (Device.DesktopExitRequested())"
    "Startup checks desktop exit immediately after Device.Run")
require_order(startup "if (Device.DesktopExitRequested())" "ExitToDesktop();"
    "Startup leaves through the desktop exit")
slice_between(desktop_exit application_source
    "void ExitToDesktop()"
    "void Startup()"
    "ExitToDesktop")
require_order(desktop_exit "Console->Execute(\"cfg_save\");" "std::_Exit(EXIT_SUCCESS);"
    "desktop exit saves configuration before process termination")
require_order(desktop_exit "Device.m_pRender->FinishWriting();" "std::_Exit(EXIT_SUCCESS);"
    "desktop exit waits for files that are being written")

# Scan every first-party engine implementation so no other entry point can
# bypass RequestQuit or reintroduce an unguarded Win32 loop termination.
file(GLOB_RECURSE engine_implementations
    "${XRAY_REPOSITORY_ROOT}/src/xrEngine/*.cpp")
set(all_engine_implementations "")
foreach(implementation IN LISTS engine_implementations)
    if(implementation MATCHES "[/\\\\](3rd[ ]party|[Gg]enerated)[/\\\\]")
        continue()
    endif()
    file(READ "${implementation}" implementation_source)
    string(APPEND all_engine_implementations "\n${implementation_source}")
endforeach()
require_match_count(all_engine_implementations
    "Engine${ws}*\\.${ws}*Event${ws}*\\.${ws}*Defer${ws}*\\(${ws}*\"KERNEL:quit\"" 1
    "only RequestQuit may defer KERNEL:quit")
require_match_count(all_engine_implementations
    "PostQuitMessage${ws}*\\(" 1
    "only the editor completion block may call PostQuitMessage")
