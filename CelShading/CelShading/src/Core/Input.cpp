#include "Core/Input.h"
#include <windowsx.h>

void Input::Init(HWND hWnd)
{
	m_hWnd = hWnd;
	ResetState();

	// 初期カーソル位置を取得し、起動1フレーム目に巨大なdeltaが出るのを防ぐ
	POINT pt = {};
	if (GetCursorPos(&pt) && ScreenToClient(m_hWnd, &pt))
	{
		m_rawMousePos = {pt.x, pt.y};
		m_currMousePos = m_rawMousePos;
	}

	m_mouseDelta = {0, 0};
}

void Input::Update()
{
	// キーボード状態の更新
	m_prevKeys = m_currKeys;
	m_currKeys = m_rawKeys;

	// マウスボタン状態の更新
	m_prevMouseButtons = m_currMouseButtons;
	m_currMouseButtons = m_rawMouseButtons;

	// マウス移動量と現在位置の確定
	m_mouseDelta.x = m_rawMousePos.x - m_currMousePos.x;
	m_mouseDelta.y = m_rawMousePos.y - m_currMousePos.y;
	m_currMousePos = m_rawMousePos;

	// ホイールの累積値を確定してリセット
	m_mouseWheel = m_pendingWheel;
	m_pendingWheel = 0.0f;
}

void Input::ProcessMessage(UINT msg, WPARAM wp, LPARAM lp)
{
	switch (msg)
	{
	case WM_KEYDOWN:
	case WM_SYSKEYDOWN:
		if (wp < m_rawKeys.size()) { m_rawKeys[wp] = true; }
		break;

	case WM_KEYUP:
	case WM_SYSKEYUP:
		if (wp < m_rawKeys.size()) { m_rawKeys[wp] = false; }
		break;

	case WM_LBUTTONDOWN: OnMouseButtonDown(MouseButton::Left);
		break;
	case WM_LBUTTONUP: OnMouseButtonUp(MouseButton::Left);
		break;
	case WM_RBUTTONDOWN: OnMouseButtonDown(MouseButton::Right);
		break;
	case WM_RBUTTONUP: OnMouseButtonUp(MouseButton::Right);
		break;
	case WM_MBUTTONDOWN: OnMouseButtonDown(MouseButton::Middle);
		break;
	case WM_MBUTTONUP: OnMouseButtonUp(MouseButton::Middle);
		break;

	case WM_MOUSEMOVE:
		m_rawMousePos.x = GET_X_LPARAM(lp);
		m_rawMousePos.y = GET_Y_LPARAM(lp);
		break;

	case WM_MOUSEWHEEL:
		m_pendingWheel += static_cast<float>(GET_WHEEL_DELTA_WPARAM(wp)) / static_cast<float>(WHEEL_DELTA);
		break;

	case WM_KILLFOCUS:
		// ウィンドウが非アクティブになったら全入力を解除(押しっぱなし防止)
		ResetState();
		break;

	case WM_CAPTURECHANGED:
		// マウスキャプチャを他ウィンドウに奪われたらボタン状態を解除
		m_rawMouseButtons.fill(false);
		break;

	default:
		break;
	}
}

bool Input::IsKeyDown(uint8_t key) const { return m_currKeys[key]; }
bool Input::IsKeyTriggered(uint8_t key) const { return m_currKeys[key] && !m_prevKeys[key]; }
bool Input::IsKeyReleased(uint8_t key) const { return !m_currKeys[key] && m_prevKeys[key]; }

bool Input::IsMouseDown(MouseButton button) const
{
	return m_currMouseButtons[static_cast<size_t>(button)];
}

bool Input::IsMouseTriggered(MouseButton button) const
{
	const auto idx = static_cast<size_t>(button);
	return m_currMouseButtons[idx] && !m_prevMouseButtons[idx];
}

bool Input::IsMouseReleased(MouseButton button) const
{
	const auto idx = static_cast<size_t>(button);
	return !m_currMouseButtons[idx] && m_prevMouseButtons[idx];
}

MousePos Input::GetMousePos() const { return m_currMousePos; }
MousePos Input::GetMouseDelta() const { return m_mouseDelta; }
float Input::GetMouseWheel() const { return m_mouseWheel; }

void Input::OnMouseButtonDown(MouseButton button)
{
	m_rawMouseButtons[static_cast<size_t>(button)] = true;

	// ドラッグ中にカーソルがウィンドウ外へ出ても移動と離上を受け取るようにする
	if (m_hWnd && GetCapture() != m_hWnd) { SetCapture(m_hWnd); }
}

void Input::OnMouseButtonUp(MouseButton button)
{
	m_rawMouseButtons[static_cast<size_t>(button)] = false;

	// すべてのボタンが離れたらキャプチャ解除
	bool anyDown = false;
	for (bool down : m_rawMouseButtons) { anyDown |= down; }

	if (!anyDown && GetCapture() == m_hWnd) { ReleaseCapture(); }
}

void Input::ResetState()
{
	m_rawKeys.fill(false);
	m_rawMouseButtons.fill(false);
	m_pendingWheel = 0.0f;
}
