#pragma once
#include <array>
#include <cfloat>
#include <chrono>
#include <cstdint>
#include <functional>
#include <string>
#include <Windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include "Core/ComPtr.h"

#pragma comment(lib, "psapi.lib")

namespace Tools{
	class PerformanceGUI
	{
	public:
		struct CameraRayStats
		{
			uint32_t primary = 0;
			uint32_t reflect = 0;
			uint32_t shadow = 0;
			uint32_t volFog = 0;

			uint32_t Total() const { return primary + reflect + shadow + volFog; }
		};

		struct RayStats {
			uint32_t primary = 0; // プライマリレイ
			uint32_t reflect = 0; // 鏡面反射レイ
			uint32_t shadow  = 0; // ライティング用シャドウレイ
			uint32_t volFog  = 0; // ボリュームフォグ用シャドウレイ

			// カメラ別内訳
			static constexpr size_t kCameraCount = 2;
			CameraRayStats cameras[kCameraCount] = {};

			bool valid = false;
		};

		struct InitDesc {
			HWND hWnd = nullptr;
			ID3D12Device* device = nullptr;
			ID3D12CommandQueue* commandQueue = nullptr;
			UINT numFramesInFlight = 2;
			DXGI_FORMAT rtvFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
			DXGI_FORMAT dsvFormat = DXGI_FORMAT_D32_FLOAT;
		};

		struct DrawDesc {
			ID3D12GraphicsCommandList* commandList = nullptr;
			D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = {};
			D3D12_VIEWPORT viewport = {};
			D3D12_RECT scissorRect = {};
			UINT width = 0;
			UINT height = 0;
			bool vsyncEnabled = true;
			bool tearingSupported = false;
			std::function<void(bool)> onVSyncChanged;
			std::function<void()> onDrawCustomGui;
		};

	public:
		bool Init(const InitDesc& desc);

		// ※ 呼び出し前に必ずGPUの完了待ち(WaitForGpu)を行うこと
		void Shutdown();

		// ウィンドウメッセージをImGuiに渡す
		// GUI上の操作としてマウス入力を消費した場合はtrueを返す
		bool ProcessMessage(UINT msg, WPARAM wp, LPARAM lp, bool hasCustomGui = false);

		// 計測を更新してオーバーレイを描画する(非表示は何もしない)
		void Draw(const DrawDesc& desc);
		void CreatePerformanceGUI(const DrawDesc& desc);

		void Toggle();
		void SetVisible(bool visible);
		bool IsVisible() const;

		// VSync切り替え時など、旧モードの計測値が混ざるのを防ぐためのリセット
		void ResetMetrics(bool immediateMemRefresh = false);

		void SetRayStats(const RayStats& stats);

	private:
		static constexpr size_t kHistoryCount     = 120; // グラフに保持するフレーム数
		static constexpr double kDisplayUpdateSec = 0.5; // FPS・FrameTimeの表示更新間隔(秒)
		static constexpr double kMemUpdateSec     = 0.5; // RAM / VRAMの更新間隔(秒)
		static constexpr float  kWindowWidth      = 340.0f; // GUIウィンドウの固定横幅(px)

		struct PerfStats {
			float fps            = 0.0f;
			float frameTimeMs    = 0.0f;
			float minFrameTimeMs = 0.0f;
			float maxFrameTimeMs = 0.0f;
			float ramWorkingMB   = 0.0f; // CPU物理メモリ(Working Set)
			float ramPrivateMB   = 0.0f; // CPU専有メモリ(Private Usage)
			float vramUsageMB    = 0.0f; // GPU VRAM使用量
			float vramBudgetMB   = 0.0f; // GPU VRAM割り当て上限

			std::array<float, kHistoryCount> frameTimeHistory = {};
			size_t historyOffset = 0;
		};

		void UpdateMetrics();
		void QueryHardwareInfo(ID3D12Device* device);

	private:
		HWND m_hWnd = nullptr;
		bool m_visible = true;
		bool m_imguiReady = false;
		bool m_timerValid = false;

		std::chrono::steady_clock::time_point m_prevFrameTime{};
		double m_memUpdateAccumSec = kMemUpdateSec; // 初回フレームで即計測する
		double m_accumSec = 0.0;
		uint32_t m_accumFrames = 0;
		float m_periodMinMs = FLT_MAX;
		float m_periodMaxMs = 0.0f;

		PerfStats m_perfStats{};
		RayStats m_rayStats{};

		std::string m_cpuName = "Unknown";
		uint32_t m_cpuPhysicalCores = 0;
		uint32_t m_cpuLogicalThreads = 0;
		std::string m_gpuName = "Unknown";
		std::string m_dxrTierName = "Unknown";

		ComPtr<IDXGIAdapter3> m_pAdapter = nullptr;
		ComPtr<ID3D12DescriptorHeap> m_pSrvHeap = nullptr;
	};
}
