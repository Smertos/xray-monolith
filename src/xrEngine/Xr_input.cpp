#ifdef XR_MODULES
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_scancode.h>
#include "xrModules.h"
#include "macros/imgui.h"
import std.compat;
import xr.cdb2;
import xr.core;
import xr.engine.pure2;
import xr.engine2;
import xr.engine25;
#endif
#ifndef XR_MODULES
#include "stdafx.h"
#endif
#pragma hdrstop

#ifndef XR_MODULES
#include "xr_input.h"
#include "IInputReceiver.h"
#include "Platform/SdlKeyboardTranslation.h"
#endif
//#include "../include/editor/ide.hpp"

CInput* pInput = NULL;
IInputReceiver dummyController;

ENGINE_API float psMouseSens = 1.f;
ENGINE_API float psMouseSensScale = 1.f;
ENGINE_API float psMouseSensVerticalK = 1.f;
ENGINE_API Flags32 psMouseInvert = {FALSE};

float stop_vibration_time = flt_max;

xray::input::InputDispatchCallbacks const CInput::s_input_dispatch_callbacks = {
	&CInput::publish_input_state_callback,
	&CInput::dispatch_key_pressed_callback,
	&CInput::dispatch_key_released_callback,
	&CInput::dispatch_key_repeated_callback,
	&CInput::dispatch_key_held_callback,
	&CInput::dispatch_text_committed_callback,
	&CInput::dispatch_text_composition_callback,
	&CInput::report_ignored_text_input_callback,
	&CInput::segment_completed_callback,
	&CInput::wants_text_input_callback,
	&CInput::dispatch_mouse_pressed_callback,
	&CInput::dispatch_mouse_released_callback,
	&CInput::dispatch_mouse_held_callback,
	&CInput::dispatch_mouse_moved_callback,
	&CInput::dispatch_mouse_wheel_callback,
	&CInput::dispatch_mouse_stopped_callback,
	&CInput::monotonic_time_ms_callback,
};

CInput::CInput()
{
	m_input_dispatch_host = { this, &s_input_dispatch_callbacks };

	Log("Starting INPUT device...");

	ZeroMemory(mouseState, sizeof(mouseState));
	ZeroMemory(KBState, sizeof(KBState));
	ZeroMemory(offs, sizeof(offs));

	//===================== Dummy pack
	iCapture(&dummyController);

#ifdef ENGINE_BUILD
	Device.seqAppActivate.Add(this);
	Device.seqAppDeactivate.Add(this, REG_PRIORITY_HIGH);
#endif
}

CInput::~CInput(void)
{
#ifdef ENGINE_BUILD
	Device.seqAppDeactivate.Remove(this);
	Device.seqAppActivate.Remove(this);
#endif
}

//-----------------------------------------------------------------------

void CInput::publish_input_state_callback(void* context, xray::input::InputFrame const& frame)
{
	CInput* input = static_cast<CInput*>(context);
	input->m_num_lock_enabled = frame.num_lock_enabled();
	ZeroMemory(input->KBState, sizeof(input->KBState));
	for (xray::input::PhysicalKey key : frame.held_keys())
		input->KBState[xray::input::legacy_key_code(key)] = TRUE;
	ZeroMemory(input->mouseState, sizeof(input->mouseState));
	for (xray::input::MouseButton button : frame.held_mouse_buttons())
		input->mouseState[button] = TRUE;
	input->offs[2] = frame.mouse_wheel_delta();
}

void CInput::dispatch_key_pressed_callback(void* context, xray::input::LegacyKeyCode key)
{
	if (IInputReceiver* receiver = static_cast<CInput*>(context)->CurrentIR())
		receiver->IR_OnKeyboardPress(key);
}

void CInput::dispatch_key_released_callback(void* context, xray::input::LegacyKeyCode key)
{
	if (IInputReceiver* receiver = static_cast<CInput*>(context)->CurrentIR())
		receiver->IR_OnKeyboardRelease(key);
}

void CInput::dispatch_key_repeated_callback(void* context, xray::input::LegacyKeyCode key)
{
	if (IInputReceiver* receiver = static_cast<CInput*>(context)->CurrentIR())
		receiver->IR_OnKeyboardRepeat(key);
}

void CInput::dispatch_key_held_callback(void* context, xray::input::LegacyKeyCode key)
{
	if (IInputReceiver* receiver = static_cast<CInput*>(context)->CurrentIR())
		receiver->IR_OnKeyboardHold(key);
}

void CInput::dispatch_text_committed_callback(void* context, std::string const& text)
{
	// Pin one receiver across the ownership check and delivery. A callback may
	// mutate the receiver stack, but it cannot retarget this commit midway.
	IInputReceiver* receiver = static_cast<CInput*>(context)->CurrentIR();
	if (receiver && receiver->IR_WantsTextInput())
		receiver->IR_OnTextInput(text.c_str());
}

void CInput::dispatch_text_composition_callback(
	void* context, std::string const& text, std::int32_t selection_start_codepoints,
	std::int32_t selection_length_codepoints)
{
	IInputReceiver* receiver = static_cast<CInput*>(context)->CurrentIR();
	if (receiver && receiver->IR_WantsTextInput())
		receiver->IR_OnTextComposition(
			text.c_str(), selection_start_codepoints, selection_length_codepoints);
}

void CInput::report_ignored_text_input_callback(void*)
{
	Msg("! Ignoring SDL text input while the application is unfocused");
}

void CInput::dispatch_mouse_pressed_callback(void* context, xray::input::MouseButton button)
{
	if (IInputReceiver* receiver = static_cast<CInput*>(context)->CurrentIR())
		receiver->IR_OnMousePress(button);
}

void CInput::dispatch_mouse_released_callback(void* context, xray::input::MouseButton button)
{
	if (IInputReceiver* receiver = static_cast<CInput*>(context)->CurrentIR())
		receiver->IR_OnMouseRelease(button);
}

void CInput::dispatch_mouse_held_callback(void* context, xray::input::MouseButton button)
{
	if (IInputReceiver* receiver = static_cast<CInput*>(context)->CurrentIR())
		receiver->IR_OnMouseHold(button);
}

void CInput::dispatch_mouse_moved_callback(void* context, std::int32_t x, std::int32_t y)
{
	CInput* input = static_cast<CInput*>(context);
	input->offs[0] += x;
	input->offs[1] += y;
	if (IInputReceiver* receiver = input->CurrentIR())
		receiver->IR_OnMouseMove(x, y);
}

void CInput::dispatch_mouse_wheel_callback(void* context, std::int32_t delta)
{
	if (IInputReceiver* receiver = static_cast<CInput*>(context)->CurrentIR())
		receiver->IR_OnMouseWheel(delta);
}

void CInput::dispatch_mouse_stopped_callback(void* context, xray::input::MouseAxis axis)
{
	if (IInputReceiver* receiver = static_cast<CInput*>(context)->CurrentIR())
		receiver->IR_OnMouseStop(axis == xray::input::MouseAxis::X ? DIMOFS_X : DIMOFS_Y, 0);
}

std::uint64_t CInput::monotonic_time_ms_callback(void*)
{
	return RDEVICE.TimerAsync_MMT();
}

bool CInput::wants_text_input_callback(void* context)
{
	IInputReceiver* receiver = static_cast<CInput*>(context)->CurrentIR();
	return receiver && receiver->IR_WantsTextInput();
}

xray::input::InputSegmentCompletion CInput::queue_lifecycle_action(LifecycleAction action)
{
	xray::input::InputSegmentCompletion const completion = m_next_lifecycle_completion++;
	if (m_next_lifecycle_completion == xray::input::kNoInputSegmentCompletion)
		++m_next_lifecycle_completion;
	m_pending_lifecycle_actions.push_back({ completion, action });
	return completion;
}

void CInput::segment_completed_callback(
	void* context, xray::input::InputSegmentCompletion completion)
{
	static_cast<CInput*>(context)->complete_lifecycle_action(completion);
}

void CInput::complete_lifecycle_action(xray::input::InputSegmentCompletion completion)
{
	VERIFY(!m_pending_lifecycle_actions.empty());
	if (m_pending_lifecycle_actions.empty())
		return;
	VERIFY(m_pending_lifecycle_actions.front().completion == completion);
	if (m_pending_lifecycle_actions.front().completion != completion)
		return;

	LifecycleAction const action = m_pending_lifecycle_actions.front().action;
	m_pending_lifecycle_actions.pop_front();

	// Pop before invoking engine callbacks: they may queue and synchronously
	// drain another lifecycle segment through this same completion path.
	IInputReceiver* receiver = CurrentIR();
	switch (action)
	{
	case LifecycleAction::Activate:
		if (receiver)
			receiver->IR_OnActivate();
		clear_legacy_mouse_state();
		ApplyCurrentReceiverCursorMode();
		break;
	case LifecycleAction::Deactivate:
		if (receiver)
			receiver->IR_OnDeactivate();
		clear_legacy_mouse_state();
		ApplyCurrentReceiverCursorMode();
		break;
	case LifecycleAction::DeactivateSoft:
		if (receiver)
			receiver->IR_OnDeactivate();
		clear_legacy_mouse_state();
		ApplyCurrentReceiverCursorMode();
		break;
	}
}

void CInput::clear_legacy_mouse_state()
{
	ZeroMemory(mouseState, sizeof(mouseState));
	ZeroMemory(offs, sizeof(offs));
}

void CInput::QueuePlatformInput(xray::input::InputEvent const& event)
{
	m_input_dispatcher.push(event);
}

void CInput::InputFocusLost()
{
	m_input_dispatcher.push(xray::input::InputEvent::focus_lost());
}

void CInput::InputReleaseAll()
{
	m_input_dispatcher.push(xray::input::InputEvent::release_all());
}

void CInput::InputBoundary()
{
	m_input_dispatcher.boundary();
}

void CInput::InputFocusGained()
{
	m_input_dispatcher.push(xray::input::InputEvent::focus_gained());
}

void CInput::BeginInputFrame()
{
	ZeroMemory(offs, sizeof(offs));
	m_input_dispatcher.begin_frame(Device.dwPrecacheFrame == 0);
}

void CInput::FlushInputBoundary()
{
	m_input_dispatcher.flush(m_input_dispatch_host);
}

void CInput::EndInputFrame()
{
	m_input_dispatcher.end_frame(m_input_dispatch_host);
}

bool CInput::WantsTextInput() const
{
	return m_input_dispatcher.wants_text_input(m_input_dispatch_host);
}

void CInput::resetMouseState()
{
	bool const local_frame = !m_input_dispatcher.frame_open();
	if (local_frame)
		BeginInputFrame();
	for (xray::input::MouseButton button = 0; button < COUNT_MOUSE_BUTTONS; ++button)
	{
		if (mouseState[button])
			m_input_dispatcher.push(xray::input::InputEvent::mouse_button_released(button));
	}
	InputBoundary();
	FlushInputBoundary();
	if (local_frame)
		EndInputFrame();
}

bool CInput::get_dik_name(int dik, LPSTR dest_str, int dest_sz)
{
	if (dest_sz <= 0)
		return false;
	bool const found = xray::platform::detail::stable_sdl_key_name(
		static_cast<xray::input::LegacyKeyCode>(dik), dest_str, static_cast<std::size_t>(dest_sz));
	if (!found)
		Msg("~ No exact SDL physical name for legacy DIK 0x%02x; keeping persisted key name", dik);
	return found;
}

BOOL CInput::iGetAsyncKeyState(int dik)
{
	if (xray::input::is_legacy_async_keyboard_code(dik))
		return !!KBState[dik];

	int const mouse_button = xray::input::legacy_async_mouse_button_index(dik);
	return mouse_button >= 0 ? iGetAsyncBtnState(mouse_button) : FALSE;
}

BOOL CInput::iGetAsyncBtnState(int btn)
{
	return btn >= 0 && btn < COUNT_MOUSE_BUTTONS && !!mouseState[btn];
}

//-------------------------------------------------------
void CInput::iCapture(IInputReceiver* p)
{
	VERIFY(p);
	if (m_input_dispatcher.frame_open())
	{
		InputBoundary();
		FlushInputBoundary();
	}
	m_input_dispatcher.receiver_transition();

	// change focus
	if (!cbStack.empty())
		cbStack.back()->IR_OnDeactivate();
	cbStack.push_back(p);
	cbStack.back()->IR_OnActivate();
	ApplyCurrentReceiverCursorMode();

	// prepare for _new_ controller
	ZeroMemory(offs, sizeof(offs));
}

void CInput::iRelease(IInputReceiver* p)
{
	if (m_input_dispatcher.frame_open())
	{
		InputBoundary();
		FlushInputBoundary();
	}
	m_input_dispatcher.receiver_transition();
	if (p == cbStack.back())
	{
		cbStack.back()->IR_OnDeactivate();
		cbStack.pop_back();
		IInputReceiver* ir = cbStack.back();
		ir->IR_OnActivate();
	}
	else
	{
		// we are not topmost receiver, so remove the nearest one
		u32 cnt = cbStack.size();
		for (; cnt > 0; --cnt)
			if (cbStack[cnt - 1] == p)
			{
				xr_vector<IInputReceiver*>::iterator it = cbStack.begin();
				std::advance(it, cnt - 1);
				cbStack.erase(it);
				break;
			}
	}
	ApplyCurrentReceiverCursorMode();
}

void CInput::ApplyCurrentReceiverCursorMode()
{
	Device.SetCursorMode(CurrentCursorMode());
}

xray::platform::CursorMode CInput::CurrentCursorMode() const
{
	if (m_ui_cursor_active)
		return xray::platform::CursorMode::ConfinedToWindow;
	IInputReceiver* receiver = cbStack.empty() ? nullptr : cbStack.back();
	return receiver && receiver->IR_WantsRelativeMouse() ? xray::platform::CursorMode::Relative :
		xray::platform::CursorMode::ConfinedToWindow;
}

void CInput::SetUICursorActive(bool active)
{
	m_ui_cursor_active = active;
	ApplyCurrentReceiverCursorMode();
}

void CInput::OnAppActivate(void)
{
	bool const local_frame = !m_input_dispatcher.frame_open();
	if (local_frame)
		BeginInputFrame();
	xray::input::InputSegmentCompletion const completion =
		queue_lifecycle_action(LifecycleAction::Activate);
	m_input_dispatcher.push(xray::input::InputEvent::focus_gained(), completion);
	FlushInputBoundary();
	if (local_frame)
		EndInputFrame();
}

void CInput::OnAppDeactivate(void)
{
	bool const local_frame = !m_input_dispatcher.frame_open();
	if (local_frame)
		BeginInputFrame();
	xray::input::InputSegmentCompletion const completion =
		queue_lifecycle_action(LifecycleAction::Deactivate);
	m_input_dispatcher.push(xray::input::InputEvent::focus_lost(), completion);
	FlushInputBoundary();
	if (local_frame)
		EndInputFrame();
}

void CInput::DeactivateSoft()
{
	bool const local_frame = !m_input_dispatcher.frame_open();
	if (local_frame)
		BeginInputFrame();
	xray::input::InputSegmentCompletion const completion =
		queue_lifecycle_action(LifecycleAction::DeactivateSoft);
	m_input_dispatcher.push(xray::input::InputEvent::release_all(), completion);
	FlushInputBoundary();
	if (local_frame)
		EndInputFrame();
}

IInputReceiver* CInput::CurrentIR()
{
	if (cbStack.size())
		return cbStack.back();
	else
		return NULL;
}

void CInput::feedback(u16 s1, u16 s2, float time)
{
	stop_vibration_time = RDEVICE.fTimeGlobal + time;
	//. set_vibration (s1, s2);
}
