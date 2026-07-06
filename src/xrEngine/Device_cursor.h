#pragma once

namespace xr_cursor
{
inline bool UpdateClientBounds(HWND hWnd, u32& clientWidth, u32& clientHeight, RECT* screenRect = nullptr)
{
	if (!hWnd)
		return false;

	RECT clientRect;
	if (!GetClientRect(hWnd, &clientRect))
		return false;

	const LONG width = clientRect.right - clientRect.left;
	const LONG height = clientRect.bottom - clientRect.top;
	if (width <= 0 || height <= 0)
		return false;

	clientWidth = width;
	clientHeight = height;

	if (screenRect)
	{
		*screenRect = clientRect;
		MapWindowPoints(hWnd, nullptr, reinterpret_cast<LPPOINT>(screenRect), 2);
	}

	return true;
}

inline bool ClipCursorToClient(HWND hWnd, u32& clientWidth, u32& clientHeight)
{
	RECT screenRect;
	if (!UpdateClientBounds(hWnd, clientWidth, clientHeight, &screenRect))
		return false;

	return ClipCursor(&screenRect) != FALSE;
}
}
