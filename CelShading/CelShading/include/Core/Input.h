#pragma once
#include <Windows.h>
#include <array>
#include <cstdint>

enum class MouseButton : uint8_t
{
	Left = 0,
	Right = 1,
	Middle = 2,
	Count
};

struct MousePos
{
	int x = 0;
	int y = 0;
};

class Input
{
public:
	void Init(HWND hWnd);

	// 毎フレーム、シーンのUpdate()の直前に1回だけ呼ぶ
	void Update();

	// WndProcから転送されたウィンドウメッセージを処理
	void ProcessMessage(UINT msg, WPARAM wp, LPARAM lp);

	// キーボード('W'，'A'，'VK_SPACE'，'VK_SHIFT'などの仮想キーコードを指定)
	bool IsKeyDown(uint8_t key) const;
	bool IsKeyTriggered(uint8_t key) const;
	bool IsKeyReleased(uint8_t key) const;

	// マウスボタン
	bool IsMouseDown(MouseButton button) const;
	bool IsMouseTriggered(MouseButton button) const;
	bool IsMouseReleased(MouseButton button) const;

	// マウス座標・移動量・ホイール
	MousePos GetMousePos() const;
	MousePos GetMouseDelta() const;
	float GetMouseWheel() const;

private:
	void OnMouseButtonDown(MouseButton button);
	void OnMouseButtonUp(MouseButton button);
	void ResetState();

private:
	HWND m_hWnd = nullptr;

	// WndProcが随時書き込む最新状態(raw)と、フレーム開始時に確定させる現在/前フレーム状態
	std::array<bool, 256> m_rawKeys = {};
	std::array<bool, 256> m_currKeys = {};
	std::array<bool, 256> m_prevKeys = {};

	static constexpr size_t kMouseButtonCount = static_cast<size_t>(MouseButton::Count);
	std::array<bool, kMouseButtonCount> m_rawMouseButtons = {};
	std::array<bool, kMouseButtonCount> m_currMouseButtons = {};
	std::array<bool, kMouseButtonCount> m_prevMouseButtons = {};

	MousePos m_rawMousePos = {};
	MousePos m_currMousePos = {};
	MousePos m_mouseDelta = {};

	float m_pendingWheel = 0.0f;
	float m_mouseWheel = 0.0f;
};
