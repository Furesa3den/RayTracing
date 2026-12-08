#include "Scene/RayTracingScene.h"
#include "Core/App.h"
#include "Core/Math.h"
#include "Objects/AssimpLoader.h"
#include <d3dx12.h>
#include <DirectXMath.h>

#include "Graphics/Material.h"


using namespace DirectX;


// ─────────────────────────────────────────────────────────────────────────────
//  汎用バッファ生成ヘルパー
// ─────────────────────────────────────────────────────────────────────────────
ComPtr<ID3D12Resource> RayTracingScene::CreateBuffer(
	UINT64 size,
	D3D12_RESOURCE_FLAGS flags,
	D3D12_RESOURCE_STATES initialState,
	D3D12_HEAP_TYPE heapType)
{
	auto heapProp = CD3DX12_HEAP_PROPERTIES(heapType);
	auto desc = CD3DX12_RESOURCE_DESC::Buffer(size, flags);

	ComPtr<ID3D12Resource> buf;
	g_Engine->Device()->CreateCommittedResource(
		&heapProp, D3D12_HEAP_FLAG_NONE, &desc,
		initialState, nullptr,
		IID_PPV_ARGS(buf.GetAddressOf()));
	return buf;
}

// ─────────────────────────────────────────────────────────────────────────────
//  Init
// ─────────────────────────────────────────────────────────────────────────────
bool RayTracingScene::Init()
{
	auto device = g_Engine->Device();

	// ── DXR サポート確認 ────────────────────────────────────────────────────
	if (!g_Engine->CheckDXRSupport()) return false;

	// ── モデルセットアップ ──────────────────────────────────────────────────────
	m_totalMeshes = 0;

	m_models[0] = new Objects::Models::Alicia();
	m_meshBase[0] = m_totalMeshes;
	m_totalMeshes += static_cast<UINT>(m_models[0]->GetMeshes().size());

	m_models[1] = new Objects::Models::LiveStage();
	m_models[1]->SetScale(100.0f);
	m_meshBase[1] = m_totalMeshes;
	m_totalMeshes += static_cast<UINT>(m_models[1]->GetMeshes().size());

	// テクスチャはDXRヒープ生成後にロードするため、ここではモデルデータのみ

	// ── カメラセットアップ ──────────────────────────────────────────────────────
	m_distance = 120.0f;
	auto eyePos = XMFLOAT3(0.0f, 120.0f, m_distance);
	auto targetPos = XMFLOAT3(0.0f, 120.0f, 0.0f);
	auto upward = XMFLOAT3(0.0f, 1.0f, 0.0f);
	float fov = XMConvertToRadians(60.0f);
	float aspect = static_cast<float>(WINDOW_WIDTH) / static_cast<float>(WINDOW_HEIGHT);
	m_camera = new Objects::Camera(eyePos, targetPos, upward, fov, aspect);

	// ── ライトセットアップ ──────────────────────────────────────────────────────
	m_dirLightCB = DirectionalLightCB{
		// 光の進行方向。左上手前から照らす平行光源
		.direction = NormalizeFloat3(0.577f, -0.577f, -0.577f),
		.intensity = 0.0f,
		.color = {1.0f, 1.0f, 1.0f},
		.padding = 1.0f
	};
	m_spotLightTarget = XMFLOAT3(0.0f, 100.0f, 0.0f);
	m_spotLightCB[0] = SpotLightCB{
		.position = {0.0f, 800.0f, 1000.0f},
		.range = 10000.0f,
		.direction = NormalizeFloat3(
			m_spotLightTarget.x,
			m_spotLightTarget.y - 800.0f,
			m_spotLightTarget.z - 1000.0f),
		.innerCos = cosf(XMConvertToRadians(10.0f)),
		.color = {1.0f, 1.0f, 1.0f},
		.outerCos = cosf(XMConvertToRadians(10.0f)),
		.intensity = 0.7f,
		.padding = {1.0f, 1.0f, 1.0f}
	};
	m_spotLightCB[1] = SpotLightCB{
		.position = {1000.0f, 500.0f, 30.0f},
		.range = 7500.0f,
		.direction = NormalizeFloat3(-1000.0f, -550.0f, -50.0f),
		.innerCos = cosf(XMConvertToRadians(10.0f)),
		.color = {1.0f, 0.0f, 0.0f},
		.outerCos = cosf(XMConvertToRadians(12.0f)),
		.intensity = 0.7f,
		.padding = {1.0f, 1.0f, 1.0f}
	};
	m_spotLightCB[2] = SpotLightCB{
		.position = {-1000.0f, 500.0f, 30.0f},
		.range = 7500.0f,
		.direction = NormalizeFloat3(1000.0f, -550.0f, -50.0f),
		.innerCos = cosf(XMConvertToRadians(10.0f)),
		.color = {0.0f, 0.0f, 1.0f},
		.outerCos = cosf(XMConvertToRadians(12.0f)),
		.intensity = 0.7f,
		.padding = {1.0f, 1.0f, 1.0f}
	};

	// ── 定数バッファ ────────────────────────────────────────────────────────
	for (size_t i = 0; i < Engine::FRAME_BUFFER_COUNT; i++) {
		m_rayTracingCB[i] = new ConstantBuffer(sizeof(RayTracingCB));
		if (!m_rayTracingCB[i]->IsValid()) {
			DebugLog("レイトレ用定数バッファの生成に失敗\n");
			return false;
		}
	}

	// ── BLAS 構築 ────────────────────────────────────────────────────────
	// コマンドの記録・実行・完了待ちは Engine::ExecuteImmediate に任せる。
	// ここでは各メッシュの入力情報とバッファを用意し、ビルドコマンドは後でまとめて記録する。
	// geomDescs / blasDescs は ExecuteImmediate の間も生きている必要があるので vector で保持する。
	// BLAS は全モデルのメッシュを通し番号 g で管理する（モデルごとに独立した BLAS を持つ）
	if (!BuildBLAS())
	{
		DebugLog("BLAS の構築に失敗\n");
		return false;
	}

	// ── TLAS 構築 ────────────────────────────────────────────────────────
	// インスタンスデスクをアップロードバッファに書き込む
	if (!BuildTLAS())
	{
		DebugLog("TLAS の構築に失敗\n");
		return false;
	}

	// ── ルートシグネチャ / レイトレーシングパイプライン ────────────────────────────────────────────────────
	if (!m_pipeline.Init()) { return false; }

	// ── 出力バッファ（UAV）/ DXR ディスクリプタヒープ ─────────────────────
	if (!CreateOutputBuffer()) { return false; }
	if (!CreateDxrDescriptorHeap()) { return false; }

	// ── テクスチャロード（ヒープ生成後に行う） ──────────────────────────────
	for (UINT m = 0; m < kModelCount; m++) {
		// モデルごとに、通し番号に対応するスロット位置からテクスチャを書き込む
		m_models[m]->LoadMaterial(m_dxrDescHeap, m_dxrDescIncrementSize,
			SLOT_TEX_BEGIN + m_meshBase[m] * SLOT_PER_MESH, SLOT_PER_MESH);
	}

	// ── シェーダーテーブル ──────────────────────────────────────────────────
	std::vector<HitGroupRecordInput> hitRecords(m_totalMeshes);
	const D3D12_GPU_DESCRIPTOR_HANDLE heapGpuStart = m_dxrDescHeap->GetGPUDescriptorHandleForHeapStart();

	for (UINT m = 0; m < kModelCount; m++)
	{
		const auto& materials = m_models[m]->GetMaterialParams();
		const auto& shaderTypes = m_models[m]->GetShaderTypes();
		const UINT meshCount = static_cast<UINT>(materials.size());

		for (UINT i = 0; i < meshCount; i++)
		{
			const UINT g = m_meshBase[m] + i;
			D3D12_GPU_DESCRIPTOR_HANDLE srvHandle = heapGpuStart;
			srvHandle.ptr += (SLOT_TEX_BEGIN + g * SLOT_PER_MESH) * m_dxrDescIncrementSize;

			hitRecords[g] = {
				.shaderType = shaderTypes[i],
				.srvTableHandle = srvHandle,
				.material = materials[i],
			};
		}
	}

	if (!m_pipeline.BuildShaderTable(hitRecords)) { return false; }

	DebugLog("レイトレーシングシーンの初期化に成功\n");
	return true;
}

// ─────────────────────────────────────────────────────────────────────────────
//  Update
// ─────────────────────────────────────────────────────────────────────────────
void RayTracingScene::Update()
{
	const auto& input = g_Engine->GetInput();

	float wheel = input.GetMouseWheel();
	if (wheel != 0.0f)
	{
		m_camera->Zoom(-wheel * 3.0f);
	}

	if (input.IsMouseDown(MouseButton::Left))
	{
		MousePos delta = input.GetMouseDelta();

		if (delta.x != 0 || delta.y != 0)
		{
			m_camera->Orbit(-delta.x * 0.005f, delta.y * 0.005f);
		}
	}

	bool aimMoved = false;
	if (input.IsKeyDown(VK_LEFT))	{ m_spotLightTarget.x -= 5.0f; aimMoved = true; }
	if(input.IsKeyDown(VK_RIGHT))	{ m_spotLightTarget.x += 5.0f; aimMoved = true;	}
	if (input.IsKeyDown(VK_UP))		{ m_spotLightTarget.y += 5.0f; aimMoved = true;	}
	if(input.IsKeyDown(VK_DOWN))	{ m_spotLightTarget.y -= 5.0f; aimMoved = true;	}

	if(aimMoved){
		const auto& pos = m_spotLightCB[0].position;
		m_spotLightCB[0].direction = NormalizeFloat3(
			m_spotLightTarget.x - pos.x,
			m_spotLightTarget.y - pos.y,
			m_spotLightTarget.z - pos.z);
	}

	auto currentIndex = g_Engine->CurrentBackBufferIndex();
	auto cb = m_rayTracingCB[currentIndex]->GetPtr<RayTracingCB>();
	cb->ViewInv = XMMatrixInverse(nullptr, m_camera->View());
	cb->ProjInv = XMMatrixInverse(nullptr, m_camera->ProjectView());
	cb->DirLight = m_dirLightCB;
	for (int i = 0; i < 3; i++)
	{
		cb->SpotLight[i] = m_spotLightCB[i];
	}
	cb->AmbientColor = { 0.1f, 0.1f, 0.1f };
	cb->Padding = 0.0f;
}

// ─────────────────────────────────────────────────────────────────────────────
//  Draw
// ─────────────────────────────────────────────────────────────────────────────
void RayTracingScene::Draw()
{
	if (!m_pipeline.IsValid() || !m_outputBuffer) return;

	auto currentIndex = g_Engine->CurrentBackBufferIndex();
	auto cmdList = g_Engine->CommandList();

	// DXR コマンド発行用に ID3D12GraphicsCommandList4 を取得
	ComPtr<ID3D12GraphicsCommandList4> dxrCmdList;
	cmdList->QueryInterface(IID_PPV_ARGS(dxrCmdList.GetAddressOf()));
	if (!dxrCmdList) return;

	// ── BLAS更新 ──────────────────────────────
	UpdateBLAS(dxrCmdList.Get());

	// ── TLAS更新 ──────────────────────────────
	UpdateTLAS(dxrCmdList.Get());

	// ── パイプライン / ルートシグネチャのセット ──────────────────────────────
	dxrCmdList->SetComputeRootSignature(m_pipeline.GetGlobalRootSignature());
	dxrCmdList->SetPipelineState1(m_pipeline.GetStateObject());

	// ── ディスクリプタヒープのバインド ──────────────────────────────────────
	ID3D12DescriptorHeap* heaps[] = { m_dxrDescHeap.Get() };
	dxrCmdList->SetDescriptorHeaps(1, heaps);

	// スロット0: 出力UAV
	dxrCmdList->SetComputeRootDescriptorTable(
		0, m_dxrDescHeap->GetGPUDescriptorHandleForHeapStart());

	// スロット1: TLAS SRV
	D3D12_GPU_DESCRIPTOR_HANDLE tlasSrvHandle = m_dxrDescHeap->GetGPUDescriptorHandleForHeapStart();
	tlasSrvHandle.ptr += SLOT_TLAS_SRV * m_dxrDescIncrementSize;
	dxrCmdList->SetComputeRootDescriptorTable(1, tlasSrvHandle);

	// スロット2: カメラ定数 CBV（直接アドレス指定）
	dxrCmdList->SetComputeRootConstantBufferView(2, m_rayTracingCB[currentIndex]->GetAddress());

	// ── DispatchRays ────────────────────────────────────────────────────────
	D3D12_DISPATCH_RAYS_DESC dispatchDesc = m_pipeline.MakeDispatchRaysDesc(WINDOW_WIDTH, WINDOW_HEIGHT);
	dxrCmdList->DispatchRays(&dispatchDesc);

	// ── 出力バッファ（UAV）→ スワップチェイン RT へコピー ──────────────────
	// バリアとコピーは Engine 側が行う（出力バッファは UAV 状態のまま渡す）
	g_Engine->CopyToRenderTarget(m_outputBuffer.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
}

bool RayTracingScene::BuildBLAS()
{
	m_blas.resize(m_totalMeshes);
	m_blasScratch.resize(m_totalMeshes);
	m_blasGeomDescs.resize(m_totalMeshes);
	m_blasBuildDescs.resize(m_totalMeshes);

	for (size_t g = 0; g < m_totalMeshes; g++)
	{
		// 通し番号 g から、所属モデルとモデル内メッシュ番号を求める
		UINT m = kModelCount - 1;
		while (m > 0 && m_meshBase[m] > g) m--;
		const size_t i = g - m_meshBase[m];
		Objects::Model* model = m_models[m];
		const bool isDynamic = model->HasSkeleton();

		auto& geomDesc = m_blasGeomDescs[g]; // vector の要素なので、ポインタが ExecuteImmediate まで有効
		geomDesc.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
		geomDesc.Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
		geomDesc.Triangles.VertexBuffer.StartAddress = model->GetVertexBuffers()[i]->GetResource()->
			GetGPUVirtualAddress();
		geomDesc.Triangles.VertexBuffer.StrideInBytes = sizeof(Vertex);
		geomDesc.Triangles.VertexCount = static_cast<UINT>(model->GetMeshes()[i].Vertices.size());
		geomDesc.Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT; // Position は先頭3要素
		geomDesc.Triangles.IndexBuffer = model->GetIndexBuffers()[i]->GetResource()->GetGPUVirtualAddress();
		geomDesc.Triangles.IndexCount = static_cast<UINT>(model->GetMeshes()[i].Indices.size());
		geomDesc.Triangles.IndexFormat = DXGI_FORMAT_R32_UINT;
		geomDesc.Triangles.Transform3x4 = 0;

		D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS blasInputs = {};
		blasInputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
		blasInputs.Flags = isDynamic
			? D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_UPDATE | D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD
			: D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
		blasInputs.NumDescs = 1;
		blasInputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
		blasInputs.pGeometryDescs = &geomDesc;

		D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO blasInfo = {};
		g_Engine->Device()->GetRaytracingAccelerationStructurePrebuildInfo(&blasInputs, &blasInfo);

		// ビルド用・更新用の大きいほうでスクラッチバッファを確保
		// Windows.hのmaxマクロ衝突を避けるため(std::max)と括弧で囲む
		const UINT64 scratchSize = isDynamic
			? (std::max)(blasInfo.ScratchDataSizeInBytes, blasInfo.UpdateScratchDataSizeInBytes)
			: blasInfo.ScratchDataSizeInBytes;

		m_blasScratch[g] = CreateBuffer(
			scratchSize,
			D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
			D3D12_RESOURCE_STATE_COMMON);

		m_blas[g] = CreateBuffer(
			blasInfo.ResultDataMaxSizeInBytes,
			D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
			D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);

		auto& blasDesc = m_blasBuildDescs[g];
		blasDesc.Inputs = blasInputs;
		blasDesc.DestAccelerationStructureData = m_blas[g]->GetGPUVirtualAddress();
		blasDesc.ScratchAccelerationStructureData = m_blasScratch[g]->GetGPUVirtualAddress();
	}

	// 全メッシュの BLAS ビルドを記録して GPU で実行し、完了まで待つ
	bool blasOk = g_Engine->ExecuteImmediate([&](ID3D12GraphicsCommandList4* cmd)
		{
			for (size_t i = 0; i < m_blasBuildDescs.size(); i++)
			{
				cmd->BuildRaytracingAccelerationStructure(&m_blasBuildDescs[i], 0, nullptr);

				// BLASビルド完了バリア（TLAS が参照する前に保証）
				D3D12_RESOURCE_BARRIER uavBarrier = CD3DX12_RESOURCE_BARRIER::UAV(m_blas[i].Get());
				cmd->ResourceBarrier(1, &uavBarrier);
			}
		});

	// 静的モデルのスクラッチバッファは初回ビルド後に不要なので解放(省略可)
	for(size_t g = 0; g<m_totalMeshes; g++){
		UINT m = kModelCount - 1;
		while (m > 0 && m_meshBase[m] > g) m--;
		if(!m_models[m]->HasSkeleton())
		{
			m_blasScratch[g].Reset();
		}
	}

	return blasOk;
}

void RayTracingScene::UpdateBLAS(ID3D12GraphicsCommandList4* cmd){
	const UINT meshCount = static_cast<UINT>(m_models[0]->GetMeshes().size());

	for(UINT i = 0; i<meshCount; ++i){
		const UINT g = m_meshBase[0] + i;
		auto desc = m_blasBuildDescs[g];
		desc.Inputs.Flags |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PERFORM_UPDATE;
		desc.SourceAccelerationStructureData = m_blas[g]->GetGPUVirtualAddress();

		cmd->BuildRaytracingAccelerationStructure(&desc, 0, nullptr);

		D3D12_RESOURCE_BARRIER uavBarrier = CD3DX12_RESOURCE_BARRIER::UAV(m_blas[g].Get());
		cmd->ResourceBarrier(1, &uavBarrier);
	}
}

bool RayTracingScene::BuildTLAS()
{
	UINT64 instanceDescSize = sizeof(D3D12_RAYTRACING_INSTANCE_DESC) * m_totalMeshes;
	m_instanceDescBuffer = CreateBuffer(
		instanceDescSize,
		D3D12_RESOURCE_FLAG_NONE,
		D3D12_RESOURCE_STATE_GENERIC_READ,
		D3D12_HEAP_TYPE_UPLOAD);

	m_instanceDescBuffer->Map(0, nullptr, reinterpret_cast<void**>(&m_mappedInstanceDescs));

	// インスタンスデスクの生成は各モデル（Model::CreateTLAS）に任せる
	for (UINT m = 0; m < kModelCount; m++)
	{
		m_models[m]->CreateTLAS(m_mappedInstanceDescs, m_meshBase[m], m_blas);
	}

	D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS tlasInputs = {};
	tlasInputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
	tlasInputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
	tlasInputs.NumDescs = m_totalMeshes;
	tlasInputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
	tlasInputs.InstanceDescs = m_instanceDescBuffer->GetGPUVirtualAddress();

	D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO tlasInfo = {};
	g_Engine->Device()->GetRaytracingAccelerationStructurePrebuildInfo(&tlasInputs, &tlasInfo);

	m_tlasScratch = CreateBuffer(
		tlasInfo.ScratchDataSizeInBytes,
		D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
		D3D12_RESOURCE_STATE_COMMON);

	m_tlas = CreateBuffer(
		tlasInfo.ResultDataMaxSizeInBytes,
		D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
		D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);

	m_tlasBuildDesc.Inputs = tlasInputs;
	m_tlasBuildDesc.DestAccelerationStructureData = m_tlas->GetGPUVirtualAddress();
	m_tlasBuildDesc.ScratchAccelerationStructureData = m_tlasScratch->GetGPUVirtualAddress();

	// TLAS ビルドを記録して GPU で実行し、完了まで待つ
	bool tlasOk = g_Engine->ExecuteImmediate([&](ID3D12GraphicsCommandList4* cmd)
		{
			cmd->BuildRaytracingAccelerationStructure(&m_tlasBuildDesc, 0, nullptr);
		});

	return tlasOk;
}

void RayTracingScene::UpdateTLAS(ID3D12GraphicsCommandList4* cmd)
{
	// 1．移動・回転したモデルだけInstanceDescを書き換える
	m_models[0]->CreateTLAS(m_mappedInstanceDescs, m_meshBase[0], m_blas);

	// 2．TLASを再構築
	cmd->BuildRaytracingAccelerationStructure(&m_tlasBuildDesc, 0, nullptr);

	// 3．構築完了を待ってからDispatchRaysさせるためのUAVバリア
	D3D12_RESOURCE_BARRIER uavBarrier = CD3DX12_RESOURCE_BARRIER::UAV(m_tlas.Get());
	cmd->ResourceBarrier(1, &uavBarrier);
}

// ─────────────────────────────────────────────────────────────────────────────
//  出力バッファ（Texture2D UAV）生成
// ─────────────────────────────────────────────────────────────────────────────
bool RayTracingScene::CreateOutputBuffer()
{
	auto desc = CD3DX12_RESOURCE_DESC::Tex2D(
		DXGI_FORMAT_R8G8B8A8_UNORM,
		WINDOW_WIDTH, WINDOW_HEIGHT,
		1, 1, 1, 0,
		D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);

	auto heapProp = CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_DEFAULT);
	HRESULT hr = g_Engine->Device()->CreateCommittedResource(
		&heapProp, D3D12_HEAP_FLAG_NONE, &desc,
		D3D12_RESOURCE_STATE_UNORDERED_ACCESS, nullptr,
		IID_PPV_ARGS(m_outputBuffer.GetAddressOf()));
	if (FAILED(hr)) {
		DebugLog("レイトレ出力バッファの生成に失敗\n");
		return false;
	}
	return true;
}

// ─────────────────────────────────────────────────────────────────────────────
//  DXR 用ディスクリプタヒープの生成とビュー登録
//
//  スロット:
//    SLOT_OUTPUT_UAV (0)  出力画像  UAV
//    SLOT_TLAS_SRV   (1)  TLAS      SRV
//    SLOT_TEX_BEGIN  (2～) テクスチャ SRV × メッシュ数
// ─────────────────────────────────────────────────────────────────────────────
bool RayTracingScene::CreateDxrDescriptorHeap()
{
	auto device = g_Engine->Device();
	UINT totalSlots = SLOT_TEX_BEGIN + m_totalMeshes * SLOT_PER_MESH; // UAV + TLAS + (テクスチャ+VB+IB)×n

	D3D12_DESCRIPTOR_HEAP_DESC heapDesc = {};
	heapDesc.NumDescriptors = totalSlots;
	heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
	heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
	heapDesc.NodeMask = 0;

	HRESULT hr = device->CreateDescriptorHeap(&heapDesc,
		IID_PPV_ARGS(m_dxrDescHeap.GetAddressOf()));
	if (FAILED(hr)) { DebugLog("DXRディスクリプタヒープの生成に失敗\n"); return false; }

	m_dxrDescIncrementSize = device->GetDescriptorHandleIncrementSize(
		D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

	// SLOT_OUTPUT_UAV: 出力バッファの UAV
	{
		auto cpuHandle = m_dxrDescHeap->GetCPUDescriptorHandleForHeapStart();
		cpuHandle.ptr += SLOT_OUTPUT_UAV * m_dxrDescIncrementSize;
		m_outputUAVCpuHandle = cpuHandle;

		auto gpuHandle = m_dxrDescHeap->GetGPUDescriptorHandleForHeapStart();
		gpuHandle.ptr += SLOT_OUTPUT_UAV * m_dxrDescIncrementSize;
		m_outputUAVGpuHandle = gpuHandle;

		D3D12_UNORDERED_ACCESS_VIEW_DESC uavDesc = {};
		uavDesc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
		uavDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		device->CreateUnorderedAccessView(m_outputBuffer.Get(), nullptr, &uavDesc, cpuHandle);
	}

	// SLOT_TLAS_SRV: TLAS の SRV
	{
		auto cpuHandle = m_dxrDescHeap->GetCPUDescriptorHandleForHeapStart();
		cpuHandle.ptr += SLOT_TLAS_SRV * m_dxrDescIncrementSize;

		D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
		srvDesc.ViewDimension = D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE;
		srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srvDesc.RaytracingAccelerationStructure.Location = m_tlas->GetGPUVirtualAddress();
		device->CreateShaderResourceView(nullptr, &srvDesc, cpuHandle);
	}

	// メッシュごとの頂点バッファ SRV / インデックスバッファ SRV
	// スロット配置: SLOT_TEX_BEGIN + i*SLOT_PER_MESH + {0:テクスチャ, 1:頂点, 2:インデックス}
	// テクスチャ SRV は LoadMaterial() が書き込む
	for (UINT g = 0; g < m_totalMeshes; g++) {
		// 通し番号 g から所属モデルとモデル内メッシュ番号を求める
		UINT m = kModelCount - 1;
		while (m > 0 && m_meshBase[m] > g) m--;
		const UINT i = g - m_meshBase[m];
		Objects::Model* model = m_models[m];
		auto& mesh = model->GetMeshes()[i];

		// 頂点バッファ: StructuredBuffer<Vertex>
		{
			auto cpuHandle = m_dxrDescHeap->GetCPUDescriptorHandleForHeapStart();
			cpuHandle.ptr += (SLOT_TEX_BEGIN + g * SLOT_PER_MESH + 1) * m_dxrDescIncrementSize;

			D3D12_SHADER_RESOURCE_VIEW_DESC vbDesc = {};
			vbDesc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
			vbDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
			vbDesc.Format = DXGI_FORMAT_UNKNOWN;
			vbDesc.Buffer.FirstElement = 0;
			vbDesc.Buffer.NumElements = static_cast<UINT>(mesh.Vertices.size());
			vbDesc.Buffer.StructureByteStride = sizeof(Vertex);
			vbDesc.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_NONE;
			device->CreateShaderResourceView(
				model->GetVertexBuffers()[i]->GetResource(), &vbDesc, cpuHandle);
		}

		// インデックスバッファ: ByteAddressBuffer（32bit要素の RAW ビュー）
		{
			auto cpuHandle = m_dxrDescHeap->GetCPUDescriptorHandleForHeapStart();
			cpuHandle.ptr += (SLOT_TEX_BEGIN + g * SLOT_PER_MESH + 2) * m_dxrDescIncrementSize;

			D3D12_SHADER_RESOURCE_VIEW_DESC ibDesc = {};
			ibDesc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
			ibDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
			ibDesc.Format = DXGI_FORMAT_R32_TYPELESS;
			ibDesc.Buffer.FirstElement = 0;
			ibDesc.Buffer.NumElements = static_cast<UINT>(mesh.Indices.size());
			ibDesc.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_RAW;
			device->CreateShaderResourceView(
				model->GetIndexBuffers()[i]->GetResource(), &ibDesc, cpuHandle);
		}
	}

	return true;
}

