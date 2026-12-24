#include "Core/Tools/PerformanceGUI.h"
#include <cstring>
#include <intrin.h>
#include <vector>
#include <psapi.h>
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx12.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(
	HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace Tools {
	bool PerformanceGUI::Init(const InitDesc& desc) {
		if (!desc.hWnd || !desc.device || !desc.commandQueue) return false;

		m_hWnd = desc.hWnd;

		// 1．VRAM計測用に現在のデバイスに対応するIDXGIAdapter3を取得
		ComPtr<IDXGIFactory4> factory;
		if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf())))) {
			const LUID luid = desc.device->GetAdapterLuid();
			factory->EnumAdapterByLuid(luid, IID_PPV_ARGS(m_pAdapter.ReleaseAndGetAddressOf()));
		}

		// CPU/GPUの型名を取得してキャッシュ
		QueryHardwareInfo(desc.device);

		// 2．ImGui専用SRVディスクリプタヒープを作成
		D3D12_DESCRIPTOR_HEAP_DESC heapDesc = {};
		heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
		heapDesc.NumDescriptors = 1;
		heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
		if (FAILED(desc.device->CreateDescriptorHeap(
			&heapDesc, IID_PPV_ARGS(m_pSrvHeap.ReleaseAndGetAddressOf())))) {
			return false;
		}

		// 3．Dear ImGui初期化
		IMGUI_CHECKVERSION();
		ImGui::CreateContext();
		ImGui::StyleColorsDark();

		if (!ImGui_ImplWin32_Init(m_hWnd)) {
			ImGui::DestroyContext();
			m_pSrvHeap.Reset();
			return false;
		}

		// Dear ImGui v1.91+ の初期化形式
		ImGui_ImplDX12_InitInfo initInfo = {};
		initInfo.Device = desc.device;
		initInfo.CommandQueue = desc.commandQueue;
		initInfo.NumFramesInFlight = desc.numFramesInFlight;
		initInfo.RTVFormat = desc.rtvFormat;
		initInfo.DSVFormat = desc.dsvFormat;
		initInfo.SrvDescriptorHeap = m_pSrvHeap.Get();
		initInfo.LegacySingleSrvCpuDescriptor = m_pSrvHeap->GetCPUDescriptorHandleForHeapStart();
		initInfo.LegacySingleSrvGpuDescriptor = m_pSrvHeap->GetGPUDescriptorHandleForHeapStart();

		if (!ImGui_ImplDX12_Init(&initInfo)) {
			ImGui_ImplWin32_Shutdown();
			ImGui::DestroyContext();
			m_pSrvHeap.Reset();
			return false;
		}

		m_imguiReady = true;
		return true;
	}

	void PerformanceGUI::Shutdown() {
		if (!m_imguiReady) return;

		ImGui_ImplDX12_Shutdown();
		ImGui_ImplWin32_Shutdown();
		ImGui::DestroyContext();

		m_pSrvHeap.Reset();
		m_pAdapter.Reset();
		m_hWnd = nullptr;
		m_imguiReady = false;
	}

	bool PerformanceGUI::ProcessMessage(UINT msg, WPARAM wp, LPARAM lp, bool hasCustomGui) {
		if (!m_imguiReady || (!m_visible && !hasCustomGui)) return false;

		ImGui_ImplWin32_WndProcHandler(m_hWnd, msg, wp, lp);

		// パフォーマンスウィンドウ上をドラッグ・ホイール操作した時にカメラが動かないようにする
		// ※ 離上(UP)やフォーカス喪失は入力クラスへ通して押しっぱなしを防ぐ
		const ImGuiIO& io = ImGui::GetIO();
		if (io.WantCaptureMouse &&
			(msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN
				|| msg == WM_MBUTTONDOWN || msg == WM_MOUSEWHEEL))
		{
			return true;
		}
		if(io.WantCaptureKeyboard &&
			(msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN || msg == WM_CHAR))
		{
			return true;
		}

		return false;
	}

	void PerformanceGUI::UpdateMetrics(){
		const auto now = std::chrono::steady_clock::now();
		if(!m_timerValid){
			m_prevFrameTime = now;
			m_timerValid = true;
			return;
		}

		const double dtSec = std::chrono::duration<double>(now - m_prevFrameTime).count();
		m_prevFrameTime = now;

		if(dtSec > 0.0){
			const float dtMs = static_cast<float>(dtSec * 1000.0);

			// グラフ履歴は毎フレーム記録
			m_perfStats.frameTimeHistory[m_perfStats.historyOffset] = dtMs;
			m_perfStats.historyOffset = (m_perfStats.historyOffset + 1) % kHistoryCount;

			// 表示用の平均値・Min/Maxを期間内で集計
			m_accumSec += dtSec;
			m_accumFrames++;
			if (dtMs < m_periodMinMs) m_periodMinMs = dtMs;
			if (dtMs > m_periodMaxMs) m_periodMaxMs = dtMs;

			if(m_accumSec >= kDisplayUpdateSec){
				m_perfStats.fps = static_cast<float>(m_accumFrames / m_accumSec);
				m_perfStats.frameTimeMs = static_cast<float>((m_accumSec / m_accumFrames) * 1000.0);
				m_perfStats.minFrameTimeMs = m_periodMinMs;
				m_perfStats.maxFrameTimeMs = m_periodMaxMs;

				m_accumSec = 0.0;
				m_accumFrames = 0;
				m_periodMinMs = FLT_MAX;
				m_periodMaxMs = 0.0f;
			}
		}

		// メモリ情報(RAM/VRAM)は一定間隔でのみ取得して負荷を抑える
		m_memUpdateAccumSec += dtSec;
		if(m_memUpdateAccumSec >= kMemUpdateSec){
			m_memUpdateAccumSec = 0.0;
			constexpr float kBytesToMB = 1.0f / (1024.0f * 1024.0f);

			PROCESS_MEMORY_COUNTERS_EX pmc = {};
			if(GetProcessMemoryInfo(GetCurrentProcess(),
				reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc)))
			{
				m_perfStats.ramWorkingMB = static_cast<float>(pmc.WorkingSetSize) * kBytesToMB;
				m_perfStats.ramPrivateMB = static_cast<float>(pmc.PrivateUsage) * kBytesToMB;
			}

			if(m_pAdapter){
				DXGI_QUERY_VIDEO_MEMORY_INFO vramInfo = {};
				if(SUCCEEDED(m_pAdapter->QueryVideoMemoryInfo(
					0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &vramInfo)))
				{
					m_perfStats.vramUsageMB = static_cast<float>(vramInfo.CurrentUsage) * kBytesToMB;
					m_perfStats.vramBudgetMB = static_cast<float>(vramInfo.Budget) * kBytesToMB;
				}
			}
		}
	}

	void PerformanceGUI::Draw(const DrawDesc& desc){
		const bool drawPerf = m_visible;
		const bool drawCustom = static_cast<bool>(desc.onDrawCustomGui);

		// 非表示時は計測も描画も一切行わない
		if (!m_imguiReady || desc.commandList == nullptr || (!drawPerf && !drawCustom)) return;

		if(drawPerf) UpdateMetrics();

		ImGui_ImplDX12_NewFrame();
		ImGui_ImplWin32_NewFrame();
		ImGui::NewFrame();

		if(drawPerf) CreatePerformanceGUI(desc);
		
		if (drawCustom) desc.onDrawCustomGui();

		ImGui::Render();

		// DXR 描画後に変わっている RTV・ヒープ・ビューポートを再設定してから描画
		desc.commandList->OMSetRenderTargets(1, &desc.rtvHandle, FALSE, nullptr);
		desc.commandList->RSSetViewports(1, &desc.viewport);
		desc.commandList->RSSetScissorRects(1, &desc.scissorRect);

		ID3D12DescriptorHeap* heaps[] = { m_pSrvHeap.Get() };
		desc.commandList->SetDescriptorHeaps(1, heaps);

		ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), desc.commandList);
	}

	void PerformanceGUI::CreatePerformanceGUI(const DrawDesc& desc){
		// 右上に半透明のオーバーレイとして配置
		const float winPosX = static_cast<float>(desc.width) - kWindowWidth - 10.0f;
		ImGui::SetNextWindowPos(ImVec2(winPosX, 10.0f), ImGuiCond_FirstUseEver);
		ImGui::SetNextWindowSizeConstraints(
			ImVec2(kWindowWidth, 0.0f),
			ImVec2(kWindowWidth, FLT_MAX));
		ImGui::SetNextWindowBgAlpha(0.65f);

		constexpr ImGuiWindowFlags flags =
			ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings;

		if (ImGui::Begin("Performance [F1: Toggle]", nullptr, flags))
		{
			// FPS & フレーム時間
			ImGui::Text("FPS (avg)  : %6.1f", m_perfStats.fps);
			ImGui::Text("Frame Time : %6.2f ms", m_perfStats.frameTimeMs);
			ImGui::Text("  min / max: %6.2f / %6.2f",
				m_perfStats.minFrameTimeMs,
				m_perfStats.maxFrameTimeMs);

			ImGui::PlotLines(
				"##FrameTime",
				m_perfStats.frameTimeHistory.data(),
				static_cast<int>(kHistoryCount),
				static_cast<int>(m_perfStats.historyOffset),
				nullptr, 0.0f, 33.3f, ImVec2(240.0f, 45.0f));

			ImGui::Separator();

			// CPU メモリ（RAM）
			ImGui::Text("RAM (Working) : %.1f MB", m_perfStats.ramWorkingMB);
			ImGui::Text("RAM (Private) : %.1f MB", m_perfStats.ramPrivateMB);

			// GPU メモリ（VRAM）
			if (m_perfStats.vramBudgetMB > 0.0f)
			{
				const float ratio = m_perfStats.vramUsageMB / m_perfStats.vramBudgetMB;
				ImGui::Text("VRAM          : %.1f / %.1f MB",
					m_perfStats.vramUsageMB, m_perfStats.vramBudgetMB);
				ImGui::ProgressBar(ratio, ImVec2(240.0f, 14.0f));
			}

			// DXR レイ統計
			if (m_rayStats.valid)
			{
				const uint64_t totalRays =
					static_cast<uint64_t>(m_rayStats.primary) +
					static_cast<uint64_t>(m_rayStats.reflect) +
					static_cast<uint64_t>(m_rayStats.shadow) +
					static_cast<uint64_t>(m_rayStats.volFog);

				const double pixelCount =
					static_cast<double>(desc.width) * static_cast<double>(desc.height);
				const double raysPerPixel = (pixelCount > 0.0) ? (totalRays / pixelCount) : 0.0;
				const double mraysPerSec = (totalRays * static_cast<double>(m_perfStats.fps)) / 1e6;

				ImGui::Separator();
				ImGui::Text("Rays / Frame : %llu (%.2f / px)", totalRays, raysPerPixel);
				ImGui::Text("Throughput   : %.1f MRays/s", mraysPerSec);
				ImGui::Text("Primary      : %u", m_rayStats.primary);
				ImGui::Text("Reflect      : %u", m_rayStats.reflect);
				ImGui::Text("Shadow       : %u", m_rayStats.shadow);
				ImGui::Text("VolFog       : %u", m_rayStats.volFog);

				constexpr const char* kCamNames[RayStats::kCameraCount] = { "Main", "Sub" };
				for (size_t c = 0; c < RayStats::kCameraCount; ++c)
				{
					if (ImGui::TreeNode(reinterpret_cast<void*>(c), "Camera %s", kCamNames[c])) {
						const auto& cam = m_rayStats.cameras[c];
						ImGui::Text("Total   : %u", cam.Total());
						ImGui::Text(" Primary: %u", cam.primary);
						ImGui::Text(" Reflect: %u", cam.reflect);
						ImGui::Text(" Shadow : %u", cam.shadow);
						ImGui::Text(" VolFog : %u", cam.volFog);

						ImGui::TreePop();
					}
				}
			}

			ImGui::Separator();

			// 描画環境情報
			if (ImGui::CollapsingHeader("Environment")) {
				ImGui::TextWrapped("CPU : %s", m_cpuName.c_str());
				if (m_cpuPhysicalCores > 0) {
					ImGui::Text("  Cores / Threads: %uC / %uT",
						m_cpuPhysicalCores, m_cpuLogicalThreads);
				}
				ImGui::TextWrapped("GPU : %s", m_gpuName.c_str());
				ImGui::Text("  DXR Support: %s", m_dxrTierName.c_str());
				ImGui::Text("Resolution : %ux%u", desc.width, desc.height);

				bool vsync = desc.vsyncEnabled;
				if (ImGui::Checkbox("VSync [F2]", &vsync))
				{
					if (desc.onVSyncChanged)
					{
						desc.onVSyncChanged(vsync);
					}
				}

				if (!desc.vsyncEnabled && !desc.tearingSupported)
				{
					ImGui::SameLine();
					ImGui::TextDisabled("(Tearing N/A)");
				}
			}
		}
		ImGui::End();
	}

	void PerformanceGUI::QueryHardwareInfo(ID3D12Device* device){
		// ── CPU 型名の取得（CPUID 拡張ブランド文字列） ────────────────────
		m_cpuName = "Unknown";
		int cpuInfo[4] = {};
		__cpuid(cpuInfo, static_cast<int>(0x80000000));
		const unsigned int maxExtId = static_cast<unsigned int>(cpuInfo[0]);

		if(maxExtId >= 0x80000004){
			char brand[49] = {};
			for(unsigned int i = 0; i<3; ++i){
				__cpuid(cpuInfo, static_cast<int>(0x80000002 + i));
				std::memcpy(brand + i * 16, cpuInfo, sizeof(cpuInfo));
			}

			std::string name(brand);
			const size_t first = name.find_first_not_of(" \t");
			const size_t last = name.find_last_not_of(" \t");
			if (first != std::string::npos) m_cpuName = name.substr(first, last - first + 1);
		}

		// ── CPU 物理コア数 / 論理スレッド数の取得 ──────────────────────
		m_cpuPhysicalCores = 0;
		m_cpuLogicalThreads = 0;
		DWORD bufLen = 0;
		GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &bufLen);
		if(GetLastError() == ERROR_INSUFFICIENT_BUFFER && bufLen > 0){
			std::vector<uint8_t> buffer(bufLen);
			if(GetLogicalProcessorInformationEx(
				RelationProcessorCore,
				reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data()),
				&bufLen))
			{
				size_t offset = 0;
				while (offset< bufLen) {
					const auto* info =
						reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buffer.data() + offset);
					if(info->Relationship == RelationProcessorCore){
						m_cpuPhysicalCores++;
						for(WORD g = 0; g<info->Processor.GroupCount; ++g){
							KAFFINITY mask = info->Processor.GroupMask[g].Mask;
							while(mask != 0){
								m_cpuLogicalThreads += static_cast<uint32_t>(mask & 1);
								mask >>= 1;
							}
						}
					}
					offset += info->Size;
				}
			}
		}

		// ── GPU 型名の取得（DXGI Adapter Description → UTF-8） ───────────────
		m_gpuName = "Unknown";
		if(m_pAdapter){
			DXGI_ADAPTER_DESC1 adapterDesc = {};
			if(SUCCEEDED(m_pAdapter->GetDesc1(&adapterDesc))){
				const int len = WideCharToMultiByte(
					CP_UTF8, 0, adapterDesc.Description, -1, nullptr, 0, nullptr, nullptr);
				if(len >1){
					m_gpuName.resize(static_cast<size_t>(len - 1));
					WideCharToMultiByte(
						CP_UTF8, 0, adapterDesc.Description, -1, m_gpuName.data(), len, nullptr, nullptr);
				}
			}
		}

		// ── DXR Tier の取得 ──────────────────────────────────
		m_dxrTierName = "Unknown";
		if(device){
			D3D12_FEATURE_DATA_D3D12_OPTIONS5 opts5 = {};
			if(SUCCEEDED(device->CheckFeatureSupport(
				D3D12_FEATURE_D3D12_OPTIONS5, &opts5, sizeof(opts5))))
			{
				switch (opts5.RaytracingTier){
				case D3D12_RAYTRACING_TIER_NOT_SUPPORTED:
					m_dxrTierName = "Not Supported";
					break;
				case D3D12_RAYTRACING_TIER_1_0:
					m_dxrTierName = "Tier 1.0";
					break;
				case D3D12_RAYTRACING_TIER_1_1:
					m_dxrTierName = "Tier 1.1";
					break;
				default:
					m_dxrTierName = "Tier 1.1+ ("
						+ std::to_string(static_cast<int>(opts5.RaytracingTier))
						+ ")";
					break;
				}
			}
		}
	}

	void PerformanceGUI::Toggle()
	{
		SetVisible(!m_visible);
	}

	void PerformanceGUI::SetVisible(bool visible)
	{
		if (m_visible == visible) return;
		m_visible = visible;
		if (m_visible)
		{
			ResetMetrics(true);
		}
	}

	bool PerformanceGUI::IsVisible() const
	{
		return m_visible;
	}

	void PerformanceGUI::ResetMetrics(bool immediateMemRefresh)
	{
		m_timerValid = false;
		m_accumSec = 0.0;
		m_accumFrames = 0;
		m_periodMinMs = FLT_MAX;
		m_periodMaxMs = 0.0f;
		if (immediateMemRefresh)
		{
			m_memUpdateAccumSec = kMemUpdateSec;
		}
	}

	void PerformanceGUI::SetRayStats(const RayStats& stats)
	{
		m_rayStats = stats;
	}
}