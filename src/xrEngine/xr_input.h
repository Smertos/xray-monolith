#ifndef __XR_INPUT__
#define __XR_INPUT__

#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>
#include "../xrInputSystem/InputDispatcher.h"
#include <deque>

class ENGINE_API IInputReceiver;

//\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\
//описание класса
const int mouse_device_key = 1;
// Compatibility flags retained for existing construction call sites. SDL owns
// keyboard input; only the DirectInput mouse bit creates a device.
const int keyboard_device_key = 2;
const int all_device_key = mouse_device_key | keyboard_device_key;
const int default_key = mouse_device_key | keyboard_device_key;

class ENGINE_API CInput
#ifndef M_BORLAND
	:
	public pureFrame,
	public pureAppActivate,
	public pureAppDeactivate
#endif
{
public:
	enum
	{
		COUNT_MOUSE_BUTTONS = 8,
		COUNT_MOUSE_AXIS = 3,
		COUNT_KB_BUTTONS = 256
	};

	struct sxr_mouse
	{
		DIDEVCAPS capabilities;
		DIDEVICEINSTANCE deviceInfo;
		DIDEVICEOBJECTINSTANCE objectInfo;
		u32 mouse_dt;
	};

	struct sxr_key
	{
		// Public source-compatibility shape only; there is no active DirectInput
		// keyboard device. The platform census owns eventual removal.
		DIDEVCAPS capabilities;
		DIDEVICEINSTANCE deviceInfo;
		DIDEVICEOBJECTINSTANCE objectInfo;
	};

private:
	BENCH_SEC_SCRAMBLEMEMBER1
	LPDIRECTINPUT8 pDI; // The DInput object
	LPDIRECTINPUTDEVICE8 pMouse; // The DIDevice7 interface
	//----------------------
	u32 timeStamp[COUNT_MOUSE_AXIS];
	u32 timeSave[COUNT_MOUSE_AXIS];
	int offs[COUNT_MOUSE_AXIS];
	BOOL mouseState[COUNT_MOUSE_BUTTONS];

	//----------------------
	BOOL KBState[COUNT_KB_BUTTONS];
	xray::input::InputDispatcher m_keyboard_dispatcher;
	xray::input::InputDispatchHost m_keyboard_dispatch_host;

	enum class LifecycleAction
	{
		Activate,
		Deactivate,
		DeactivateSoft,
	};
	struct PendingLifecycleAction
	{
		xray::input::InputSegmentCompletion completion;
		LifecycleAction action;
	};
	std::deque<PendingLifecycleAction> m_pending_lifecycle_actions;
	xray::input::InputSegmentCompletion m_next_lifecycle_completion = 1;

	HRESULT CreateInputDevice(LPDIRECTINPUTDEVICE8* device, GUID guidDevice,
	                          const DIDATAFORMAT* pdidDataFormat, u32 dwFlags,
	                          u32 buf_size);

	// xr_stack<IInputReceiver*> cbStack;
	xr_vector<IInputReceiver*> cbStack;

	void MouseUpdate();

	static xray::input::InputDispatchCallbacks const s_keyboard_dispatch_callbacks;
	static void publish_keyboard_state_callback(void* context, xray::input::InputFrame const& frame);
	static void dispatch_key_pressed_callback(void* context, xray::input::LegacyKeyCode key);
	static void dispatch_key_released_callback(void* context, xray::input::LegacyKeyCode key);
	static void dispatch_key_repeated_callback(void* context, xray::input::LegacyKeyCode key);
	static void dispatch_key_held_callback(void* context, xray::input::LegacyKeyCode key);
	static void dispatch_text_committed_callback(void* context, std::string const& text);
	static void dispatch_text_composition_callback(void* context, std::string const& text,
		std::int32_t selection_start_codepoints, std::int32_t selection_length_codepoints);
	static void report_ignored_text_input_callback(void* context);
	static void segment_completed_callback(
		void* context, xray::input::InputSegmentCompletion completion);
	static bool wants_text_input_callback(void* context);

	xray::input::InputSegmentCompletion queue_lifecycle_action(LifecycleAction action);
	void complete_lifecycle_action(xray::input::InputSegmentCompletion completion);
	void clear_legacy_mouse_state();

public:
	void resetMouseState();
	sxr_mouse mouse_property;
	// Retained public source-compatibility field; not populated by SDL input.
	sxr_key key_property;
	u32 dwCurTime;

	void SetAllAcquire(BOOL bAcquire = TRUE);
	void SetMouseAcquire(BOOL bAcquire);
	void SetKBDAcquire(BOOL bAcquire);

	void iCapture(IInputReceiver* pc);
	void iRelease(IInputReceiver* pc);
	BOOL iGetAsyncKeyState(int dik);
	BOOL iGetAsyncBtnState(int btn);
	void iGetLastMouseDelta(Ivector2& p) { p.set(offs[0], offs[1]); }

	CInput(BOOL bExclusive = true, int deviceForInit = default_key);
	~CInput();

	virtual void _BCL OnFrame(void);
	virtual void OnAppActivate(void);
	virtual void OnAppDeactivate(void);
	void DeactivateSoft();

	IInputReceiver* CurrentIR();
	void QueuePlatformInput(xray::input::InputEvent const& event);
	void InputBoundary();
	void InputFocusLost();
	void InputReleaseAll();
	void InputFocusGained();
	void BeginInputFrame();
	void FlushInputBoundary();
	void EndInputFrame();
	bool WantsTextInput() const;

public:
	void exclusive_mode(const bool& exclusive);
	bool get_exclusive_mode();
	void unacquire();
	void acquire(const bool& exclusive);
	bool get_dik_name(int dik, LPSTR dest, int dest_sz);

	void feedback(u16 s1, u16 s2, float time);
};

extern ENGINE_API CInput* pInput;

#endif //__XR_INPUT__
