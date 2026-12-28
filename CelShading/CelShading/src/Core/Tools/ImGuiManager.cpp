#include "Core/Tools/ImGuiManager.h"
#include <algorithm>
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx12.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(
	HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace Tools{
	bool ImGuiManager::Init(const InitDesc& desc){
		if (!desc.hWnd || !desc.device || !desc.commandQueue) return false;

		m_hWnd = desc.hWnd;

		// 1．パフォーマンス計測モジュールの初期化
		m_perfGui.Init(desc.device);

		// 2．ImGui専用SRVディスクリプタヒープを作成
		D3D12_DESCRIPTOR_HEAP_DESC heapDesc = {};
		heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
		heapDesc.NumDescriptors = 1;
		heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
		if(FAILED(desc.device->CreateDescriptorHeap(
			&heapDesc, IID_PPV_ARGS(m_pSrvHeap.ReleaseAndGetAddressOf()))))
		{
			m_perfGui.Shutdown();
			return false;
		}

		// 3．Dear ImGui初期化
		IMGUI_CHECKVERSION();
		ImGui::CreateContext();
		ApplySidePanelStyle();

		if(!ImGui_ImplWin32_Init(m_hWnd)){
			ImGui::DestroyContext();
			m_pSrvHeap.Reset();
			m_perfGui.Shutdown();
			return false;
		}

		ImGui_ImplDX12_InitInfo initInfo = {};
		initInfo.Device = desc.device;
		initInfo.CommandQueue = desc.commandQueue;
		initInfo.NumFramesInFlight = desc.numFramesInFlight;
		initInfo.RTVFormat = desc.rtvFormat;
		initInfo.DSVFormat = desc.dsvFormat;
		initInfo.SrvDescriptorHeap = m_pSrvHeap.Get();
		initInfo.LegacySingleSrvCpuDescriptor =
			m_pSrvHeap->GetCPUDescriptorHandleForHeapStart();
		initInfo.LegacySingleSrvGpuDescriptor =
			m_pSrvHeap->GetGPUDescriptorHandleForHeapStart();

		if(!ImGui_ImplDX12_Init(&initInfo)){
			ImGui_ImplWin32_Shutdown();
			ImGui::DestroyContext();
			m_pSrvHeap.Reset();
			m_perfGui.Shutdown();
			return false;
		}

		m_imguiReady = true;
		return true;
	}

	void ImGuiManager::Shutdown(){
		if (!m_imguiReady) return;

		ImGui_ImplDX12_Shutdown();
		ImGui_ImplWin32_Shutdown();
		ImGui::DestroyContext();

		m_pSrvHeap.Reset();
		m_perfGui.Shutdown();
		m_contextProvider = nullptr;
		m_hWnd = nullptr;
		m_imguiReady = false;
	}

	bool ImGuiManager::ProcessMessage(UINT msg, WPARAM wp, LPARAM lp){
		if (!m_imguiReady || !m_visible) return false;

		ImGui_ImplWin32_WndProcHandler(m_hWnd, msg, wp, lp);

		// サイドパネル上の操作でカメラが動かないようにする
		const ImGuiIO& io = ImGui::GetIO();
		if((io.WantCaptureMouse || m_resizing)
			&& (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN || msg == WM_MBUTTONDOWN || msg == WM_MOUSEWHEEL))
		{
			return true;
		}

		if(io.WantCaptureKeyboard
			&& (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN || msg == WM_CHAR))
		{
			return true;
		}
		return false;
	}

	void ImGuiManager::Draw(const DrawDesc& desc){
		// 非表示は計測も描画も一切行わない
		if (!m_imguiReady || !m_visible || desc.commandList == nullptr) return;

		// タブを切り替えていてもグラフや平均値が途切れないよう毎フレーム更新
		m_perfGui.UpdateMetrics();

		ImGui_ImplDX12_NewFrame();
		ImGui_ImplWin32_NewFrame();
		ImGui::NewFrame();

		DrawSidePanel(desc);

		ImGui::Render();

		// DXR描画後に変わっているRTV・ヒープ・ビューポートを再設定してから描画
		desc.commandList->OMSetRenderTargets(1, &desc.rtvHandle, FALSE, nullptr);
		desc.commandList->RSSetViewports(1, &desc.viewport);
		desc.commandList->RSSetScissorRects(1, &desc.scissorRect);

		ID3D12DescriptorHeap* heaps[] = { m_pSrvHeap.Get() };
		desc.commandList->SetDescriptorHeaps(1, heaps);

		ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), desc.commandList);
	}

	void ImGuiManager::ApplySidePanelStyle() {
		ImGui::StyleColorsDark();
		ImGuiStyle& style = ImGui::GetStyle();
		style.WindowRounding = 0.0f;
		style.WindowBorderSize = 1.0f;
		style.WindowPadding = ImVec2(10.0f, 8.0f);
		style.FrameRounding = 3.0f;
		style.GrabRounding = 3.0f;
		style.TabRounding = 3.0f;
		style.ScrollbarRounding = 3.0f;
		style.ItemSpacing = ImVec2(8.0f, 5.0f);

		ImVec4* colors = style.Colors;
		colors[ImGuiCol_WindowBg] = ImVec4(0.08f, 0.09f, 0.11f, 0.86f);
		colors[ImGuiCol_ChildBg] = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
		colors[ImGuiCol_Border] = ImVec4(0.24f, 0.27f, 0.34f, 0.75f);
		colors[ImGuiCol_Header] = ImVec4(0.18f, 0.24f, 0.34f, 0.80f);
		colors[ImGuiCol_HeaderHovered] = ImVec4(0.24f, 0.33f, 0.46f, 0.90f);
		colors[ImGuiCol_HeaderActive] = ImVec4(0.28f, 0.40f, 0.56f, 1.00f);
		colors[ImGuiCol_Tab] = ImVec4(0.13f, 0.16f, 0.22f, 0.90f);
		colors[ImGuiCol_TabHovered] = ImVec4(0.24f, 0.35f, 0.50f, 0.95f);
		colors[ImGuiCol_TabSelected] = ImVec4(0.22f, 0.34f, 0.52f, 1.00f);
	}

	void ImGuiManager::DrawSidePanel(const DrawDesc& desc){
		const float screenW = static_cast<float>(desc.width);
		const float screenH = static_cast<float>(desc.height);
		const float maxWidth = (std::max)(kMinPanelWidth, screenW * kMaxPanelRatio);
		m_panelWidth = std::clamp(m_panelWidth, kMinPanelWidth, maxWidth);

		const float panelX = (m_dockSide == DockSide::Right)
			? (screenW - m_panelWidth) : 0.0f;

		// 内側の境界ドラッグによる幅リサイズ
		HandleResizeEdge(desc, panelX);

		ImGui::SetNextWindowPos(ImVec2(panelX, 0.0f), ImGuiCond_Always);
		ImGui::SetNextWindowSize(ImVec2(m_panelWidth, screenH), ImGuiCond_Always);

		constexpr ImGuiWindowFlags flags =
			ImGuiWindowFlags_NoTitleBar
			| ImGuiWindowFlags_NoMove
			| ImGuiWindowFlags_NoResize
			| ImGuiWindowFlags_NoCollapse
			| ImGuiWindowFlags_NoSavedSettings
			| ImGuiWindowFlags_NoBringToFrontOnFocus;

		if(ImGui::Begin("##SidePanelRoot", nullptr, flags)){
			// ―― カスタムヘッダー ――――――――――
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted("DXR Inspector");

			// 右寄せコントロール(ドック左右切り替え / 閉じる)
			constexpr float kButtonsWindth = 104.0f;
			const float rightX = ImGui::GetWindowContentRegionMax().x - kButtonsWindth;
			if(rightX>ImGui::GetCursorPosX()){
				ImGui::SameLine(rightX);
			}
			else{
				ImGui::SameLine();
			}

			const char* dockLabel = (m_dockSide == DockSide::Right) ? "< Left" : "Right >";
			if(ImGui::SmallButton(dockLabel)) {
				m_dockSide = (m_dockSide == DockSide::Right) ? DockSide::Left : DockSide::Right;
			}
			ImGui::SameLine();
			if(ImGui::SmallButton("Hide")){
				SetVisible(false);
			}
			if(ImGui::IsItemHovered()){
				ImGui::SetTooltip("Toggle Panel [F1]");
			}

			ImGui::Separator();

			// シーンコンテキストを最新化
			SceneControlContext sceneCtx = {};
			const bool hasSceneCtx = static_cast<bool>(m_contextProvider);
			if(hasSceneCtx) {
				sceneCtx = m_contextProvider();
			}

			// ―― タブバー ―――――――――――――――
			constexpr ImGuiTabBarFlags tabFlags =
				ImGuiTabBarFlags_FittingPolicyScroll
				| ImGuiTabBarFlags_NoCloseWithMiddleMouseButton;

			if(ImGui::BeginTabBar("##InspectorTabs", tabFlags)){
				// 1．パフォーマンス
				if(ImGui::BeginTabItem("Performance")){
					if(ImGui::BeginChild("##PerfScroll", ImVec2(0.0f, 0.0f), false)){
						PerformanceGUI::DrawDesc perfDesc = {};
						perfDesc.width = desc.width;
						perfDesc.height = desc.height;
						perfDesc.vsyncEnabled = desc.vsyncEnabled;
						perfDesc.tearingSupported = desc.tearingSupported;
						perfDesc.onVSyncChanged = desc.onVSyncChanged;
						m_perfGui.DrawContents(perfDesc);
					}
					ImGui::EndChild();
					ImGui::EndTabItem();
				}

				// 2．モデル・アニメーション
				if(ImGui::BeginTabItem("Model / Anim")) {
					if (ImGui::BeginChild("##ModelAnimScroll", ImVec2(0.0f, 0.0f), false))
					{
						if (hasSceneCtx) m_sceneGui.DrawModelAnimTab(sceneCtx);
						else ImGui::TextDisabled("No active scene controls.");
					}
					ImGui::EndChild();
					ImGui::EndTabItem();
				}

				// 3．シェーダー
				if(ImGui::BeginTabItem("Shader")){
					if(ImGui::BeginChild("##ShaderScroll", ImVec2(0.0f, 0.0f), false)) {
						if (hasSceneCtx) m_sceneGui.DrawShaderTab(sceneCtx);
						else ImGui::TextDisabled("No active shader tuning.");
					}
					ImGui::EndChild();
					ImGui::EndTabItem();
				}

				// 4．ポストプロセス
				if(ImGui::BeginTabItem("Post Process")){
					if(ImGui::BeginChild("##PostScroll", ImVec2(0.0f, 0.0f), false)){
						if (hasSceneCtx)m_sceneGui.DrawPostProcessTab(sceneCtx);
						else ImGui::TextDisabled("No active post-process controls.");
					}
					ImGui::EndChild();
					ImGui::EndTabItem();
				}
				ImGui::EndTabBar();
			}

			// ホバー・ドラッグ中のリサイズ境界線をハイライト描画
			if(m_resizing || ImGui::GetMouseCursor() == ImGuiMouseCursor_ResizeEW) {
				const float lineX = (m_dockSide == DockSide::Right)
					? panelX : (panelX + m_panelWidth - 2.0f);
				ImGui::GetForegroundDrawList()->AddRectFilled(
					ImVec2(lineX, 0.0f),
					ImVec2(lineX + 2.0f, screenH),
					IM_COL32(100, 165, 255, 220));
			}
		}
		ImGui::End();
	}

	void ImGuiManager::HandleResizeEdge(const DrawDesc& desc, float panelX){
		const float screenW = static_cast<float>(desc.width);
		const float screenH = static_cast<float>(desc.height);

		const float edgeX = (m_dockSide == DockSide::Right)
			? panelX : (panelX + m_panelWidth - kResizeEdgeWidth);

		const ImVec2 edgeMin(edgeX, 0.0f);
		const ImVec2 edgeMax(edgeX + kResizeEdgeWidth, screenH);
		const bool hovered = ImGui::IsMouseHoveringRect(edgeMin, edgeMax, false);

		if(hovered || m_resizing) {
			ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
		}

		if(hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)){
			m_resizing = true;
		}

		if(m_resizing){
			if(ImGui::IsMouseDown(ImGuiMouseButton_Left)){
				const float mouseX = ImGui::GetIO().MousePos.x;
				const float targetWidth = (m_dockSide == DockSide::Right)
					? (screenW - mouseX) : mouseX;
				const float maxWidth = (std::max)(kMinPanelWidth, screenW * kMaxPanelRatio);
				m_panelWidth = std::clamp(targetWidth, kMinPanelWidth, maxWidth);
			}
			else{
				m_resizing = false;
			}
		}
	}

	void ImGuiManager::SetSceneControlContextProvider(std::function<SceneControlContext()> provider){
		m_contextProvider = std::move(provider);
	}

	void ImGuiManager::SetRayStats(const PerformanceGUI::RayStats& stats){
		m_perfGui.SetRayStats(stats);
	}

	void ImGuiManager::ResetPerformanceMetrics(bool immediateMemRefresh) {
		m_perfGui.ResetMetrics(immediateMemRefresh);
	}

	void ImGuiManager::Toggle() { SetVisible(!m_visible); }

	void ImGuiManager::SetVisible(bool visible) {
		if (m_visible == visible) return;
		m_visible = visible;
		m_resizing = false;
		if (m_visible) {
			m_perfGui.ResetMetrics(true);
		}
	}

	bool ImGuiManager::IsVisible() const { return m_visible; }

	void ImGuiManager::SetDockSide(DockSide side) { m_dockSide = side; }

	ImGuiManager::DockSide ImGuiManager::GetDockSide() const { return m_dockSide; }
}