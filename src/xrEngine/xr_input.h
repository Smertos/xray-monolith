#ifndef __XR_INPUT__
#define __XR_INPUT__

#include "../xrInputSystem/InputDispatcher.h"
#include "../xrInputContract/InputCodes.h"
#include <deque>

class ENGINE_API IInputReceiver;

//\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\
//описание класса
const int mouse_device_key = 1;
// Compatibility flags retained for existing construction call sites. SDL owns
// every active input device.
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

private:
	BENCH_SEC_SCRAMBLEMEMBER1
	int offs[COUNT_MOUSE_AXIS];
	BOOL mouseState[COUNT_MOUSE_BUTTONS];

	//----------------------
	BOOL KBState[COUNT_KB_BUTTONS];
	bool m_num_lock_enabled = false;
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
	bool m_ui_cursor_active = false;

	// xr_stack<IInputReceiver*> cbStack;
	xr_vector<IInputReceiver*> cbStack;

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
	static void dispatch_mouse_pressed_callback(void* context, xray::input::MouseButton button);
	static void dispatch_mouse_released_callback(void* context, xray::input::MouseButton button);
	static void dispatch_mouse_held_callback(void* context, xray::input::MouseButton button);
	static void dispatch_mouse_moved_callback(void* context, std::int32_t x, std::int32_t y);
	static void dispatch_mouse_wheel_callback(void* context, std::int32_t delta);
	static void dispatch_mouse_stopped_callback(void* context, xray::input::MouseAxis axis);
	static std::uint64_t monotonic_time_ms_callback(void* context);
	static void segment_completed_callback(
		void* context, xray::input::InputSegmentCompletion completion);
	static bool wants_text_input_callback(void* context);

	xray::input::InputSegmentCompletion queue_lifecycle_action(LifecycleAction action);
	void complete_lifecycle_action(xray::input::InputSegmentCompletion completion);
	void clear_legacy_mouse_state();

public:
	void resetMouseState();
	u32 dwCurTime;

	void iCapture(IInputReceiver* pc);
	void iRelease(IInputReceiver* pc);
	void SetUICursorActive(bool active);
	void ApplyCurrentReceiverCursorMode();
	BOOL iGetAsyncKeyState(int dik);
	BOOL iGetAsyncBtnState(int btn);
	bool is_num_lock_enabled() const { return m_num_lock_enabled; }
	void iGetLastMouseDelta(Ivector2& p) { p.set(offs[0], offs[1]); }

	CInput(int deviceForInit = default_key);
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
	bool get_dik_name(int dik, LPSTR dest, int dest_sz);

	void feedback(u16 s1, u16 s2, float time);
};

extern ENGINE_API CInput* pInput;

#endif //__XR_INPUT__
