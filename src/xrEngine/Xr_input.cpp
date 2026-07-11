#include "stdafx.h"
#pragma hdrstop

#include "xr_input.h"
#include "IInputReceiver.h"
#include "Platform/SdlKeyboardTranslation.h"
//#include "../include/editor/ide.hpp"

CInput* pInput = NULL;
IInputReceiver dummyController;

ENGINE_API float psMouseSens = 1.f;
ENGINE_API float psMouseSensScale = 1.f;
ENGINE_API float psMouseSensVerticalK = 1.f;
ENGINE_API Flags32 psMouseInvert = {FALSE};

float stop_vibration_time = flt_max;

// demonized: configurable buffer sizes for mouse and kb
int MOUSEBUFFERSIZE = 1024;
// Compatibility-only console setting. SDL keyboard input has no DirectInput
// device buffer; the platform census owns eventual command removal.
int KEYBOARDBUFFERSIZE = 128;

static bool g_exclusive = false;

static void on_error_dialog(bool before)
{
#ifdef INGAME_EDITOR
    if (Device.editor())
        return;
#endif // #ifdef INGAME_EDITOR
	if (!pInput || !g_exclusive)
		return;

	if (before)
	{
		pInput->unacquire();
		return;
	}

	pInput->acquire(true);
}

xray::input::InputDispatchCallbacks const CInput::s_keyboard_dispatch_callbacks = {
	&CInput::publish_keyboard_state_callback,
	&CInput::dispatch_key_pressed_callback,
	&CInput::dispatch_key_released_callback,
	&CInput::dispatch_key_repeated_callback,
	&CInput::dispatch_key_held_callback,
	&CInput::dispatch_text_committed_callback,
	&CInput::dispatch_text_composition_callback,
	&CInput::report_ignored_text_input_callback,
	&CInput::segment_completed_callback,
	&CInput::wants_text_input_callback,
};

CInput::CInput(BOOL bExclusive, int deviceForInit)
{
	m_keyboard_dispatch_host = { this, &s_keyboard_dispatch_callbacks };
	g_exclusive = !!bExclusive;

	Log("Starting INPUT device...");

	pDI = NULL;
	pMouse = NULL;

	//=====================Mouse
	mouse_property.mouse_dt = 25;

	ZeroMemory(mouseState, sizeof(mouseState));
	ZeroMemory(KBState, sizeof(KBState));
	ZeroMemory(timeStamp, sizeof(timeStamp));
	ZeroMemory(timeSave, sizeof(timeStamp));
	ZeroMemory(offs, sizeof(offs));

	//===================== Dummy pack
	iCapture(&dummyController);

	if (!pDI)
		CHK_DX(DirectInput8Create(GetModuleHandle(NULL), DIRECTINPUT_VERSION, IID_IDirectInput8, (void**)&pDI, NULL));

	//. u32 mouse_input_flags = ((bExclusive)?DISCL_EXCLUSIVE:DISCL_NONEXCLUSIVE) | DISCL_FOREGROUND | DISCL_NOWINKEY,
	u32 mouse_input_flags = ((bExclusive) ? DISCL_EXCLUSIVE : DISCL_NONEXCLUSIVE) | DISCL_FOREGROUND | DISCL_NOWINKEY;

	// MOUSE
	if (deviceForInit & mouse_device_key)
		CHK_DX(CreateInputDevice(
		&pMouse, GUID_SysMouse, &c_dfDIMouse2,
		mouse_input_flags,
		MOUSEBUFFERSIZE));

	Debug.set_on_dialog(&on_error_dialog);

#ifdef ENGINE_BUILD
	Device.seqAppActivate.Add(this);
	Device.seqAppDeactivate.Add(this, REG_PRIORITY_HIGH);
	Device.seqFrame.Add(this, REG_PRIORITY_HIGH);
#endif
}

CInput::~CInput(void)
{
#ifdef ENGINE_BUILD
	Device.seqFrame.Remove(this);
	Device.seqAppDeactivate.Remove(this);
	Device.seqAppActivate.Remove(this);
#endif
	//_______________________

	// Unacquire and release the device's interfaces
	if (pMouse)
	{
		pMouse->Unacquire();
		_RELEASE(pMouse);
	}

	_SHOW_REF("Input: ", pDI);
	_RELEASE(pDI);
}

//-----------------------------------------------------------------------------
// Name: CreateInputDevice()
// Desc: Create a DirectInput device.
//-----------------------------------------------------------------------------
HRESULT CInput::CreateInputDevice(LPDIRECTINPUTDEVICE8* device, GUID guidDevice, const DIDATAFORMAT* pdidDataFormat,
                                  u32 dwFlags, u32 buf_size)
{
	// Obtain an interface to the input device
	//. CHK_DX( pDI->CreateDeviceEx( guidDevice, IID_IDirectInputDevice8, (void**)device, NULL ) );
	CHK_DX(pDI->CreateDevice(guidDevice, /*IID_IDirectInputDevice8,*/ device, NULL));

	// Set the device data format. Note: a data format specifies which
	// controls on a device we are interested in, and how they should be
	// reported.
	CHK_DX((*device)->SetDataFormat(pdidDataFormat));

	// Set the cooperativity level to let DirectInput know how this device
	// should interact with the system and with other DirectInput applications.
#ifdef INGAME_EDITOR
    if (!Device.editor())
#endif // #ifdef INGAME_EDITOR
	{
		HRESULT _hr = (*device)->SetCooperativeLevel(RDEVICE.m_hWnd, dwFlags);
		if (FAILED(_hr) && (_hr == E_NOTIMPL)) Msg("! INPUT: Can't set coop level. Emulation???");
		else
			R_CHK(_hr);
	}

	// setup the buffer size for the keyboard data
	DIPROPDWORD dipdw;
	dipdw.diph.dwSize = sizeof(DIPROPDWORD);
	dipdw.diph.dwHeaderSize = sizeof(DIPROPHEADER);
	dipdw.diph.dwObj = 0;
	dipdw.diph.dwHow = DIPH_DEVICE;
	dipdw.dwData = buf_size;

	CHK_DX((*device)->SetProperty(DIPROP_BUFFERSIZE, &dipdw.diph));

	return S_OK;
}

//-----------------------------------------------------------------------

void CInput::SetAllAcquire(BOOL bAcquire)
{
	if (pMouse) bAcquire ? pMouse->Acquire() : pMouse->Unacquire();
}

void CInput::SetMouseAcquire(BOOL bAcquire)
{
	if (pMouse) bAcquire ? pMouse->Acquire() : pMouse->Unacquire();
}

void CInput::SetKBDAcquire(BOOL bAcquire)
{
	// Source compatibility only; SDL owns the active keyboard backend.
	(void)bAcquire;
}

//-----------------------------------------------------------------------

void CInput::publish_keyboard_state_callback(void* context, xray::input::InputFrame const& frame)
{
	CInput* input = static_cast<CInput*>(context);
	ZeroMemory(input->KBState, sizeof(input->KBState));
	for (xray::input::PhysicalKey key : frame.held_keys())
		input->KBState[xray::input::legacy_key_code(key)] = TRUE;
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
		SetAllAcquire(true);
		clear_legacy_mouse_state();
		break;
	case LifecycleAction::Deactivate:
		if (receiver)
			receiver->IR_OnDeactivate();
		SetAllAcquire(false);
		clear_legacy_mouse_state();
		break;
	case LifecycleAction::DeactivateSoft:
		if (receiver)
			receiver->IR_OnDeactivate();
		clear_legacy_mouse_state();
		break;
	}
}

void CInput::clear_legacy_mouse_state()
{
	ZeroMemory(mouseState, sizeof(mouseState));
	ZeroMemory(timeStamp, sizeof(timeStamp));
	ZeroMemory(timeSave, sizeof(timeSave));
	ZeroMemory(offs, sizeof(offs));
}

void CInput::QueuePlatformInput(xray::input::InputEvent const& event)
{
	m_keyboard_dispatcher.push(event);
}

void CInput::InputFocusLost()
{
	m_keyboard_dispatcher.push(xray::input::InputEvent::focus_lost());
}

void CInput::InputReleaseAll()
{
	m_keyboard_dispatcher.push(xray::input::InputEvent::release_all());
}

void CInput::InputBoundary()
{
	m_keyboard_dispatcher.boundary();
}

void CInput::InputFocusGained()
{
	m_keyboard_dispatcher.push(xray::input::InputEvent::focus_gained());
}

void CInput::BeginInputFrame()
{
#ifndef _EDITOR
	m_keyboard_dispatcher.begin_frame(Device.dwPrecacheFrame == 0);
#else
	m_keyboard_dispatcher.begin_frame(true);
#endif
}

void CInput::FlushInputBoundary()
{
	m_keyboard_dispatcher.flush(m_keyboard_dispatch_host);
}

void CInput::EndInputFrame()
{
	m_keyboard_dispatcher.end_frame(m_keyboard_dispatch_host);
}

bool CInput::WantsTextInput() const
{
	return m_keyboard_dispatcher.wants_text_input(m_keyboard_dispatch_host);
}

void CInput::resetMouseState()
{
	for (int i = 0; i < COUNT_MOUSE_BUTTONS; i++) {
		mouseState[i] = 0;
	}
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

#define MOUSE_1 (0xED + 100)
#define MOUSE_8 (0xED + 107)

BOOL CInput::iGetAsyncKeyState(int dik)
{
	if (dik < COUNT_KB_BUTTONS)
		return !!KBState[dik];
	else if (dik >= MOUSE_1 && dik <= MOUSE_8)
	{
		int mk = dik - MOUSE_1;
		return iGetAsyncBtnState(mk);
	}
	else
		return FALSE; //unknown key ???
}

BOOL CInput::iGetAsyncBtnState(int btn)
{
	if ((btn == 0 || btn == 1) && !!GetSystemMetrics(SM_SWAPBUTTON))
		btn = btn == 0 ? 1 : 0;
	return !!mouseState[btn];
}

void CInput::MouseUpdate()
{
	HRESULT hr;
	DWORD dwElements = MOUSEBUFFERSIZE;
	auto od = std::make_unique<DIDEVICEOBJECTDATA[]>(MOUSEBUFFERSIZE);

	VERIFY(pMouse);

	hr = pMouse->GetDeviceData(sizeof(DIDEVICEOBJECTDATA), &od[0], &dwElements, 0);
	if ((hr == DIERR_INPUTLOST) || (hr == DIERR_NOTACQUIRED))
	{
		hr = pMouse->Acquire();
		if (hr != S_OK) return;
		hr = pMouse->GetDeviceData(sizeof(DIDEVICEOBJECTDATA), &od[0], &dwElements, 0);
		if (hr != S_OK) return;
	};

#ifndef _EDITOR
	if (Device.dwPrecacheFrame)
		return;
#endif
	BOOL mouse_prev[COUNT_MOUSE_BUTTONS];

	mouse_prev[0] = mouseState[0];
	mouse_prev[1] = mouseState[1];
	mouse_prev[2] = mouseState[2];
	mouse_prev[3] = mouseState[3];
	mouse_prev[4] = mouseState[4];
	mouse_prev[5] = mouseState[5];
	mouse_prev[6] = mouseState[6];
	mouse_prev[7] = mouseState[7];

	bool bSwitched = !!GetSystemMetrics(SM_SWAPBUTTON);

	offs[0] = offs[1] = offs[2] = 0;
	for (u32 i = 0; i < dwElements; i++)
	{
		switch (od[i].dwOfs)
		{
		case DIMOFS_X:
			offs[0] += od[i].dwData;
			timeStamp[0] = od[i].dwTimeStamp;
			break;
		case DIMOFS_Y:
			offs[1] += od[i].dwData;
			timeStamp[1] = od[i].dwTimeStamp;
			break;
		case DIMOFS_Z:
			offs[2] += od[i].dwData;
			timeStamp[2] = od[i].dwTimeStamp;
			break;
		case DIMOFS_BUTTON0:
			if (od[i].dwData & 0x80)
			{
				mouseState[0] = TRUE;
				cbStack.back()->IR_OnMousePress(bSwitched ? 1 : 0);
			}
			if (!(od[i].dwData & 0x80))
			{
				mouseState[0] = FALSE;
				cbStack.back()->IR_OnMouseRelease(bSwitched ? 1 : 0);
			}
			break;
		case DIMOFS_BUTTON1:
			if (od[i].dwData & 0x80)
			{
				mouseState[1] = TRUE;
				cbStack.back()->IR_OnMousePress(bSwitched ? 0 : 1);
			}
			if (!(od[i].dwData & 0x80))
			{
				mouseState[1] = FALSE;
				cbStack.back()->IR_OnMouseRelease(bSwitched ? 0 : 1);
			}
			break;
		case DIMOFS_BUTTON2:
			if (od[i].dwData & 0x80)
			{
				mouseState[2] = TRUE;
				cbStack.back()->IR_OnMousePress(2);
			}
			if (!(od[i].dwData & 0x80))
			{
				mouseState[2] = FALSE;
				cbStack.back()->IR_OnMouseRelease(2);
			}
			break;
		case DIMOFS_BUTTON3:
			if (od[i].dwData & 0x80)
			{
				mouseState[3] = TRUE;
				cbStack.back()->IR_OnMousePress(3);
			}
			if (!(od[i].dwData & 0x80))
			{
				mouseState[3] = FALSE;
				cbStack.back()->IR_OnMouseRelease(3);
			}
			break;
		case DIMOFS_BUTTON4:
			if (od[i].dwData & 0x80)
			{
				mouseState[4] = TRUE;
				cbStack.back()->IR_OnMousePress(4);
			}
			if (!(od[i].dwData & 0x80))
			{
				mouseState[4] = FALSE;
				cbStack.back()->IR_OnMouseRelease(4);
			}
			break;
		case DIMOFS_BUTTON5:
			if (od[i].dwData & 0x80)
			{
				mouseState[5] = TRUE;
				cbStack.back()->IR_OnMousePress(5);
			}
			if (!(od[i].dwData & 0x80))
			{
				mouseState[5] = FALSE;
				cbStack.back()->IR_OnMouseRelease(5);
			}
			break;
		case DIMOFS_BUTTON6:
			if (od[i].dwData & 0x80)
			{
				mouseState[6] = TRUE;
				cbStack.back()->IR_OnMousePress(6);
			}
			if (!(od[i].dwData & 0x80))
			{
				mouseState[6] = FALSE;
				cbStack.back()->IR_OnMouseRelease(6);
			}
			break;
		case DIMOFS_BUTTON7:
			if (od[i].dwData & 0x80)
			{
				mouseState[7] = TRUE;
				cbStack.back()->IR_OnMousePress(7);
			}
			if (!(od[i].dwData & 0x80))
			{
				mouseState[7] = FALSE;
				cbStack.back()->IR_OnMouseRelease(7);
			}
			break;
		}
	}

	if (mouseState[0] && mouse_prev[0])
	{
		cbStack.back()->IR_OnMouseHold(bSwitched ? 1 : 0);
	}

	if (mouseState[1] && mouse_prev[1])
	{
		cbStack.back()->IR_OnMouseHold(bSwitched ? 0 : 1);
	}

	if (mouseState[2] && mouse_prev[2])
	{
		cbStack.back()->IR_OnMouseHold(2);
	}

	if (mouseState[3] && mouse_prev[3])
	{
		cbStack.back()->IR_OnMouseHold(3);
	}

	if (mouseState[4] && mouse_prev[4])
	{
		cbStack.back()->IR_OnMouseHold(4);
	}

	if (mouseState[5] && mouse_prev[5])
	{
		cbStack.back()->IR_OnMouseHold(5);
	}

	if (mouseState[6] && mouse_prev[6])
	{
		cbStack.back()->IR_OnMouseHold(6);
	}

	if (mouseState[7] && mouse_prev[7])
	{
		cbStack.back()->IR_OnMouseHold(7);
	}

	if (dwElements)
	{
		if (offs[0] || offs[1]) cbStack.back()->IR_OnMouseMove(offs[0], offs[1]);
		if (offs[2]) cbStack.back()->IR_OnMouseWheel(offs[2]);
	}
	else
	{
		if (timeStamp[1] && ((dwCurTime - timeStamp[1]) >= mouse_property.mouse_dt)) cbStack
		                                                                             .back()->IR_OnMouseStop(
			                                                                             DIMOFS_Y, timeStamp[1] = 0);
		if (timeStamp[0] && ((dwCurTime - timeStamp[0]) >= mouse_property.mouse_dt)) cbStack
		                                                                             .back()->IR_OnMouseStop(
			                                                                             DIMOFS_X, timeStamp[0] = 0);
	}
}

//-------------------------------------------------------
void CInput::iCapture(IInputReceiver* p)
{
	VERIFY(p);
	if (pMouse) MouseUpdate();

	// change focus
	if (!cbStack.empty())
		cbStack.back()->IR_OnDeactivate();
	cbStack.push_back(p);
	cbStack.back()->IR_OnActivate();

	// prepare for _new_ controller
	ZeroMemory(timeStamp, sizeof(timeStamp));
	ZeroMemory(timeSave, sizeof(timeStamp));
	ZeroMemory(offs, sizeof(offs));
}

void CInput::iRelease(IInputReceiver* p)
{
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
}

void CInput::OnAppActivate(void)
{
	bool const local_frame = !m_keyboard_dispatcher.frame_open();
	if (local_frame)
		BeginInputFrame();
	xray::input::InputSegmentCompletion const completion =
		queue_lifecycle_action(LifecycleAction::Activate);
	m_keyboard_dispatcher.push(xray::input::InputEvent::focus_gained(), completion);
	FlushInputBoundary();
	if (local_frame)
		EndInputFrame();
}

void CInput::OnAppDeactivate(void)
{
	bool const local_frame = !m_keyboard_dispatcher.frame_open();
	if (local_frame)
		BeginInputFrame();
	xray::input::InputSegmentCompletion const completion =
		queue_lifecycle_action(LifecycleAction::Deactivate);
	m_keyboard_dispatcher.push(xray::input::InputEvent::focus_lost(), completion);
	FlushInputBoundary();
	if (local_frame)
		EndInputFrame();
}

void CInput::DeactivateSoft()
{
	bool const local_frame = !m_keyboard_dispatcher.frame_open();
	if (local_frame)
		BeginInputFrame();
	xray::input::InputSegmentCompletion const completion =
		queue_lifecycle_action(LifecycleAction::DeactivateSoft);
	m_keyboard_dispatcher.push(xray::input::InputEvent::release_all(), completion);
	FlushInputBoundary();
	if (local_frame)
		EndInputFrame();
}

void CInput::OnFrame(void)
{
	RDEVICE.Statistic->Input.Begin();
	dwCurTime = RDEVICE.TimerAsync_MMT();
	if (pMouse) MouseUpdate();
	RDEVICE.Statistic->Input.End();
}

IInputReceiver* CInput::CurrentIR()
{
	if (cbStack.size())
		return cbStack.back();
	else
		return NULL;
}

void CInput::unacquire()
{
	if (pMouse) pMouse->Unacquire();
}

void CInput::acquire(const bool& exclusive)
{
	pMouse->SetCooperativeLevel(
#ifdef INGAME_EDITOR
        Device.editor() ? Device.editor()->main_handle() :
#endif // #ifdef INGAME_EDITOR
		RDEVICE.m_hWnd,
		(exclusive ? DISCL_EXCLUSIVE : DISCL_NONEXCLUSIVE) | DISCL_FOREGROUND | DISCL_NOWINKEY
	);
	pMouse->Acquire();
}

void CInput::exclusive_mode(const bool& exclusive)
{
	g_exclusive = exclusive;
	unacquire();
	acquire(exclusive);
}

bool CInput::get_exclusive_mode()
{
	return g_exclusive;
}

void CInput::feedback(u16 s1, u16 s2, float time)
{
	stop_vibration_time = RDEVICE.fTimeGlobal + time;
#ifndef _EDITOR
	//. set_vibration (s1, s2);
#endif
}
