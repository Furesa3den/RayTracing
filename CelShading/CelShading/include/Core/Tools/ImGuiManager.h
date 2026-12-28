#pragma once
#include <functional>
#include <Windows.h>
#include <d3d12.h>

#include "Core/ComPtr.h"
#include "Core/Tools/PerformanceGUI.h"
#include "Core/Tools/SceneControlGUI.h"

namespace Tools{
	class ImGuiManager
	{
	public:
		enum class DockSide
		{
			Left, Right,
		};

		struct InitDesc
		{
			HWND hWnd = nullptr;
			ID3D12Device* device = nullptr;
			ID3D12CommandQueue* commandQueue = nullptr;
			UINT numFramesInFlight = 2;
			DXGI_FORMAT rtvFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
			DXGI_FORMAT dsvFormat = DXGI_FORMAT_D32_FLOAT;
		};

		struct DrawDesc
		{
			ID3D12GraphicsCommandList* commandList = nullptr;
			D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = {};
			D3D12_VIEWPORT viewport = {};
			D3D12_RECT scissorRect = {};
			UINT width = 0;
			UINT height = 0;
			bool vsyncEnabled = true;
			bool tearingSupported = false;
			std::function<void(bool)> onVSyncChanged;
		};

	public:
		bool Init(const InitDesc& desc);
		void Draw(const DrawDesc& desc);
		void Shutdown();
		bool ProcessMessage(UINT msg, WPARAM wp, LPARAM lp);

		void SetSceneControlContextProvider(std::function<SceneControlContext()> provider);
		void SetRayStats(const PerformanceGUI::RayStats& stats);
		void ResetPerformanceMetrics(bool immediateMemRefresh = false);

		void Toggle();
		void SetVisible(bool visible);
		bool IsVisible() const;

		void SetDockSide(DockSide side);
		DockSide GetDockSide() const;

	private:
		void ApplySidePanelStyle();
		void DrawSidePanel(const DrawDesc& desc);
		void HandleResizeEdge(const DrawDesc& desc, float panelX);

	private:
		static constexpr float kDefaultPanelWidth = 370.0f;
		static constexpr float kMinPanelWidth = 300.0f;
		static constexpr float kMaxPanelRatio = 0.60f;
		static constexpr float kResizeEdgeWidth = 6.0f;

		HWND m_hWnd = nullptr;
		bool m_imguiReady = false;
		bool m_visible = true;
		DockSide m_dockSide = DockSide::Right;
		float m_panelWidth = kDefaultPanelWidth;
		bool m_resizing = false;

		ComPtr<ID3D12DescriptorHeap> m_pSrvHeap = nullptr;

		PerformanceGUI m_perfGui;
		SceneControlGUI m_sceneGui;
		std::function<SceneControlContext()> m_contextProvider;
	};
}