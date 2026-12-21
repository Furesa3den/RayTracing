#include "Core/Engine.h"
#include "Core/App.h"
#include <d3d12.h>
#include <stdio.h>
#include <Windows.h>

#include <DirectXTex.h>
#include <d3dx12.h>

Engine* g_Engine;

#pragma region Getter関数

ID3D12Device6* Engine::Device() {
	return m_pDevice.Get();
}

ID3D12GraphicsCommandList* Engine::CommandList() {
	return m_pCommandList.Get();
}

UINT Engine::CurrentBackBufferIndex() {
	return m_CurrentBackBufferIndex;
}

ID3D12Resource* Engine::GetCurrentRenderTarget() {
	return m_pRenderTargets[m_CurrentBackBufferIndex].Get();
}

const Input& Engine::GetInput() const
{
	return m_input;
}

#pragma endregion

#pragma region 描画周り

bool Engine::Init(HWND hwnd, UINT windowWidth, UINT windowHeight) {
	m_FrameBufferWidth = windowWidth;
	m_FrameBufferHeight = windowHeight;
	m_hWnd = hwnd;

	m_input.Init(hwnd);

	if (!CreateDevice()) {
		DebugLog("デバイスの生成に失敗\n");
		return false;
	}

	if (!CreateCommandQueue()) {
		DebugLog("コマンドキューの生成に失敗\n");
		return false;
	}

	if (!CreateSwapChain()) {
		DebugLog("スワップチェインの生成に失敗\n");
		return false;
	}

	if (!CreateCommandList()) {
		DebugLog("コマンドリストの生成に失敗\n");
		return false;
	}

	if (!CreateFence()) {
		DebugLog("フェンスの生成に失敗\n");
		return false;
	}

	// ビューポートとシザー矩形の生成
	CreateViewPort();
	CreateScissorRect();

	if (!CreateRenderTarget()) {
		DebugLog("レンダーターゲットの生成に失敗\n");
		return false;
	}

	if (!CreateDepthStencil()) {
		DebugLog("深度ステンシルバッファの生成に失敗\n");
		return false;
	}

	Tools::PerformanceGUI::InitDesc guiDesc = {};
	guiDesc.hWnd = m_hWnd;
	guiDesc.device = m_pDevice.Get();
	guiDesc.commandQueue = m_pQueue.Get();
	guiDesc.numFramesInFlight = FRAME_BUFFER_COUNT;
	guiDesc.rtvFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
	guiDesc.dsvFormat = DXGI_FORMAT_D32_FLOAT;
	if (!m_perfGui.Init(guiDesc)) {
		DebugLog("パフォーマンスGUIの初期化に失敗\n");
		return false;
	}

	DebugLog("描画エンジンの初期化に成功\n");
	return true;
}

void Engine::UpdateInput()
{
	m_input.Update();

	// F1でパフォーマンスGUIを切り替え
	if (m_input.IsKeyTriggered(kPerfToggleKey))
	{
		TogglePerformanceGUI();
	}

	// F2でVSyncを切り替え
	if (m_input.IsKeyTriggered(kVSyncToggleKey))
	{
		ToggleVSync();
	}
}

void Engine::BeginRender() {
	// 現在のレンダーターゲットを更新
	m_currentRenderTarget = m_pRenderTargets[m_CurrentBackBufferIndex].Get();

	// コマンドを初期化してためる準備をする
	m_pAllocator[m_CurrentBackBufferIndex]->Reset();
	m_pCommandList->Reset(m_pAllocator[m_CurrentBackBufferIndex].Get(), nullptr);

	// ビューポートとシザー矩形を設定
	m_pCommandList->RSSetViewports(1, &m_Viewport);
	m_pCommandList->RSSetScissorRects(1, &m_Scissor);

	// 現在のフレームのレンダーターゲットビューのディスクリプタヒープの開始アドレスを取得
	auto currentRtvHandle = m_pRtvHeap->GetCPUDescriptorHandleForHeapStart();
	currentRtvHandle.ptr += m_CurrentBackBufferIndex * m_RtvDescriptorSize;

	// 深度ステンシルのディスクリプタヒープの開始アドレスを取得
	auto currentDsvHandle = m_pDsvHeap->GetCPUDescriptorHandleForHeapStart();

	// レンダーターゲットが使用可能になるまで待つ
	auto barrier = CD3DX12_RESOURCE_BARRIER::Transition(
		m_currentRenderTarget,
		D3D12_RESOURCE_STATE_PRESENT,
		D3D12_RESOURCE_STATE_RENDER_TARGET);
	m_pCommandList->ResourceBarrier(1, &barrier);

	// レンダーターゲットを設定
	m_pCommandList->OMSetRenderTargets(1, &currentRtvHandle, FALSE, &currentDsvHandle);

	// レンダーターゲットをクリア
	const float clearColor[] = { 0.25f, 0.25f, 0.25f, 1.0f };
	m_pCommandList->ClearRenderTargetView(currentRtvHandle, clearColor, 0, nullptr);

	// 深度ステンシルビューをクリア
	m_pCommandList->ClearDepthStencilView(currentDsvHandle, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
}

void Engine::MoveToNextFrame(){
	// 1．今描き終わったフレームにフェンス値を紐づけてシグナルする
	const UINT64 currentFenceValue = m_nextFenceValue++;
	m_pQueue->Signal(m_pFence.Get(), currentFenceValue);
	m_fenceValue[m_CurrentBackBufferIndex] = currentFenceValue;

	// 2．次のバックバッファ番号へ切り替える
	m_CurrentBackBufferIndex = m_pSwapChain->GetCurrentBackBufferIndex();

	// 3．「次に使うバックバッファ」の前回の描画がまだ終わっていなければ、その完了だけ待つ
	const UINT64 waitValue = m_fenceValue[m_CurrentBackBufferIndex];
	if(m_pFence->GetCompletedValue() < waitValue){
		auto hr = m_pFence->SetEventOnCompletion(waitValue, m_fenceEvent);
		if (FAILED(hr)) return;
		WaitForSingleObjectEx(m_fenceEvent, INFINITE, FALSE);
	}
}

void Engine::WaitForGpu() {
	const UINT64 fenceValue = m_nextFenceValue++;
	if (FAILED(m_pQueue->Signal(m_pFence.Get(), fenceValue))) return;

	if(m_pFence->GetCompletedValue() < fenceValue){
		if(SUCCEEDED(m_pFence->SetEventOnCompletion(fenceValue, m_fenceEvent))){
			WaitForSingleObjectEx(m_fenceEvent, INFINITE, FALSE);
		}
	}
}

void Engine::EndRender() {
	// パフォーマンス GUI をバックバッファの最前面に描画（OFF 時は即時リターン）
	DrawPerformanceGUI();

	// レンダーターゲットに書き込み終わるまで待つ
	auto barrier = CD3DX12_RESOURCE_BARRIER::Transition(
		m_currentRenderTarget,
		D3D12_RESOURCE_STATE_RENDER_TARGET,
		D3D12_RESOURCE_STATE_PRESENT);
	m_pCommandList->ResourceBarrier(1, &barrier);

	// コマンドの記録を終了
	m_pCommandList->Close();

	// コマンドを実行
	ID3D12CommandList* ppCmdLists[] = { m_pCommandList.Get() };
	m_pQueue->ExecuteCommandLists(1, ppCmdLists);

	// スワップチェーンを切り替え
	const UINT syncInterval = m_vsyncEnabled ? 1 : 0;
	const UINT presentFlags = (!m_vsyncEnabled && m_tearingSupported)
		? DXGI_PRESENT_ALLOW_TEARING : 0;

	m_pSwapChain->Present(syncInterval, presentFlags);

	// 次のバックバッファへ切り替え(前フレームのGPU完了は待たずに進める)
	MoveToNextFrame();
}

void Engine::Shutdown() {
	WaitForGpu(); // GPUが参照中のリソースを解放しないよう完了待ち
	m_perfGui.Shutdown();

	if (m_fenceEvent != nullptr)
	{
		CloseHandle(m_fenceEvent);
		m_fenceEvent = nullptr;
	}
}

bool Engine::CopyToRenderTarget(ID3D12Resource* src, D3D12_RESOURCE_STATES srcState) {
	// m_currentRenderTarget は BeginRender で設定される。描画ループの外では使えない
	if (src == nullptr || m_currentRenderTarget == nullptr) return false;

	ID3D12Resource* rt = m_currentRenderTarget;

	// 遷移前: src を COPY_SOURCE へ、バックバッファを RENDER_TARGET → COPY_DEST へ
	// （src がすでに COPY_SOURCE なら、同じ状態への遷移は不正なのでバリアを省く）
	D3D12_RESOURCE_BARRIER before[2];
	UINT beforeCount = 0;
	if (srcState != D3D12_RESOURCE_STATE_COPY_SOURCE) {
		before[beforeCount++] = CD3DX12_RESOURCE_BARRIER::Transition(
			src, srcState, D3D12_RESOURCE_STATE_COPY_SOURCE);
	}
	before[beforeCount++] = CD3DX12_RESOURCE_BARRIER::Transition(
		rt, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_DEST);
	m_pCommandList->ResourceBarrier(beforeCount, before);

	// コピー実行
	m_pCommandList->CopyResource(rt, src);

	// 遷移後: バックバッファを RENDER_TARGET に戻し（EndRender が PRESENT へ遷移する）、src も元の状態に戻す
	D3D12_RESOURCE_BARRIER after[2];
	UINT afterCount = 0;
	after[afterCount++] = CD3DX12_RESOURCE_BARRIER::Transition(
		rt, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_RENDER_TARGET);
	if (srcState != D3D12_RESOURCE_STATE_COPY_SOURCE) {
		after[afterCount++] = CD3DX12_RESOURCE_BARRIER::Transition(
			src, D3D12_RESOURCE_STATE_COPY_SOURCE, srcState);
	}
	m_pCommandList->ResourceBarrier(afterCount, after);

	return true;
}

void Engine::ProcessMessage(UINT msg, WPARAM wp, LPARAM lp)
{
	if (m_perfGui.ProcessMessage(msg, wp, lp, static_cast<bool>(m_customGuiCallback))) return;

	m_input.ProcessMessage(msg, wp, lp);
}

#pragma endregion

#pragma region RayTracing

bool Engine::CheckDXRSupport()
{
	// ── DXR サポート確認 ────────────────────────────────────────────────────
	D3D12_FEATURE_DATA_D3D12_OPTIONS5 opts5 = {};
	if (FAILED(m_pDevice->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &opts5, sizeof(opts5)))
		|| opts5.RaytracingTier == D3D12_RAYTRACING_TIER_NOT_SUPPORTED)
	{
		DebugLog("このGPUはDXRに対応していません\n");
		return false;
	}
	DebugLog("DXR Tier: %d\n", (int)opts5.RaytracingTier);
	return true;
}

// 即時実行用のアロケータ・コマンドリスト・フェンスを生成する（初回の ExecuteImmediate で呼ばれる）
bool Engine::CreateImmediateContext()
{
	auto fail = [this]() {
		m_pImmediateList.Reset();
		m_pImmediateAllocator.Reset();
		m_pImmediateFence.Reset();
		return false;
	};

	auto hr = m_pDevice->CreateCommandAllocator(
		D3D12_COMMAND_LIST_TYPE_DIRECT,
		IID_PPV_ARGS(m_pImmediateAllocator.ReleaseAndGetAddressOf()));
	if (FAILED(hr)) return fail();

	// DXR のコマンド（BuildRaytracingAccelerationStructure 等）が使える ID3D12GraphicsCommandList4 で生成する
	hr = m_pDevice->CreateCommandList(
		0,
		D3D12_COMMAND_LIST_TYPE_DIRECT,
		m_pImmediateAllocator.Get(),
		nullptr,
		IID_PPV_ARGS(m_pImmediateList.ReleaseAndGetAddressOf()));
	if (FAILED(hr)) return fail();

	// 生成直後は記録状態なので閉じておく（ExecuteImmediate 側で毎回 Reset する）
	m_pImmediateList->Close();

	hr = m_pDevice->CreateFence(
		0,
		D3D12_FENCE_FLAG_NONE,
		IID_PPV_ARGS(m_pImmediateFence.ReleaseAndGetAddressOf()));
	if (FAILED(hr)) return fail();

	m_immediateFenceValue = 0;
	return true;
}

bool Engine::ExecuteImmediate(const std::function<void(ID3D12GraphicsCommandList4*)>& record)
{
	// 初回だけ専用のコンテキストを生成する
	if (!m_pImmediateList || !m_pImmediateAllocator || !m_pImmediateFence) {
		if (!CreateImmediateContext()) {
			DebugLog("即時実行用コンテキストの生成に失敗\n");
			return false;
		}
	}

	// 前回の呼び出しで完了待ちをしているため、アロケータは安全にリセットできる
	if (FAILED(m_pImmediateAllocator->Reset())) return false;
	if (FAILED(m_pImmediateList->Reset(m_pImmediateAllocator.Get(), nullptr))) return false;

	// 呼び出し側がコマンドを記録する
	record(m_pImmediateList.Get());

	if (FAILED(m_pImmediateList->Close())) return false;

	// メインのキューに投入する（描画ループの外で呼ぶ前提なので、フレームの描画と競合しない）
	ID3D12CommandList* lists[] = { m_pImmediateList.Get() };
	m_pQueue->ExecuteCommandLists(1, lists);

	// フェンスの値を進めて、GPUが完了するまで待つ
	const UINT64 waitValue = ++m_immediateFenceValue;
	if (FAILED(m_pQueue->Signal(m_pImmediateFence.Get(), waitValue))) return false;

	if (m_pImmediateFence->GetCompletedValue() < waitValue) {
		HANDLE event = CreateEvent(nullptr, FALSE, FALSE, nullptr);
		if (event == nullptr) return false;

		bool ok = SUCCEEDED(m_pImmediateFence->SetEventOnCompletion(waitValue, event))
			&& WaitForSingleObject(event, INFINITE) == WAIT_OBJECT_0;
		CloseHandle(event);
		if (!ok) return false;
	}

	return true;
}


#pragma endregion

#pragma region 生成処理

bool Engine::CreateDevice() {
#ifdef _DEBUG
	ComPtr<ID3D12Debug> debugController;
	if(SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debugController))))
	{
		debugController->EnableDebugLayer();
	}
	else
	{
		DebugLog("D3D12デバッグレイヤーの有効化に失敗\n");
	}
#endif

	auto hr = D3D12CreateDevice(
		nullptr, // 既定のアダプターを使用
		D3D_FEATURE_LEVEL_11_0, // 機能レベル11.0以上のDirect3Dデバイスを作成
		IID_PPV_ARGS(m_pDevice.ReleaseAndGetAddressOf()) // 作成したDirect3Dデバイスのポインターを受け取る
	);
	return SUCCEEDED(hr);
}

bool Engine::CreateCommandQueue() {
	D3D12_COMMAND_QUEUE_DESC desc = {};
	desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT; // 描画コマンドを実行するキュー
	desc.Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL; // 標準の優先度
	desc.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE; // フラグはなし
	desc.NodeMask = 0; // 単一GPU環境なので0

	auto hr = m_pDevice->CreateCommandQueue(
		&desc,
		IID_PPV_ARGS(m_pQueue.ReleaseAndGetAddressOf())
	);
	return SUCCEEDED(hr);
}

bool Engine::CreateSwapChain() {
	// DXGIファクトリーの生成
	ComPtr<IDXGIFactory4> factory4;
	HRESULT hr = CreateDXGIFactory1(IID_PPV_ARGS(factory4.GetAddressOf()));

	if (FAILED(hr)) return false;

	// ティアリング(VSync OFF時の無制限Present)対応チェック
	m_tearingSupported = false;
	ComPtr<IDXGIFactory5> factory5;
	if(SUCCEEDED(factory4->QueryInterface(IID_PPV_ARGS(factory5.GetAddressOf())))){
		BOOL allowTearing = FALSE;
		if(SUCCEEDED(
			factory5->CheckFeatureSupport(
				DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allowTearing, sizeof(allowTearing))
		)){
			m_tearingSupported = (allowTearing == TRUE);
		}
	}

	// スワップチェインの設定
	DXGI_SWAP_CHAIN_DESC1 desc = {};
	desc.Width = m_FrameBufferWidth; // 描画領域の幅
	desc.Height = m_FrameBufferHeight; // 描画領域の高さ
	desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; // 色の書式はRGBA 8bit
	desc.SampleDesc.Count = 1; // マルチサンプルしない
	desc.SampleDesc.Quality = 0; // 標準クオリティ
	desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; // 描画結果をレンダーターゲットとして使用
	desc.BufferCount = FRAME_BUFFER_COUNT; // バッファ数は2
	desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD; // フリップ後破棄
	// Alt+Enterでフルスクリーン切り替えを許可
	desc.Flags = m_tearingSupported	? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;

	// スワップチェインの生成
	ComPtr<IDXGISwapChain1> SwapChain1;
	hr = factory4->CreateSwapChainForHwnd(
		m_pQueue.Get(), // 描画コマンドを積んだコマンドキュー
		m_hWnd,
		&desc, // スワップチェインの設定
		nullptr,
		nullptr,
		SwapChain1.GetAddressOf() // 生成したスワップチェインのポインターを受け取る
	);
	if (FAILED(hr)) return false;

	if(m_tearingSupported){
		factory4->MakeWindowAssociation(m_hWnd, DXGI_MWA_NO_ALT_ENTER);
	}

	// IDXGISwapChain3を取得
	hr = SwapChain1->QueryInterface(IID_PPV_ARGS(m_pSwapChain.ReleaseAndGetAddressOf()));
	if (FAILED(hr)) return false;

	// バックバッファ番号を取得
	m_CurrentBackBufferIndex = m_pSwapChain->GetCurrentBackBufferIndex();

	return true;
}

bool Engine::CreateCommandList() {
	// コマンドアロケーターの生成
	HRESULT hr;
	for (size_t i = 0; i < FRAME_BUFFER_COUNT; i++) {
		hr = m_pDevice->CreateCommandAllocator(
			D3D12_COMMAND_LIST_TYPE_DIRECT, // 描画コマンドを実行するキュー
			IID_PPV_ARGS(m_pAllocator[i].ReleaseAndGetAddressOf()) // 生成したコマンドアロケーターのポインターを受け取る
		);
	}

	if (FAILED(hr)) return false;

	// コマンドリストの生成
	hr = m_pDevice->CreateCommandList(
		0, // 単一GPU環境なので0
		D3D12_COMMAND_LIST_TYPE_DIRECT, // 描画コマンドを実行するキュー
		m_pAllocator[m_CurrentBackBufferIndex].Get(), // コマンドアロケーター
		nullptr, // パイプラインステートオブジェクトは未指定
		IID_PPV_ARGS(m_pCommandList.ReleaseAndGetAddressOf()) // 生成したコマンドリストのポインターを受け取る
	);
	if (FAILED(hr)) return false;

	// コマンドリストは生成直後は記録状態になっているので、閉じておく
	m_pCommandList->Close();

	return true;
}

bool Engine::CreateFence() {
	for (auto i = 0u;i < FRAME_BUFFER_COUNT; i++) {
		m_fenceValue[i] = 0;
	}
	m_nextFenceValue = 1;

	auto hr = m_pDevice->CreateFence(
		0, // 初期値は0
		D3D12_FENCE_FLAG_NONE, // フラグはなし
		IID_PPV_ARGS(m_pFence.ReleaseAndGetAddressOf()) // 生成したフェンスのポインターを受け取る
	);

	if (FAILED(hr)) return false;

	// 同期を行うときのイベントハンドラを作成
	m_fenceEvent = CreateEvent(nullptr, FALSE, FALSE, nullptr);

	return m_fenceEvent != nullptr;
}

void Engine::CreateViewPort() {
	m_Viewport.TopLeftX = 0.0f; // ビューポート左上X座標
	m_Viewport.TopLeftY = 0.0f; // ビューポート左上Y座標
	m_Viewport.Width = static_cast<float>(m_FrameBufferWidth); // ビューポート幅
	m_Viewport.Height = static_cast<float>(m_FrameBufferHeight); // ビューポート高さ
	m_Viewport.MinDepth = 0.0f; // 深度の最小値
	m_Viewport.MaxDepth = 1.0f; // 深度の最大値
}

void Engine::CreateScissorRect() {
	m_Scissor.left = 0; // シザー矩形左上X座標
	m_Scissor.right = m_FrameBufferWidth; // シザー矩形右下X座標
	m_Scissor.top = 0; // シザー矩形左上Y座標
	m_Scissor.bottom = m_FrameBufferHeight; // シザー矩形右下Y座標
}

bool Engine::CreateRenderTarget() {
	// PRV用のディスクリプタヒープを作成
	D3D12_DESCRIPTOR_HEAP_DESC desc = {};
	desc.NumDescriptors = FRAME_BUFFER_COUNT; // ディスクリプタの数はフレームバッファの数と同じ
	desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV; // レンダーターゲットビュー用
	desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE; // シェーダーからアクセスしないのでフラグはなし

	auto hr = m_pDevice->CreateDescriptorHeap(
		&desc,
		IID_PPV_ARGS(m_pRtvHeap.ReleaseAndGetAddressOf())
	);

	if (FAILED(hr)) return false;

	// ディスクリプタのサイズを取得
	m_RtvDescriptorSize = m_pDevice->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
	D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = m_pRtvHeap->GetCPUDescriptorHandleForHeapStart();

	for (UINT i = 0; i < FRAME_BUFFER_COUNT; i++) {
		m_pSwapChain->GetBuffer(i, IID_PPV_ARGS(m_pRenderTargets[i].ReleaseAndGetAddressOf()));
		m_pDevice->CreateRenderTargetView(m_pRenderTargets[i].Get(), nullptr, rtvHandle);
		rtvHandle.ptr += m_RtvDescriptorSize;
	}

	return true;
}

bool Engine::CreateDepthStencil() {
	// DSV用のディスクリプタヒープを作成
	D3D12_DESCRIPTOR_HEAP_DESC heapDesc = {};
	heapDesc.NumDescriptors = 1; // ディスクリプタの数は1
	heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV; // 深度ステンシルビュー用
	heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE; // シェーダーからアクセスしないのでフラグはなし

	auto hr = m_pDevice->CreateDescriptorHeap(
		&heapDesc,
		IID_PPV_ARGS(&m_pDsvHeap)
	);

	if (FAILED(hr)) return false;

	// ディスクリプタのサイズを取得
	m_DsvDescriptorSize = m_pDevice->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);

	D3D12_CLEAR_VALUE dsvClearValue;
	dsvClearValue.Format = DXGI_FORMAT_D32_FLOAT; // 深度値は32bit浮動小数点
	dsvClearValue.DepthStencil.Depth = 1.0f; // 深度の初期値は1.0f
	dsvClearValue.DepthStencil.Stencil = 0; // ステンシルの初期値は0

	auto heapProp = CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_DEFAULT);
	CD3DX12_RESOURCE_DESC resourceDesc(
		D3D12_RESOURCE_DIMENSION_TEXTURE2D,
		0,
		m_FrameBufferWidth,
		m_FrameBufferHeight,
		1,
		1,
		DXGI_FORMAT_D32_FLOAT,
		1,
		0,
		D3D12_TEXTURE_LAYOUT_UNKNOWN,
		D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL | D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE);
	hr = m_pDevice->CreateCommittedResource(
		&heapProp,
		D3D12_HEAP_FLAG_NONE,
		&resourceDesc,
		D3D12_RESOURCE_STATE_DEPTH_WRITE,
		&dsvClearValue,
		IID_PPV_ARGS(m_pDepthStencilBuffer.ReleaseAndGetAddressOf())
	);

	if (FAILED(hr))
	{
		return false;
	}

	//ディスクリプタを作成
	D3D12_CPU_DESCRIPTOR_HANDLE dsvHandle = m_pDsvHeap->GetCPUDescriptorHandleForHeapStart();

	m_pDevice->CreateDepthStencilView(m_pDepthStencilBuffer.Get(), nullptr, dsvHandle);

	return true;
}

#pragma endregion

#pragma region パフォーマンス計測
void Engine::DrawPerformanceGUI(){
	// 非表示時は計測も描画も一切行わない
	if (m_currentRenderTarget == nullptr) return;
	
	auto currentRtvHandle = m_pRtvHeap->GetCPUDescriptorHandleForHeapStart();
	currentRtvHandle.ptr += m_CurrentBackBufferIndex * m_RtvDescriptorSize;

	Tools::PerformanceGUI::DrawDesc desc = {};
	desc.commandList = m_pCommandList.Get();
	desc.rtvHandle = currentRtvHandle;
	desc.viewport = m_Viewport;
	desc.scissorRect = m_Scissor;
	desc.width = m_FrameBufferWidth;
	desc.height = m_FrameBufferHeight;
	desc.vsyncEnabled = m_vsyncEnabled;
	desc.tearingSupported = m_tearingSupported;
	desc.onVSyncChanged = [this](bool enabled) { SetVSync(enabled); };
	desc.onDrawCustomGui = m_customGuiCallback;

	m_perfGui.Draw(desc);
}

void Engine::TogglePerformanceGUI() { m_perfGui.Toggle(); }

void Engine::SetCustomGuiCallback(std::function<void()> callback) {
	m_customGuiCallback = std::move(callback);
}

void Engine::SetRayStats(const PerformanceGUI::RayStats& stats) {
	m_perfGui.SetRayStats(stats);
}

bool Engine::IsPerformanceGUIVisible() const { return m_perfGui.IsVisible(); }

#pragma endregion

#pragma region VSync切り替え
void Engine::SetVSync(bool enabled){
	if (m_vsyncEnabled == enabled) return;
	m_vsyncEnabled = enabled;

	// 計測値が混ざらないよう集計をリセット
	m_perfGui.ResetMetrics();
}

void Engine::ToggleVSync() { SetVSync(!m_vsyncEnabled); }

bool Engine::IsVSyncEnabled() const { return m_vsyncEnabled; }

#pragma endregion