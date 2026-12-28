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

		struct DrawDesc {
			UINT width = 0;
			UINT height = 0;
			bool vsyncEnabled = true;
			bool tearingSupported = false;
			std::function<void(bool)> onVSyncChanged;
		};

	public:
		void Init(ID3D12Device* device);
		void Shutdown();
		void UpdateMetrics();
		// 計測を更新してオーバーレイを描画する(非表示は何もしない)
		void DrawContents(const DrawDesc& desc);
		void CreatePerformanceGUI(const DrawDesc& desc);

		// VSync切り替え時など、旧モードの計測値が混ざるのを防ぐためのリセット
		void ResetMetrics(bool immediateMemRefresh = false);

		void SetRayStats(const RayStats& stats);

	private:
		static constexpr size_t kHistoryCount     = 120; // グラフに保持するフレーム数
		static constexpr double kDisplayUpdateSec = 0.5; // FPS・FrameTimeの表示更新間隔(秒)
		static constexpr double kMemUpdateSec     = 0.5; // RAM / VRAMの更新間隔(秒)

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

		void QueryHardwareInfo(ID3D12Device* device);

	private:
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
	};
}
