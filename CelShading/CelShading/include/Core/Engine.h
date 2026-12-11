#pragma once
#include <array>
#include <chrono>
#include <cfloat>
#include <functional>
#include <d3d12.h>
#include <dxgi.h>
#include <dxgi1_5.h>
#include "Core/ComPtr.h"
#include "Core/Input.h"

#pragma comment(lib, "d3d12.lib") // d3d12ライブラリをリンクする
#pragma comment (lib, "dxgi.lib") // dxgiライブラリをリンクする
#pragma comment(lib, "psapi.lib")

class Engine {
public:
	enum { FRAME_BUFFER_COUNT = 2 }; // ダブルバッファリングするので2

	struct RayStats {
		uint32_t primary = 0; // プライマリレイ
		uint32_t reflect = 0; // 鏡面反射レイ
		uint32_t shadow  = 0; // ライティング用シャドウレイ
		uint32_t volFog  = 0; // ボリュームフォグ用シャドウレイ
		bool valid       = false;
	};

public:
	bool Init(HWND hwnd, UINT windowWidth, UINT windowHeight); // エンジン初期化

	void BeginRender(); // 描画の開始処理
	void EndRender(); // 描画の終了処理
	void Shutdown(); // ImGui・リソースの終了処理

	bool CheckDXRSupport(); // DXRサポート確認

	// コマンドを記録して即時実行し、GPUの完了まで待つ（初期化時のAS構築・リソース転送用）
	// record には記録用のコマンドリストが渡される。成功したら true を返す。
	// ・描画ループ（BeginRender～EndRender）の外で呼ぶこと
	// ・メインスレッド専用（スレッドセーフではない）
	bool ExecuteImmediate(const std::function<void(ID3D12GraphicsCommandList4*)>& record);

	// src の内容を現在のバックバッファへコピーする（DXRの出力画像などを画面へ出す用）
	// ・BeginRender と EndRender の間で呼ぶこと（バックバッファが RENDER_TARGET 状態の間）
	// ・src は現在 srcState の状態であること。コピー後は同じ srcState に戻す
	// ・src とバックバッファは、サイズとフォーマットが同じであること（CopyResource の条件）
	// ・コピー後もバックバッファは RENDER_TARGET 状態なので、続けて描画できる
	bool CopyToRenderTarget(ID3D12Resource* src,
		D3D12_RESOURCE_STATES srcState = D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

	void UpdateInput();
	void ProcessMessage(UINT msg, WPARAM wp, LPARAM lp);

	void DrawPerformanceGUI(); // パフォーマンス計測&GUI描画
	void TogglePerformanceGUI(); // 表示・非表示の切り替え
	bool IsPerformanceGUIVisible() const;

	void SetVSync(bool enabled);
	void ToggleVSync();
	bool IsVSyncEnabled() const;

	void SetRayStats(const RayStats& stats);

public: // 外からアクセスしたいのでGetterとして公開するもの
	ID3D12Device6* Device();
	ID3D12GraphicsCommandList* CommandList();
	UINT CurrentBackBufferIndex();
	ID3D12Resource* GetCurrentRenderTarget(); // 現在のバックバッファリソース（DXRコピー用）
	const Input& GetInput() const;

private: // DirectX12初期化に使う関数たち
	bool CreateDevice(); // デバイスを生成
	bool CreateCommandQueue(); // コマンドキューを生成
	bool CreateSwapChain(); // スワップチェインを生成
	bool CreateCommandList(); // コマンドリストとコマンドアロケーターを生成
	bool CreateFence(); // フェンスを生成
	void CreateViewPort(); // ビューポートを生成
	void CreateScissorRect(); // シザー矩形を生成

private: // 描画に使うDirectX12のオブジェクトたち
	HWND m_hWnd;
	UINT m_FrameBufferWidth = 0;
	UINT m_FrameBufferHeight = 0;
	UINT m_CurrentBackBufferIndex = 0;

	ComPtr<ID3D12Device6> m_pDevice = nullptr; // デバイス
	ComPtr<ID3D12CommandQueue> m_pQueue = nullptr; // コマンドキュー
	ComPtr<IDXGISwapChain3> m_pSwapChain = nullptr; // スワップチェイン 
	ComPtr<ID3D12CommandAllocator> m_pAllocator[FRAME_BUFFER_COUNT] = {nullptr}; // コマンドアロケーたー
	ComPtr<ID3D12GraphicsCommandList> m_pCommandList = nullptr; // コマンドリスト
	HANDLE m_fenceEvent = nullptr; // フェンスで使うイベント
	ComPtr<ID3D12Fence> m_pFence = nullptr; // フェンス
	UINT64 m_fenceValue[FRAME_BUFFER_COUNT] = {}; // 各バックバッファが最後に発光したフェンス値
	UINT64 m_nextFenceValue = 1; // 次に発光するフェンス値(単調増加)
	D3D12_VIEWPORT m_Viewport; // ビューポート
	D3D12_RECT m_Scissor; // シザー矩形

	Input m_input;

private: // 描画に使うオブジェクトとその生成関数たち
	bool CreateRenderTarget(); // レンダーターゲットを生成
	bool CreateDepthStencil(); // 深度ステンシルバッファを生成

	UINT m_RtvDescriptorSize = 0; // レンダーターゲットビューのディスクリプタサイズ
	ComPtr<ID3D12DescriptorHeap> m_pRtvHeap = nullptr; // レンダーターゲットのディスクリプタヒープ
	ComPtr<ID3D12Resource> m_pRenderTargets[FRAME_BUFFER_COUNT] = {nullptr}; // レンダーターゲット（ダブルバッファリングするので2個）

	UINT m_DsvDescriptorSize = 0; // 深度ステンシルのディスクリプターサイズ
	ComPtr<ID3D12DescriptorHeap> m_pDsvHeap = nullptr; // 深度ステンシルのディスクリプタヒープ
	ComPtr<ID3D12Resource> m_pDepthStencilBuffer = nullptr; // 深度ステンシルバッファ（こっちは1つでいい）

private: // ExecuteImmediate 用（初回呼び出し時に生成する）
	bool CreateImmediateContext();
	ComPtr<ID3D12CommandAllocator> m_pImmediateAllocator = nullptr;
	ComPtr<ID3D12GraphicsCommandList4> m_pImmediateList = nullptr;
	ComPtr<ID3D12Fence> m_pImmediateFence = nullptr;
	UINT64 m_immediateFenceValue = 0;

private: // 描画ループで使用するもの
	ID3D12Resource* m_currentRenderTarget = nullptr; // 現在のフレームのレンダーターゲットを一時的に保存しておく関数
	void MoveToNextFrame(); // 次のバックバッファの準備完了だけを待つ(CPU-GPU並列実行)
	void WaitForGpu(); // 描画完了を待つ処理

private: // パフォーマンス計測・GUI用
	static constexpr uint8_t kPerfToggleKey			= VK_F1; // 表示切り替えキー
	static constexpr size_t kPerfHistoryCount		= 120; // グラフに保持するフレーム数
	static constexpr double kPerfDisplayUpdateSec	= 0.5; // FPS・FrameTimeの表示更新間隔(秒)
	static constexpr double kPerfMemUpdateSec		= 0.5; // メモリ情報更新間隔(秒)
	static constexpr double kPerfWindowWidth		= 340.0f; // GUIウィンドウの固定横幅(px)

	struct PerfStats {
		float fps				= 0.0f;
		float frameTimeMs		= 0.0f;
		float minFrameTimeMs	= 0.0f;
		float maxFrameTimeMs	= 0.0f;
		float ramWorkingMB		= 0.0f; // CPU 物理メモリ(Working Set)
		float ramPrivateMB		= 0.0f; // CPU 専有メモリ(Private Usage)
		float vramUsageMB		= 0.0f; // GPU VRAM 使用量
		float vramBudgetMB		= 0.0f; // GPU VRAM 割り当て上限

		std::array<float, kPerfHistoryCount> frameTimeHistory = {};
		size_t historyOffset = 0;
	};

	bool InitPerformanceGUI();
	void ShutdownPerformanceGUI();
	void UpdatePerformanceMetrics();

	bool m_showPerfGui = true; // 起動時は表示状態
	bool m_perfTimerValid = false;
	bool m_imguiReady = false;

	std::chrono::steady_clock::time_point m_prevFrameTime{};
	double m_memUpdateAccumSec = kPerfMemUpdateSec; // 初回フレームで即計測する
	PerfStats m_perfStats{};
	RayStats m_rayStats{};
	double m_perfAccumSec = 0.0; // 集計中の経過時間(秒)
	uint32_t m_perfAccumFrames = 0; // 集計中のフレーム数
	float m_perfPeriodMinMs = FLT_MAX; // 集計期間内の最小FrameTime
	float m_perfPeriodMaxMs = 0.0f; // 集計期間内の最大FrameTime

	ComPtr<IDXGIAdapter3> m_pAdapter = nullptr; // VRAM 計測用
	ComPtr<ID3D12DescriptorHeap> m_pImGuiSrvHeap = nullptr; // ImGuiフォント用SRVヒープ

private: // Vsync切り替え用
	static constexpr uint8_t kVSyncToggleKey = VK_F2; // VSync切り替えキー
	bool m_vsyncEnabled = true; // 起動時はVsync ON
	bool m_tearingSupported = false; // GPU / OS が ALLOW_TEARING に対応しているか
};

extern Engine* g_Engine; // どこからでも参照したいのでグローバルにする

