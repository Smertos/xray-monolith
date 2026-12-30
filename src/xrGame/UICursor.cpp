#include "StdAfx.h"
#include "UICursor.h"

#include "ui/UIStatic.h"
#include "ui/UIBtnHint.h"
#include "xrEngine/IInputReceiver.h"
#include "xrEngine/xr_input.h"
#include "xrEngine/Platform/EnginePlatformMouse.h"

#define C_DEFAULT	D3DCOLOR_XRGB(0xff,0xff,0xff)

CUICursor::CUICursor()
	: m_static(NULL), m_b_use_win_cursor(false)
{
	bVisible = false;
	vPrevPos.set(0.0f, 0.0f);
	vPos.set(0.f, 0.f);
	m_system_position.set(0.f, 0.f);
	InitInternal();
	Device.seqRender.Add(this, -3/*2*/);
	Device.seqResolutionChanged.Add(this);
}

void CUICursor::Show()
{
	if (bVisible)
		return;
	bVisible = true;
	VERIFY(pInput);
	pInput->SetUICursorActive(true);
}

void CUICursor::Hide()
{
	if (!bVisible)
		return;
	bVisible = false;
	VERIFY(pInput);
	pInput->SetUICursorActive(false);
}

//--------------------------------------------------------------------
CUICursor::~CUICursor()
{
	xr_delete(m_static);
	Device.seqRender.Remove(this);
	Device.seqResolutionChanged.Remove(this);
}

void CUICursor::OnScreenResolutionChanged()
{
	xr_delete(m_static);
	InitInternal();
}

void CUICursor::InitInternal()
{
	m_static = xr_new<CUIStatic>();
	m_static->InitTextureEx("ui\\ui_ani_cursor", "hud\\cursor");
	Frect rect;
	rect.set(0.0f, 0.0f, 40.0f, 40.0f);
	m_static->SetTextureRect(rect);
	Fvector2 sz;
	sz.set(rect.rb);
	sz.x *= UI().get_current_kx();

	m_static->SetWndSize(sz);
	m_static->SetStretchTexture(true);

	m_b_use_win_cursor = true;
}

//--------------------------------------------------------------------
u32 last_render_frame = 0;

void CUICursor::OnRender()
{
	g_btnHint->OnRender();
	g_statHint->OnRender();

	if (!IsVisible()) return;
#ifdef DEBUG
	VERIFY(last_render_frame != Device.dwFrame);
	last_render_frame = Device.dwFrame;

	if(bDebug)
	{
	CGameFont* F		= UI().Font().pFontDI;
	F->SetAligment		(CGameFont::alCenter);
	F->SetHeightI		(0.02f);
	F->OutSetI			(0.f,-0.9f);
	F->SetColor			(0xffffffff);
	Fvector2			pt = GetCursorPosition();
	F->OutNext			("%f-%f",pt.x, pt.y);
	}
#endif

	u32 curFrame = Device.dwFrame;
	if (curFrame == last_render_frame)
		return;

	FollowSystemPointer();
	m_static->SetWndPos(vPos);
	m_static->Update();
	m_static->Draw();

	last_render_frame = curFrame;
}

Fvector2 CUICursor::GetCursorPosition()
{
	return vPos;
}

Fvector2 CUICursor::GetCursorPositionDelta()
{
	Fvector2 res_delta;

	res_delta.x = vPos.x - vPrevPos.x;
	res_delta.y = vPos.y - vPrevPos.y;
	return res_delta;
}

void CUICursor::UpdateCursorPosition(int _dx, int _dy)
{
	vPrevPos = vPos;
	if (m_b_use_win_cursor)
	{
		m_system_position = vPos = SystemPosition();
	}
	else
	{
		float sens = 1.0f;
		vPos.x += _dx * sens;
		vPos.y += _dy * sens;
	}
	clamp(vPos.x, 0.f, UI_BASE_WIDTH);
	clamp(vPos.y, 0.f, UI_BASE_HEIGHT);
}

Fvector2 CUICursor::SystemPosition()
{
	Ivector2 position;
	IInputReceiver::IR_GetMousePosReal(position);
	return Fvector2().set(
		clampr(position.x * (UI_BASE_WIDTH / (float)Device.clientWidth), 0.f, UI_BASE_WIDTH),
		clampr(position.y * (UI_BASE_HEIGHT / (float)Device.clientHeight), 0.f, UI_BASE_HEIGHT));
}

// Not every change of the position comes with a movement: SDL reports none when the
// pointer returns to the window, and without the focus the game gets no input.
void CUICursor::FollowSystemPointer()
{
	const Fvector2 position = SystemPosition();
	if (!position.similar(m_system_position))
		m_system_position = vPos = position;
}

void CUICursor::SetUICursorPosition(Fvector2 pos)
{
	vPos = pos;
	// The system can take a moment to move its pointer there.
	m_system_position = SystemPosition();
	xray::platform::WindowPosition const position = {
		iFloor(vPos.x / (UI_BASE_WIDTH / (float)Device.clientWidth)),
		iFloor(vPos.y / (UI_BASE_HEIGHT / (float)Device.clientHeight)),
	};
	xray::platform::warp_main_window_cursor(position);
}
