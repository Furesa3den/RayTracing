#include "Core/App.h"
#include "Core/Engine.h"
#include "Scene/RasterScene.h"
#include "Scene/RayTracingScene.h"

HINSTANCE g_hInst;
HWND g_hWnd = NULL;

LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wp, LPARAM lp)
{
	// InitWindow()実行中はg_Engineがまだnullptrのため必ずチェックする
	if (g_Engine != nullptr)
	{
		g_Engine->ProcessMessage(msg, wp, lp);
	}

	switch (msg)
	{
	case WM_DESTROY:
		PostQuitMessage(0);
		break;
	default:
		break;
	}
	return DefWindowProc(hWnd, msg, wp, lp);
}

void InitWindow(const TCHAR* appName)
{
	g_hInst = GetModuleHandle(nullptr);
	if (g_hInst == nullptr)
	{
		return;
	}

	// ウィンドウの設定
	WNDCLASSEX wc = {};
	wc.cbSize = sizeof(WNDCLASSEX);
	wc.style = CS_HREDRAW | CS_VREDRAW;
	wc.lpfnWndProc = WndProc;
	wc.hIcon = LoadIcon(g_hInst, IDI_APPLICATION);
	wc.hCursor = LoadCursor(g_hInst, IDC_ARROW);
	wc.hbrBackground = GetSysColorBrush(COLOR_BACKGROUND);
	wc.lpszMenuName = nullptr;
	wc.lpszClassName = appName;
	wc.hIconSm = LoadIcon(g_hInst, IDI_APPLICATION);

	// ウィンドウクラスの登録。
	RegisterClassEx(&wc);

	// ウィンドウサイズの設定
	RECT rect = {};
	rect.right = static_cast<LONG>(WINDOW_WIDTH);
	rect.bottom = static_cast<LONG>(WINDOW_HEIGHT);

	// ウィンドウサイズを調整
	auto style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
	AdjustWindowRect(&rect, style, FALSE);

	// ウィンドウの生成
	g_hWnd = CreateWindowEx(
		0,
		appName,
		appName,
		style,
		CW_USEDEFAULT,
		CW_USEDEFAULT,
		rect.right - rect.left,
		rect.bottom - rect.top,
		nullptr,
		nullptr,
		g_hInst,
		nullptr
	);

	// ウィンドウを表示
	ShowWindow(g_hWnd, SW_SHOWNORMAL);

	// ウィンドウにフォーカスする
	SetFocus(g_hWnd);
}

void MainLoop()
{
	MSG msg = {};
	while (WM_QUIT != msg.message)
	{
		if (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
		{
			TranslateMessage(&msg);
			DispatchMessage(&msg);
		}
		else
		{
			g_Engine->UpdateInput(); // 入力状態を更新
			g_Scene->Update(); // 更新処理
			g_Engine->BeginRender(); // レンダリング開始
			g_Scene->Draw(); // 描画処理
			g_Engine->EndRender(); // レンダリング終了
		}
	}
}

void StartApp(const TCHAR* appName)
{
	// ウィンドウ生成
	InitWindow(appName);

	// 描画エンジンの初期化
	g_Engine = new Engine();
	if (g_Engine->Init(g_hWnd, WINDOW_WIDTH, WINDOW_HEIGHT))
	{
		// シーンの初期化
		g_Scene = new RayTracingScene();
		//g_Scene = new RasterScene();

		if (g_Scene->Init())
		{
			// メイン処理ループ
			MainLoop();
		}
	}

	// GPUがまだ参照しているリソースを壊さないよう先に完了待ち
	if (g_Engine) g_Engine->WaitForGpu();

	delete g_Scene;
	g_Scene = nullptr;

	// 終了処理(ImGui等の解放)
	if (g_Engine)
	{
		g_Engine->Shutdown();
		delete g_Engine;
		g_Engine = nullptr;
	}
}
