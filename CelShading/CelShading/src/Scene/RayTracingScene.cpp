#include "Scene/RayTracingScene.h"
#include "Core/App.h"
#include "Core/Math.h"
#include "Objects/AssimpLoader.h"
#include <d3dx12.h>
#include <DirectXMath.h>

#include "Graphics/Material.h"


using namespace DirectX;

// ─────────────────────────────────────────────────────────────────────────────
//  定数
// ─────────────────────────────────────────────────────────────────────────────
// シェーダーテーブル: 各レコードは ShaderIdentifier(32 byte) を
// D3D12_RAYTRACING_SHADER_TABLE_BYTE_ALIGNMENT(64 byte) にアライン
static constexpr UINT kShaderIdentifierSize = D3D12_SHADER_IDENTIFIER_SIZE_IN_BYTES;
static constexpr UINT kShaderRecordAlign    = D3D12_RAYTRACING_SHADER_TABLE_BYTE_ALIGNMENT;

// シェーダーエントリポイント名
static const wchar_t* kRayGenName = L"RayGen";
static const wchar_t* kMissName = L"Miss";
static const wchar_t* kShadowMissName = L"ShadowMiss";
static const wchar_t* kHitGroupName = L"HitGroup";
static const wchar_t* kHitGroupEyeName = L"HitGroup_Eye";
static const wchar_t* kCHitName = L"ClosestHit";
static const wchar_t* kCHitEyeName = L"ClosestHit_Eye";

// コンパイル済みシェーダーのパス
static const wchar_t* kRayGenCso     = L"../x64/Debug/RayGen.cso";
static const wchar_t* kMissCso       = L"../x64/Debug/Miss.cso";
static const wchar_t* kClosestHitCso = L"../x64/Debug/ClosestHit.cso";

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
    m_spotLightCB[0] = SpotLightCB{
	    .position = {0.0f, 150.0f, 50.0f},
	    .range = 1000.0f,
	    .direction = NormalizeFloat3(0.0f, -50.0f, -50.0f),
	    .innerCos = cosf(XMConvertToRadians(60.0f)),
	    .color = {1.0f, 1.0f, 1.0f},
	    .outerCos = cosf(XMConvertToRadians(60.0f)),
	    .intensity = 0.7f,
	    .padding = {1.0f, 1.0f, 1.0f}
    };
    m_spotLightCB[1] = SpotLightCB{
	    .position = {100.0f, 20.0f, 30.0f},
	    .range = 2000.0f,
	    .direction = NormalizeFloat3(-100.0f, 100.0f, -50.0f),
	    .innerCos = cosf(XMConvertToRadians(30.0f)),
	    .color = {1.0f, 0.0f, 0.0f},
	    .outerCos = cosf(XMConvertToRadians(55.0f)),
	    .intensity = 0.7f,
	    .padding = {1.0f, 1.0f, 1.0f}
    };
    m_spotLightCB[2] = SpotLightCB{
	    .position = {-100.0f, 20.0f, 30.0f},
	    .range = 2000.0f,
	    .direction = NormalizeFloat3(100.0f, 100.0f, -50.0f),
	    .innerCos = cosf(XMConvertToRadians(30.0f)),
	    .color = {0.0f, 0.0f, 1.0f},
	    .outerCos = cosf(XMConvertToRadians(55.0f)),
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

    // ── ルートシグネチャ ────────────────────────────────────────────────────
    if (!CreateRootSignature())      { return false; }

    // ── レイトレーシングパイプライン（StateObject） ─────────────────────────
    if (!CreateRaytracingPipeline()) { return false; }

    // ── 出力バッファ（UAV）/ DXR ディスクリプタヒープ ─────────────────────
    if (!CreateOutputBuffer())       { return false; }
    if (!CreateDxrDescriptorHeap())  { return false; }

    // ── テクスチャロード（ヒープ生成後に行う） ──────────────────────────────
    for (UINT m = 0; m < kModelCount; m++) {
        // モデルごとに、通し番号に対応するスロット位置からテクスチャを書き込む
        m_models[m]->LoadMaterial(m_dxrDescHeap, m_dxrDescIncrementSize,
                                  SLOT_TEX_BEGIN + m_meshBase[m] * SLOT_PER_MESH, SLOT_PER_MESH);
    }

    // ── シェーダーテーブル ──────────────────────────────────────────────────
    if (!BuildShaderTable())         { return false; }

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

	auto currentIndex = g_Engine->CurrentBackBufferIndex();
    auto cb = m_rayTracingCB[currentIndex]->GetPtr<RayTracingCB>();
	cb->ViewInv = XMMatrixInverse(nullptr, m_camera->View());
	cb->ProjInv = XMMatrixInverse(nullptr, m_camera->ProjectView());
	cb->DirLight = m_dirLightCB;
	for (int i = 0; i < 3; i++)
	{
		cb->SpotLight[i] = m_spotLightCB[i];
	}
	cb->AmbientColor = {0.1f, 0.1f, 0.1f};
    cb->Padding = 0.0f;
}

// ─────────────────────────────────────────────────────────────────────────────
//  Draw
// ─────────────────────────────────────────────────────────────────────────────
void RayTracingScene::Draw()
{
    if (!m_rtStateObject || !m_outputBuffer) return;

    auto currentIndex = g_Engine->CurrentBackBufferIndex();
    auto cmdList = g_Engine->CommandList();

    // DXR コマンド発行用に ID3D12GraphicsCommandList4 を取得
    ComPtr<ID3D12GraphicsCommandList4> dxrCmdList;
    cmdList->QueryInterface(IID_PPV_ARGS(dxrCmdList.GetAddressOf()));
    if (!dxrCmdList) return;

    // ── TLAS更新 ──────────────────────────────
    UpdateTLAS(dxrCmdList.Get());

    // ── パイプライン / ルートシグネチャのセット ──────────────────────────────
    dxrCmdList->SetComputeRootSignature(m_globalRootSignature.Get());
    dxrCmdList->SetPipelineState1(m_rtStateObject.Get());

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
    auto alignUp = [](UINT64 val, UINT64 align) { return (val + align - 1) & ~(align - 1); };
    UINT64 recordSize = alignUp(kShaderIdentifierSize, kShaderRecordAlign);

    D3D12_DISPATCH_RAYS_DESC dispatchDesc = {};
    dispatchDesc.RayGenerationShaderRecord.StartAddress = m_rayGenTable->GetGPUVirtualAddress();
    dispatchDesc.RayGenerationShaderRecord.SizeInBytes = recordSize;
    dispatchDesc.MissShaderTable.StartAddress = m_missTable->GetGPUVirtualAddress();
    dispatchDesc.MissShaderTable.SizeInBytes = m_missTableSize;
    dispatchDesc.MissShaderTable.StrideInBytes = m_missRecordSize;
    dispatchDesc.HitGroupTable.StartAddress  = m_hitGroupTable->GetGPUVirtualAddress();
    dispatchDesc.HitGroupTable.SizeInBytes   = m_hitGroupRecordSize * m_totalMeshes;
    dispatchDesc.HitGroupTable.StrideInBytes = m_hitGroupRecordSize;
    dispatchDesc.Width = WINDOW_WIDTH;
    dispatchDesc.Height = WINDOW_HEIGHT;
    dispatchDesc.Depth = 1;

    dxrCmdList->DispatchRays(&dispatchDesc);

    // ── 出力バッファ（UAV）→ スワップチェイン RT へコピー ──────────────────
    // バリアとコピーは Engine 側が行う（出力バッファは UAV 状態のまま渡す）
    g_Engine->CopyToRenderTarget(m_outputBuffer.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
}

bool RayTracingScene::BuildBLAS()
{
	m_blas.resize(m_totalMeshes);
	std::vector<ComPtr<ID3D12Resource>> blasScratch(m_totalMeshes);
	std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> geomDescs(m_totalMeshes);
	std::vector<D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC> blasDescs(m_totalMeshes);

	for (size_t g = 0; g < m_totalMeshes; g++)
	{
		// 通し番号 g から、所属モデルとモデル内メッシュ番号を求める
		UINT m = kModelCount - 1;
		while (m > 0 && m_meshBase[m] > g) m--;
		const size_t i = g - m_meshBase[m];
		Objects::Model* model = m_models[m];

		auto& geomDesc = geomDescs[g]; // vector の要素なので、ポインタが ExecuteImmediate まで有効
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
		blasInputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
		blasInputs.NumDescs = 1;
		blasInputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
		blasInputs.pGeometryDescs = &geomDesc;

		D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO blasInfo = {};
		g_Engine->Device()->GetRaytracingAccelerationStructurePrebuildInfo(&blasInputs, &blasInfo);

		blasScratch[g] = CreateBuffer(
			blasInfo.ScratchDataSizeInBytes,
			D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
			D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

		m_blas[g] = CreateBuffer(
			blasInfo.ResultDataMaxSizeInBytes,
			D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
			D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);

		auto& blasDesc = blasDescs[g];
		blasDesc.Inputs = blasInputs;
		blasDesc.DestAccelerationStructureData = m_blas[g]->GetGPUVirtualAddress();
		blasDesc.ScratchAccelerationStructureData = blasScratch[g]->GetGPUVirtualAddress();
	}

	// 全メッシュの BLAS ビルドを記録して GPU で実行し、完了まで待つ
	bool blasOk = g_Engine->ExecuteImmediate([&](ID3D12GraphicsCommandList4* cmd)
	{
		for (size_t i = 0; i < blasDescs.size(); i++)
		{
			cmd->BuildRaytracingAccelerationStructure(&blasDescs[i], 0, nullptr);

			// BLASビルド完了バリア（TLAS が参照する前に保証）
			D3D12_RESOURCE_BARRIER uavBarrier = CD3DX12_RESOURCE_BARRIER::UAV(m_blas[i].Get());
			cmd->ResourceBarrier(1, &uavBarrier);
		}
	});

	return blasOk;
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
		D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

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
//  グローバル / ローカルルートシグネチャ
//
//  グローバルスロット:
//    0: DescriptorTable → UAV (u0)  出力画像
//    1: DescriptorTable → SRV (t0)  TLAS
//    2: CBV (b0)                    カメラ / ライト定数
//
//  ローカルスロット（ヒットグループ専用、シェーダーテーブルに埋め込む）:
//    0: DescriptorTable → SRV (t1)  テクスチャ (space1)
// ─────────────────────────────────────────────────────────────────────────────
bool RayTracingScene::CreateRootSignature()
{
    // ── グローバルルートシグネチャ ─────────────────────────────────────────
    {
        CD3DX12_ROOT_PARAMETER params[3] = {};

        CD3DX12_DESCRIPTOR_RANGE uavRange(D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0);
        params[0].InitAsDescriptorTable(1, &uavRange);

        CD3DX12_DESCRIPTOR_RANGE srvRange(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0);
        params[1].InitAsDescriptorTable(1, &srvRange);

        params[2].InitAsConstantBufferView(0, 0, D3D12_SHADER_VISIBILITY_ALL);

        D3D12_ROOT_SIGNATURE_DESC desc = {};
        desc.NumParameters = _countof(params);
        desc.pParameters   = params;
        desc.Flags         = D3D12_ROOT_SIGNATURE_FLAG_NONE;

        ComPtr<ID3DBlob> sigBlob, errBlob;
        HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1_0,
            sigBlob.GetAddressOf(), errBlob.GetAddressOf());
        if (FAILED(hr)) { DebugLog("グローバルルートシグネチャのシリアライズに失敗\n"); return false; }

        hr = g_Engine->Device()->CreateRootSignature(
            0, sigBlob->GetBufferPointer(), sigBlob->GetBufferSize(),
            IID_PPV_ARGS(m_globalRootSignature.GetAddressOf()));
        if (FAILED(hr)) { DebugLog("グローバルルートシグネチャの生成に失敗\n"); return false; }
    }

    // ── ローカルルートシグネチャ（ClosestHit 専用、テクスチャを渡す） ────────
    {
        // t1(テクスチャ), t2(頂点バッファ), t3(インデックスバッファ) を space1 に
        // 連続した3ディスクリプタとして1つのテーブルで渡す
        CD3DX12_DESCRIPTOR_RANGE texRange(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 3, 1, 1);
        CD3DX12_ROOT_PARAMETER localParams[2] = {};
        localParams[0].InitAsDescriptorTable(1, &texRange);
        localParams[1].InitAsConstants(
	        sizeof(MaterialParam) / sizeof(UINT),
	        0,
	        1
        );

        // スタティックサンプラー (s0, space1)
        D3D12_STATIC_SAMPLER_DESC samplerDesc = {};
        samplerDesc.Filter           = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        samplerDesc.AddressU         = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        samplerDesc.AddressV         = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        samplerDesc.AddressW         = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        samplerDesc.MinLOD           = 0.0f;
        samplerDesc.MaxLOD           = D3D12_FLOAT32_MAX; // 0のままだとミップ0に固定される。ray cone で求めた LOD を使うために必要
        samplerDesc.ShaderRegister   = 0;
        samplerDesc.RegisterSpace    = 1; // space1
        samplerDesc.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

        D3D12_ROOT_SIGNATURE_DESC localDesc = {};
        localDesc.NumParameters = _countof(localParams);
        localDesc.pParameters = localParams;
        localDesc.NumStaticSamplers = 1;
        localDesc.pStaticSamplers   = &samplerDesc;
        localDesc.Flags             = D3D12_ROOT_SIGNATURE_FLAG_LOCAL_ROOT_SIGNATURE;

        ComPtr<ID3DBlob> sigBlob, errBlob;
        HRESULT hr = D3D12SerializeRootSignature(&localDesc, D3D_ROOT_SIGNATURE_VERSION_1_0,
            sigBlob.GetAddressOf(), errBlob.GetAddressOf());
        if (FAILED(hr)) { DebugLog("ローカルルートシグネチャのシリアライズに失敗\n"); return false; }

        hr = g_Engine->Device()->CreateRootSignature(
            0, sigBlob->GetBufferPointer(), sigBlob->GetBufferSize(),
            IID_PPV_ARGS(m_localRootSignature.GetAddressOf()));
        if (FAILED(hr)) { DebugLog("ローカルルートシグネチャの生成に失敗\n"); return false; }
    }

    return true;
}

// ─────────────────────────────────────────────────────────────────────────────
//  DXR パイプライン（StateObject）
// ─────────────────────────────────────────────────────────────────────────────
bool RayTracingScene::CreateRaytracingPipeline()
{
    // .cso ファイルをバイナリで読み込むヘルパー
    auto loadCso = [](const wchar_t* path, std::vector<uint8_t>& outBytes) -> bool {
        FILE* fp = nullptr;
        if (_wfopen_s(&fp, path, L"rb") != 0 || !fp) return false;
        fseek(fp, 0, SEEK_END);
        long size = ftell(fp);
        fseek(fp, 0, SEEK_SET);
        outBytes.resize(size);
        fread(outBytes.data(), 1, size, fp);
        fclose(fp);
        return true;
    };

    std::vector<uint8_t> rayGenBytes, missBytes, chitBytes;
    if (!loadCso(kRayGenCso,     rayGenBytes)) { DebugLog("RayGen.cso の読み込みに失敗\n");     return false; }
    if (!loadCso(kMissCso,       missBytes))   { DebugLog("Miss.cso の読み込みに失敗\n");       return false; }
    if (!loadCso(kClosestHitCso, chitBytes))   { DebugLog("ClosestHit.cso の読み込みに失敗\n"); return false; }

    std::vector<D3D12_STATE_SUBOBJECT> subObjects;
    subObjects.reserve(32);

    // ── DXIL ライブラリ（シェーダーごとに1つ） ────────────────────────────
    D3D12_EXPORT_DESC rgExport = { kRayGenName, nullptr, D3D12_EXPORT_FLAG_NONE };
    D3D12_EXPORT_DESC msExports[] = {
	    {kMissName, nullptr, D3D12_EXPORT_FLAG_NONE},
	    {kShadowMissName, nullptr, D3D12_EXPORT_FLAG_NONE}
    };
    D3D12_EXPORT_DESC chExports[] = {
	    {kCHitName, nullptr, D3D12_EXPORT_FLAG_NONE},
	    {kCHitEyeName, nullptr, D3D12_EXPORT_FLAG_NONE}
    };

    D3D12_DXIL_LIBRARY_DESC rgLib = {};
    rgLib.DXILLibrary = { rayGenBytes.data(), rayGenBytes.size() };
    rgLib.NumExports  = 1;
    rgLib.pExports    = &rgExport;

    D3D12_DXIL_LIBRARY_DESC msLib = {};
    msLib.DXILLibrary = { missBytes.data(), missBytes.size() };
    msLib.NumExports = _countof(msExports);
    msLib.pExports = msExports;

    D3D12_DXIL_LIBRARY_DESC chLib = {};
    chLib.DXILLibrary = { chitBytes.data(), chitBytes.size() };
    chLib.NumExports = _countof(chExports);
    chLib.pExports = chExports;

    subObjects.push_back({ D3D12_STATE_SUBOBJECT_TYPE_DXIL_LIBRARY, &rgLib });
    subObjects.push_back({ D3D12_STATE_SUBOBJECT_TYPE_DXIL_LIBRARY, &msLib });
    subObjects.push_back({D3D12_STATE_SUBOBJECT_TYPE_DXIL_LIBRARY, &chLib});

    // ── ヒットグループ（ClosestHit をまとめる） ────────────────────────────
    D3D12_HIT_GROUP_DESC hitGroupDefault = {};
    hitGroupDefault.HitGroupExport = kHitGroupName;
    hitGroupDefault.Type = D3D12_HIT_GROUP_TYPE_TRIANGLES;
    hitGroupDefault.ClosestHitShaderImport = kCHitName;
    subObjects.push_back({D3D12_STATE_SUBOBJECT_TYPE_HIT_GROUP, &hitGroupDefault});

    D3D12_HIT_GROUP_DESC hitGroupEye = {};
    hitGroupEye.HitGroupExport = kHitGroupEyeName;
    hitGroupEye.Type = D3D12_HIT_GROUP_TYPE_TRIANGLES;
    hitGroupEye.ClosestHitShaderImport = kCHitEyeName;
    subObjects.push_back({D3D12_STATE_SUBOBJECT_TYPE_HIT_GROUP, &hitGroupEye});

    // ── シェーダーコンフィグ（ペイロード・バリセントリクスのサイズ） ────────
    D3D12_RAYTRACING_SHADER_CONFIG shaderConfig = {};
    shaderConfig.MaxPayloadSizeInBytes = 4 * sizeof(float) + sizeof(uint32_t);
    shaderConfig.MaxAttributeSizeInBytes = 2 * sizeof(float);
    subObjects.push_back({ D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_SHADER_CONFIG, &shaderConfig });

    // ── パイプラインコンフィグ（最大再帰深度） ─────────────────────────────
    D3D12_RAYTRACING_PIPELINE_CONFIG pipelineConfig = {};
    pipelineConfig.MaxTraceRecursionDepth = 3; // 最大再帰回数
    subObjects.push_back({ D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_PIPELINE_CONFIG, &pipelineConfig });

    // ── グローバルルートシグネチャ ─────────────────────────────────────────
    D3D12_GLOBAL_ROOT_SIGNATURE globalRS = { m_globalRootSignature.Get() };
    subObjects.push_back({ D3D12_STATE_SUBOBJECT_TYPE_GLOBAL_ROOT_SIGNATURE, &globalRS });

    // ── ローカルルートシグネチャ（ClosestHit に関連付け） ───────────────────
    D3D12_LOCAL_ROOT_SIGNATURE localRS = { m_localRootSignature.Get() };
    D3D12_STATE_SUBOBJECT localRSSub = { D3D12_STATE_SUBOBJECT_TYPE_LOCAL_ROOT_SIGNATURE, &localRS };
    subObjects.push_back(localRSSub);

    // ローカルルートシグネチャを HitGroup に関連付ける
    const wchar_t* hitGroupExports[] = {kHitGroupName, kHitGroupEyeName};
    D3D12_SUBOBJECT_TO_EXPORTS_ASSOCIATION localAssoc = {};
    localAssoc.pSubobjectToAssociate = &subObjects.back(); // 直前のローカルRS
    localAssoc.NumExports = _countof(hitGroupExports);
    localAssoc.pExports = hitGroupExports;
    subObjects.push_back({ D3D12_STATE_SUBOBJECT_TYPE_SUBOBJECT_TO_EXPORTS_ASSOCIATION, &localAssoc });

    // ── StateObject 生成（ID3D12Device5 経由） ─────────────────────────────
    D3D12_STATE_OBJECT_DESC soDesc = {};
    soDesc.Type          = D3D12_STATE_OBJECT_TYPE_RAYTRACING_PIPELINE;
    soDesc.NumSubobjects = static_cast<UINT>(subObjects.size());
    soDesc.pSubobjects   = subObjects.data();

    ComPtr<ID3D12Device5> device5;
    g_Engine->Device()->QueryInterface(IID_PPV_ARGS(device5.GetAddressOf()));
    if (!device5) {
        DebugLog("ID3D12Device5 の取得に失敗\n");
        return false;
    }

    HRESULT hr = device5->CreateStateObject(&soDesc,
        IID_PPV_ARGS(m_rtStateObject.GetAddressOf()));
    if (FAILED(hr)) {
        DebugLog("DXR StateObject の生成に失敗 (hr=0x%08X)\n", static_cast<unsigned>(hr));
        return false;
    }

    m_rtStateObject->QueryInterface(IID_PPV_ARGS(m_rtStateObjectProps.GetAddressOf()));
    return true;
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
    auto device   = g_Engine->Device();
    UINT totalSlots = SLOT_TEX_BEGIN + m_totalMeshes * SLOT_PER_MESH; // UAV + TLAS + (テクスチャ+VB+IB)×n

    D3D12_DESCRIPTOR_HEAP_DESC heapDesc = {};
    heapDesc.NumDescriptors = totalSlots;
    heapDesc.Type           = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heapDesc.Flags          = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    heapDesc.NodeMask       = 0;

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
        uavDesc.Format        = DXGI_FORMAT_R8G8B8A8_UNORM;
        device->CreateUnorderedAccessView(m_outputBuffer.Get(), nullptr, &uavDesc, cpuHandle);
    }

    // SLOT_TLAS_SRV: TLAS の SRV
    {
        auto cpuHandle = m_dxrDescHeap->GetCPUDescriptorHandleForHeapStart();
        cpuHandle.ptr += SLOT_TLAS_SRV * m_dxrDescIncrementSize;

        D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
        srvDesc.ViewDimension                            = D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE;
        srvDesc.Shader4ComponentMapping                  = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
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
            vbDesc.ViewDimension                   = D3D12_SRV_DIMENSION_BUFFER;
            vbDesc.Shader4ComponentMapping         = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            vbDesc.Format                          = DXGI_FORMAT_UNKNOWN;
            vbDesc.Buffer.FirstElement             = 0;
            vbDesc.Buffer.NumElements              = static_cast<UINT>(mesh.Vertices.size());
            vbDesc.Buffer.StructureByteStride      = sizeof(Vertex);
            vbDesc.Buffer.Flags                    = D3D12_BUFFER_SRV_FLAG_NONE;
            device->CreateShaderResourceView(
                model->GetVertexBuffers()[i]->GetResource(), &vbDesc, cpuHandle);
        }

        // インデックスバッファ: ByteAddressBuffer（32bit要素の RAW ビュー）
        {
            auto cpuHandle = m_dxrDescHeap->GetCPUDescriptorHandleForHeapStart();
            cpuHandle.ptr += (SLOT_TEX_BEGIN + g * SLOT_PER_MESH + 2) * m_dxrDescIncrementSize;

            D3D12_SHADER_RESOURCE_VIEW_DESC ibDesc = {};
            ibDesc.ViewDimension                   = D3D12_SRV_DIMENSION_BUFFER;
            ibDesc.Shader4ComponentMapping         = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            ibDesc.Format                          = DXGI_FORMAT_R32_TYPELESS;
            ibDesc.Buffer.FirstElement             = 0;
            ibDesc.Buffer.NumElements              = static_cast<UINT>(mesh.Indices.size());
            ibDesc.Buffer.Flags                    = D3D12_BUFFER_SRV_FLAG_RAW;
            device->CreateShaderResourceView(
                model->GetIndexBuffers()[i]->GetResource(), &ibDesc, cpuHandle);
        }
    }

    return true;
}

// ─────────────────────────────────────────────────────────────────────────────
//  シェーダーテーブル生成
// ─────────────────────────────────────────────────────────────────────────────
bool RayTracingScene::BuildShaderTable()
{
    if (!m_rtStateObjectProps) { DebugLog("StateObjectProps が未初期化\n"); return false; }

    auto alignUp = [](UINT64 val, UINT64 align) { return (val + align - 1) & ~(align - 1); };
    UINT64 recordSize = alignUp(kShaderIdentifierSize, kShaderRecordAlign);

    // 1レコード分のテーブルを生成するヘルパー
    auto makeTable = [&](const wchar_t* exportName) -> ComPtr<ID3D12Resource> {
        void* shaderId = m_rtStateObjectProps->GetShaderIdentifier(exportName);
        auto  buf = CreateBuffer(recordSize, D3D12_RESOURCE_FLAG_NONE,
                                 D3D12_RESOURCE_STATE_GENERIC_READ,
                                 D3D12_HEAP_TYPE_UPLOAD);
        void* pMapped = nullptr;
        buf->Map(0, nullptr, &pMapped);
        memcpy(pMapped, shaderId, kShaderIdentifierSize);
        buf->Unmap(0, nullptr);
        return buf;
    };

    m_rayGenTable = makeTable(kRayGenName);

    {
	    void* missId = m_rtStateObjectProps->GetShaderIdentifier(kMissName);
	    void* sdwMissId = m_rtStateObjectProps->GetShaderIdentifier(kShadowMissName);
	    if (!missId || !sdwMissId)
	    {
		    DebugLog("MissまたはShadowMissのShaderIdentifier取得に失敗\n");
		    return false;
	    }

	    const UINT64 missRecordCount = 2;
	    const UINT64 missTableSize = recordSize * missRecordCount;

	    m_missTable = CreateBuffer(missTableSize, D3D12_RESOURCE_FLAG_NONE,
	                               D3D12_RESOURCE_STATE_GENERIC_READ,
	                               D3D12_HEAP_TYPE_UPLOAD);

	    uint8_t* pMapped = nullptr;
	    m_missTable->Map(0, nullptr, reinterpret_cast<void**>(&pMapped));

	    //スロット 0 (MissShaderIndex = 0): 通常レイ用
	    memcpy(pMapped + recordSize * 0, missId, kShaderIdentifierSize);
	    //スロット 1 (MissShaderIndex = 1): シャドウレイ用
	    memcpy(pMapped + recordSize * 1, sdwMissId, kShaderIdentifierSize);

	    m_missTable->Unmap(0, nullptr);
	    m_missRecordSize = recordSize;
	    m_missTableSize = missTableSize;
    }
    

    // ヒットグループテーブル: メッシュ数分のレコード
    // 各レコード = ShaderIdentifier(32B) + GPUDescriptorHandle(8B) をアライン
    {
        // ローカルルートシグネチャのパラメータ: DescriptorTable (GPU handle 8 byte)
        UINT64 localParamSize = sizeof(D3D12_GPU_DESCRIPTOR_HANDLE) + sizeof(MaterialParam);
        UINT64 hitRecordSize  = alignUp(kShaderIdentifierSize + localParamSize, kShaderRecordAlign);

        UINT64 hitTableSize = hitRecordSize * m_totalMeshes;
        m_hitGroupTable = CreateBuffer(hitTableSize, D3D12_RESOURCE_FLAG_NONE,
                                       D3D12_RESOURCE_STATE_GENERIC_READ,
                                       D3D12_HEAP_TYPE_UPLOAD);
        uint8_t* pMapped = nullptr;
        m_hitGroupTable->Map(0, nullptr, reinterpret_cast<void**>(&pMapped));
        void* shaderIds[static_cast<size_t>(ShaderType::Count)] = {
	        m_rtStateObjectProps->GetShaderIdentifier(kHitGroupName),
	        m_rtStateObjectProps->GetShaderIdentifier(kHitGroupEyeName),
        };


        for (UINT m = 0; m<kModelCount; m++)
        {
            const auto& materials = m_models[m]->GetMaterialParams();
            const auto& shaderTypes = m_models[m]->GetShaderTypes();
            const UINT meshCount = static_cast<UINT>(materials.size());

            for (UINT i = 0; i< meshCount; i++)
            {
                const UINT g = m_meshBase[m] + i; // 全モデル通しのメッシュ番号
                uint8_t* pRecord = pMapped + g * hitRecordSize;

                // 1．ShaderIdentifier
                void* shaderId = shaderIds[static_cast<size_t>(shaderTypes[i])];
                memcpy(pRecord, shaderId, kShaderIdentifierSize);

                // 2．ローカルルートパラメータ(テクスチャ等のGPUハンドル)
                D3D12_GPU_DESCRIPTOR_HANDLE texHandle = m_dxrDescHeap->GetGPUDescriptorHandleForHeapStart();
                texHandle.ptr += (SLOT_TEX_BEGIN + g * SLOT_PER_MESH) * m_dxrDescIncrementSize;
                memcpy(pRecord + kShaderIdentifierSize, &texHandle, sizeof(texHandle));

                // 3．モデル側から取得したマテリアルパラメータ
                memcpy(pRecord + kShaderIdentifierSize + sizeof(texHandle), &materials[i], sizeof(MaterialParam));
            }
        }

        m_hitGroupTable->Unmap(0, nullptr);

        // DispatchRays で使うストライドを hitRecordSize に更新するため保持
        m_hitGroupRecordSize = hitRecordSize;
    }

    return true;
}

