#include "Scene/RayTracingScene.h"
#include "Core/App.h"
#include "Core/Math.h"
#include "Core/Tools/PerformanceGUI.h"
#include "Objects/AssimpLoader.h"
#include <d3dx12.h>
#include <DirectXMath.h>

#include "Graphics/Material.h"


using namespace DirectX;
using namespace Tools;
using namespace Objects::Lights;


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

RayTracingScene::~RayTracingScene()
{
	if (g_Engine) g_Engine->SetSceneControlContextProvider(nullptr);

	// 永続マップしていたUpload/ReadbackバッファをUnmap
	for (UINT f = 0; f < Engine::FRAME_BUFFER_COUNT; ++f)
	{
		if (m_instanceDescBuffer[f] && m_mappedInstanceDescs[f])
		{
			m_instanceDescBuffer[f]->Unmap(0, nullptr);
			m_mappedInstanceDescs[f] = nullptr;
		}
		for (UINT c = 0; c < RAY_CAM_COUNT; ++c) {
			if (m_rayCountReadback[f][c] && m_mappedRayCountReadback[f][c])
			{
				m_rayCountReadback[f][c]->Unmap(0, nullptr);
				m_mappedRayCountReadback[f][c] = nullptr;
			}
		}
		if (m_materialBuffer[f] && m_mappedMaterials[f])
		{
			m_materialBuffer[f]->Unmap(0, nullptr);
			m_mappedMaterials[f] = nullptr;
		}
	}

	for (UINT m = 0; m < kModelCount; ++m)
	{
		delete m_models[m];
		m_models[m] = nullptr;
	}

	for (UINT i = 0; i < Engine::FRAME_BUFFER_COUNT; ++i)
	{
		delete m_rayTracingCB[i];
		m_rayTracingCB[i] = nullptr;
		delete m_subRayTracingCB[i];
		m_subRayTracingCB[i] = nullptr;
		delete m_shaderTuningCB[i];
		m_shaderTuningCB[i] = nullptr;
	}

	delete m_camera;
	m_camera = nullptr;
	delete m_subCamera;
	m_subCamera = nullptr;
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

	//m_models[0] = new Objects::Models::VRMModel(L"assets/models/Ikoma/IkomaMiru.vrm", true);
	m_models[0] = new Objects::Models::VRMModel(L"assets/models/Alicia/AliciaSolid.vrm", true);
	m_models[0]->SetScale(100.0f);
	m_models[0]->SetRotDeg(0.0f, 180.0f, 0.0f);
	//m_models[0]->LoadAnimation(L"assets/anim/Dance_01_Alicia.fbx");
	m_models[0]->LoadAnimation(L"assets/anim/RabitHole.vrma");
	m_meshBase[0] = m_totalMeshes;
	m_totalMeshes += static_cast<UINT>(m_models[0]->GetMeshes().size());


	m_models[1] = new Objects::Models::LiveStage();
	m_models[1]->SetScale(100.0f);
	m_models[1]->SetPos(0.0f, 200.0f, -900.0f);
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

	// ── 2カメセットアップ（キャラ斜め前方からの寄り画） ───────────────────────
	{
		auto subEyePos = XMFLOAT3(75.0f, 125.0f, 95.0f);
		auto subTargetPos = XMFLOAT3(0.0f, 118.0f, 0.0f);
		auto subUpward = XMFLOAT3(0.0f, 1.0f, 0.0f);
		float subFov = XMConvertToRadians(42.0f);
		float subAspect = static_cast<float>(kSubCamWidth) / static_cast<float>(kSubCamHeight);
		m_subCamera = new Objects::Camera(subEyePos, subTargetPos, subUpward, subFov, subAspect);
	}

	// ── ライトセットアップ ──────────────────────────────────────────────────────
	m_dirLightCB = DirectionalLightCB{
		// 光の進行方向。左上手前から照らす平行光源
		.direction = NormalizeFloat3(0.577f, -0.577f, -0.577f),
		.intensity = 0.0f,
		.color = {1.0f, 1.0f, 1.0f},
		.padding = 1.0f
	};
	m_spotLightCtrl.InitDefaultStageLights();
	m_spotLightCtrl.ApplyPreset(StageLightPreset::Static);

	// ── 定数バッファ ────────────────────────────────────────────────────────
	for (size_t i = 0; i < Engine::FRAME_BUFFER_COUNT; i++) {
		m_rayTracingCB[i] = new ConstantBuffer(sizeof(RayTracingCB));
		if (!m_rayTracingCB[i]->IsValid()) {
			DebugLog("レイトレ用定数バッファの生成に失敗\n");
			return false;
		}

		m_subRayTracingCB[i] = new ConstantBuffer(sizeof(RayTracingCB));
		if (!m_subRayTracingCB[i]->IsValid()) {
			DebugLog("2カメ用定数バッファの生成に失敗\n");
			return false;
		}

		m_shaderTuningCB[i] = new ConstantBuffer(sizeof(ShaderTuningCB));
		if (!m_shaderTuningCB[i]->IsValid()) {
			DebugLog("シェーダーチューニング用定数バッファの生成に失敗\n");
			return false;
		}
		*m_shaderTuningCB[i]->GetPtr<ShaderTuningCB>() = m_shaderTuning;
	}

	// ── ルートシグネチャ / レイトレーシングパイプライン ────────────────────────────────────────────────────
	if (!m_pipeline.Init()) { return false; }

	// ── 初回バインドポーズのGPUスキニング（BLAS構築前に頂点を確定） ─────────
	bool hasAnySkeleton = false;
	for (UINT m = 0; m < kModelCount; ++m)
	{
		if (m_models[m] && m_models[m]->HasSkeleton())
		{
			m_models[m]->UpdateBoneMatrices(0);
			hasAnySkeleton = true;
		}
	}
	if (hasAnySkeleton)
	{
		bool skinOk = g_Engine->ExecuteImmediate([&](ID3D12GraphicsCommandList4* cmd)
		{
			for (UINT m = 0; m < kModelCount; ++m)
			{
				if (m_models[m] && m_models[m]->HasSkeleton())
				{
					m_models[m]->DispatchSkinning(
						cmd,
						m_pipeline.GetSkinningRootSignature(),
						m_pipeline.GetSkinningPSO(),
						0);
				}
			}
		});
		if (!skinOk)
		{
			DebugLog("初回GPUスキニングの実行に失敗\n");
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

	// ── 出力バッファ（UAV）/ DXR ディスクリプタヒープ ─────────────────────
	if (!CreateOutputBuffer()) { return false; }
	if (!CreateRayCountBuffers()) { return false; }
	if (!CreateMaterialBuffers()) { return false; }
 	if (!CreateDxrDescriptorHeap()) { return false; }

	// ── テクスチャロード（ヒープ生成後に行う） ──────────────────────────────
	for (UINT m = 0; m < kModelCount; m++) {
		// モデルごとに、通し番号に対応するスロット位置からテクスチャを書き込む
		m_models[m]->LoadMaterial(m_dxrDescHeap, m_dxrDescIncrementSize,
			SLOT_TEX_BEGIN + m_meshBase[m] * SLOT_PER_MESH, SLOT_PER_MESH);
	}

	// ── 2カメ表示用バッファの黒クリア & 背面スクリーン SRV 差し替え ──────────
	{
		// 1フレーム目の未定義データに寄るノイズ・ブルーム暴走を防ぐため黒で初期化
		const auto texDesc = m_subCamFilteredBuffer->GetDesc();
		D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint = {};
		UINT64 totalBytes = 0;
		device->GetCopyableFootprints(&texDesc, 0, 1, 0, &footprint, nullptr, nullptr, &totalBytes);

		ComPtr<ID3D12Resource> zeroUpload = CreateBuffer(
			totalBytes,
			D3D12_RESOURCE_FLAG_NONE,
			D3D12_RESOURCE_STATE_GENERIC_READ,
			D3D12_HEAP_TYPE_UPLOAD);

		if (!zeroUpload) return false;

		void* mapped = nullptr;
		if (FAILED(zeroUpload->Map(0, nullptr, &mapped)))return false;
		std::memset(mapped, 0, static_cast<size_t>(totalBytes));
		zeroUpload->Unmap(0, nullptr);
		
		bool clearOk = g_Engine->ExecuteImmediate([&](ID3D12GraphicsCommandList4* cmd) {
			D3D12_RESOURCE_BARRIER toCopyDst = CD3DX12_RESOURCE_BARRIER::Transition(
				m_subCamFilteredBuffer.Get(),
				D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
				D3D12_RESOURCE_STATE_COPY_DEST);
			cmd->ResourceBarrier(1, &toCopyDst);

			CD3DX12_TEXTURE_COPY_LOCATION dst(m_subCamFilteredBuffer.Get(), 0);
			CD3DX12_TEXTURE_COPY_LOCATION src(zeroUpload.Get(), footprint);
			cmd->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);

			D3D12_RESOURCE_BARRIER toSrv = CD3DX12_RESOURCE_BARRIER::Transition(
				m_subCamFilteredBuffer.Get(),
				D3D12_RESOURCE_STATE_COPY_DEST,
				D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
			cmd->ResourceBarrier(1, &toSrv);
		});
		if (!clearOk) return false;

		// LiveStageのモニターメッシュのテクスチャSRVをm_outputBufferへ差し替え
		if(m_models[1] && kSubCamMonitorMeshIndex < m_models[1]->GetMeshes().size())
		{
			const UINT g = m_meshBase[1] + kSubCamMonitorMeshIndex;
			const UINT texSlot = SLOT_TEX_BEGIN + g * SLOT_PER_MESH;
			RegisterTexSRV(texSlot, m_subCamFilteredBuffer.Get(), DXGI_FORMAT_R8G8B8A8_UNORM);
		}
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
				.materialIndex = g,
			};
		}
	}

	if (!m_pipeline.BuildShaderTable(hitRecords)) { return false; }

	m_prevTime = std::chrono::steady_clock::now();

	g_Engine->SetSceneControlContextProvider([this]() {
		return Tools::SceneControlContext {
			.models = m_models,
			.modelCount = kModelCount,
			.animModel = m_models[0],
			.spotCtrl = &m_spotLightCtrl,
			.shaderTuning = &m_shaderTuning,
			.postProcess = &m_postProcessTuning,
			.reflBlur = &m_reflBlurParams,
			.passScales = &m_passScales,
		};
	});

	DebugLog("レイトレーシングシーンの初期化に成功\n");
	return true;
}

// ─────────────────────────────────────────────────────────────────────────────
//  Update
// ─────────────────────────────────────────────────────────────────────────────
void RayTracingScene::Update()
{
	ApplyPassScalesIfNeeded();

	// 経過時間(秒)を算出(ウィンドウ移動などで極端に大きくなった場合の上限ガードつき)
	auto now = std::chrono::steady_clock::now();
	float deltaTime = std::chrono::duration<float>(now - m_prevTime).count();
	m_prevTime = now;
	if (deltaTime > 0.1f) deltaTime = 0.1f;
	m_elapsedTime += deltaTime;

	const auto& input = g_Engine->GetInput();
	auto currentIndex = g_Engine->CurrentBackBufferIndex();

	// モーション再生&スキニング
	for (UINT m = 0; m < kModelCount; ++m)
	{
		if(m_models[m] && m_models[m]->HasSkeleton()){
			m_asDirty |= m_models[m]->UpdateAnimation(deltaTime, currentIndex);
		}
	}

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

	if(input.IsMouseDown(MouseButton::Middle)){
		MousePos delta = input.GetMouseDelta();

		if(delta.x != 0 || delta.y != 0){
			m_camera->Pan(static_cast<float>(delta.x), static_cast<float>(delta.y));
		}
	}

	if (input.IsKeyTriggered('P'))m_models[0]->SetAnimPaused(!m_models[0]->IsAnimPaused());

	// プリセット切り替え
	if (input.IsKeyTriggered('1'))m_spotLightCtrl.ApplyPreset(StageLightPreset::Static);
	if (input.IsKeyTriggered('2'))m_spotLightCtrl.ApplyPreset(StageLightPreset::LiveSweep);
	if (input.IsKeyTriggered('3'))m_spotLightCtrl.ApplyPreset(StageLightPreset::PartyColor);
	if (input.IsKeyTriggered('4'))m_spotLightCtrl.ApplyPreset(StageLightPreset::SoloFocus);
	if (input.IsKeyTriggered(VK_SPACE))m_spotLightCtrl.SetPaused(!m_spotLightCtrl.IsPaused());

	// 既存の矢印キー操作
	XMFLOAT3 target0 = m_spotLightCtrl.GetTarget(0);
	if (input.IsKeyDown(VK_LEFT)) target0.x -= 5.0f;
	if (input.IsKeyDown(VK_RIGHT)) target0.x += 5.0f;
	if (input.IsKeyDown(VK_UP)) target0.y += 5.0f;
	if (input.IsKeyDown(VK_DOWN)) target0.y -= 5.0f;

	m_spotLightCtrl.SetTarget(0, target0);
	m_spotLightCtrl.Update(deltaTime);

	constexpr float kHueSpeed = 0.08f; // 1秒あたりの回転数
	const float baseHue = m_elapsedTime * kHueSpeed;

	if (m_models[1])
	{
		const int stageLightSlot = m_models[1]->FindMaterialSlotIndex("StageLight");
		if (stageLightSlot >= 0 && !m_models[1]->GetMaterialSlot(static_cast<size_t>(stageLightSlot)).userModified) {
			const XMFLOAT3 emissiveColor = HSVToLinearRGB(baseHue + 0.25f, 0.85f, 1.0f);
			constexpr float kStageLightBoost = 1.3f; // HDRブルーム用の輝度倍率
			const float luma = 0.2126f * emissiveColor.x + 0.7152f * emissiveColor.y + 0.0722f * emissiveColor.z;
			const float gain = std::clamp(0.45f / (std::max)(luma, 0.08f), 0.7f, 2.2f);

			MaterialParam mat = m_models[1]->GetMaterialSlot(static_cast<size_t>(stageLightSlot)).param;
			mat.emissive = {
				emissiveColor.x * kStageLightBoost * gain,
				emissiveColor.y * kStageLightBoost * gain,
				emissiveColor.z * kStageLightBoost * gain
			};
			m_models[1]->SetMaterialSlotParam(static_cast<size_t>(stageLightSlot), mat, false);
		}
	}

	SyncMaterialBuffer(currentIndex);
	*m_shaderTuningCB[currentIndex]->GetPtr<ShaderTuningCB>() = m_shaderTuning;

	auto cb = m_rayTracingCB[currentIndex]->GetPtr<RayTracingCB>();
	cb->ViewInv = XMMatrixInverse(nullptr, m_camera->View());
	cb->ProjInv = XMMatrixInverse(nullptr, m_camera->ProjectView());
	cb->DirLight = m_dirLightCB;
	m_spotLightCtrl.CopyTo(cb->SpotLight, kSpotLightCount);
	cb->AmbientColor = m_postProcessTuning.ambientColor;
	cb->Time = m_elapsedTime;

	m_subCamReflashCt += deltaTime;
	m_shouldRenderSubCam = false;
	if (m_subCamera && m_subRayTracingCB[currentIndex]) {
		if (m_subCamNeedInitialRender)
		{
			m_shouldRenderSubCam = true;
			m_subCamNeedInitialRender = false;
			m_subCamReflashCt = 0.0f;
		}
		else if(m_subCamMonitorVisible)
		{
			if (m_subCamReflashCt > kSubCamHz)
			{
				m_shouldRenderSubCam = true;
				m_subCamReflashCt = 0.0f;
			}
		}
		else
		{
			m_subCamReflashCt = 9999.9f;
		}

		if (m_shouldRenderSubCam) {
			auto subCb = m_subRayTracingCB[currentIndex]->GetPtr<RayTracingCB>();
			*subCb = *cb;
			subCb->ViewInv = XMMatrixInverse(nullptr, m_subCamera->View());
			subCb->ProjInv = XMMatrixInverse(nullptr, m_subCamera->ProjectView());
		}
	}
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

	// ── GPUスキニング → BLAS / TLAS 更新 ────────────────────────────────────
	if(m_asDirty){
		// 前フレームのDispatchRays(読み取り)完了を待ってから
		// BLAS / TLAS への書き込みを始める(Write-After-Read競合防止)
		D3D12_RESOURCE_BARRIER preUpdateBarrier = CD3DX12_RESOURCE_BARRIER::UAV(nullptr);
		dxrCmdList->ResourceBarrier(1, &preUpdateBarrier);

		for (UINT m = 0; m < kModelCount; ++m)
		{
			if (m_models[m] && m_models[m]->HasSkeleton())
			{
				m_models[m]->DispatchSkinning(
					dxrCmdList.Get(),
					m_pipeline.GetSkinningRootSignature(),
					m_pipeline.GetSkinningPSO(),
					currentIndex);
			}
		}

		UpdateBLAS(dxrCmdList.Get());
		UpdateTLAS(dxrCmdList.Get(), currentIndex);
		m_asDirty = false;
	}

	// ── Pass 1～3 実行（プライマリRT → 半解像度フォグ → 合成） ───────────
	UpdateDescriptors(dxrCmdList.Get(), currentIndex);

	// ── 出力バッファ（UAV）→ スワップチェイン RT へコピー ──────────────────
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
		Objects::ModelBase* model = m_models[m];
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
	if (meshCount == 0) return;

	std::vector<D3D12_RESOURCE_BARRIER> barriers;
	barriers.reserve(meshCount);

	// 1．全メッシュのBLAS更新コマンドを連続投入してGPU内で並列実行させる
	for(UINT i = 0; i<meshCount; ++i){
		const UINT g = m_meshBase[0] + i;
		auto desc = m_blasBuildDescs[g];
		desc.Inputs.Flags |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PERFORM_UPDATE;
		desc.SourceAccelerationStructureData = m_blas[g]->GetGPUVirtualAddress();

		cmd->BuildRaytracingAccelerationStructure(&desc, 0, nullptr);
		barriers.push_back(CD3DX12_RESOURCE_BARRIER::UAV(m_blas[g].Get()));
	}

	// 2．ループ外でUAVバリアを1回にまとめる
	// TLAS更新前に全BLASの完了を保障
	cmd->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
}

bool RayTracingScene::BuildTLAS()
{
	UINT64 instanceDescSize = sizeof(D3D12_RAYTRACING_INSTANCE_DESC) * m_totalMeshes;

	for (UINT f = 0; f < Engine::FRAME_BUFFER_COUNT; ++f){
		m_instanceDescBuffer[f] = CreateBuffer(
			instanceDescSize,
			D3D12_RESOURCE_FLAG_NONE,
			D3D12_RESOURCE_STATE_GENERIC_READ,
			D3D12_HEAP_TYPE_UPLOAD);

		m_instanceDescBuffer[f]->Map(
			0, nullptr, reinterpret_cast<void**>(&m_mappedInstanceDescs[f]));

		// インスタンスデスクの生成は各モデル（Model::CreateTLAS）に任せる
		for (UINT m = 0; m < kModelCount; m++)
		{
			m_models[m]->CreateTLAS(m_mappedInstanceDescs[f], m_meshBase[m], m_blas);
		}
	}

	D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS tlasInputs = {};
	tlasInputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
	tlasInputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD;
	tlasInputs.NumDescs = m_totalMeshes;
	tlasInputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
	tlasInputs.InstanceDescs = m_instanceDescBuffer[0]->GetGPUVirtualAddress();

	D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO tlasInfo = {};
	g_Engine->Device()->GetRaytracingAccelerationStructurePrebuildInfo(&tlasInputs, &tlasInfo);

	const UINT64 tlasScratchSize = (std::max)(
		tlasInfo.ScratchDataSizeInBytes,
		tlasInfo.UpdateScratchDataSizeInBytes);

	m_tlasScratch = CreateBuffer(
		tlasScratchSize,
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

void RayTracingScene::UpdateTLAS(ID3D12GraphicsCommandList4* cmd, UINT currentIndex)
{
	// 1．移動・回転したモデルだけInstanceDescを書き換える
	m_models[0]->CreateTLAS(m_mappedInstanceDescs[currentIndex], m_meshBase[0], m_blas);

	auto updateDesc = m_tlasBuildDesc;
	updateDesc.Inputs.InstanceDescs = m_instanceDescBuffer[currentIndex]->GetGPUVirtualAddress();
	
	// 2．TLASを再構築
	cmd->BuildRaytracingAccelerationStructure(&updateDesc, 0, nullptr);

	// 3．構築完了を待ってからDispatchRaysさせるためのUAVバリア
	D3D12_RESOURCE_BARRIER uavBarrier = CD3DX12_RESOURCE_BARRIER::UAV(m_tlas.Get());
	cmd->ResourceBarrier(1, &uavBarrier);
}

// ─────────────────────────────────────────────────────────────────────────────
//  出力バッファ（Texture2D UAV）生成
// ─────────────────────────────────────────────────────────────────────────────
bool RayTracingScene::CreateOutputBuffer()
{
	const UINT volScale = static_cast<UINT>(std::clamp(m_passScales.volFogDownScale, 1, 8));
	const UINT reflScale = static_cast<UINT>(std::clamp(m_passScales.reflectionDownScale, 1, 8));
	const UINT bloomScale = static_cast<UINT>(std::clamp(m_passScales.bloomDownScale, 1, 8));
	
	m_volFogWidth   = (WINDOW_WIDTH + volScale - 1) / volScale;
	m_volFogHeight  = (WINDOW_HEIGHT + volScale - 1) / volScale;
	m_reflWidth = (WINDOW_WIDTH + reflScale - 1) / reflScale;
	m_reflHeight = (WINDOW_HEIGHT + reflScale - 1) / reflScale;
	m_bloomWidth  = (WINDOW_WIDTH + bloomScale - 1) / bloomScale;
	m_bloomHeight = (WINDOW_HEIGHT + bloomScale - 1) / bloomScale;

	if (!CreateTex2DUAV(DXGI_FORMAT_R8G8B8A8_UNORM, WINDOW_WIDTH, WINDOW_HEIGHT,
		m_outputBuffer, "LDR出力バッファ")) return false;

	if (!CreateTex2DUAV(DXGI_FORMAT_R16G16B16A16_FLOAT, WINDOW_WIDTH, WINDOW_HEIGHT,
		m_hdrBuffer, "HDR出力バッファ")) return false;

	if (!CreateTex2DUAV(DXGI_FORMAT_R32_FLOAT, WINDOW_WIDTH, WINDOW_HEIGHT,
		m_hitDistBuffer, "ヒット距離バッファ")) return false;

	if (!CreateTex2DUAV(DXGI_FORMAT_R16G16B16A16_FLOAT, m_volFogWidth, m_volFogHeight,
		m_volFogBuffer, "フォグバッファ")) return false;

	if (!CreateTex2DUAV(DXGI_FORMAT_R16G16B16A16_FLOAT, m_reflWidth, m_reflHeight,
		m_reflBufferA, "反射バッファA")) return false;

	if (!CreateTex2DUAV(DXGI_FORMAT_R16G16B16A16_FLOAT, m_reflWidth, m_reflHeight,
		m_reflBufferB, "反射バッファB")) return false;

	if (!CreateTex2DUAV(DXGI_FORMAT_R16G16B16A16_FLOAT, WINDOW_WIDTH, WINDOW_HEIGHT,
		m_reflGuideBuffer, "反射ガイドバッファ")) return false;

	if (!CreateTex2DUAV(DXGI_FORMAT_R16G16B16A16_FLOAT, m_bloomWidth, m_bloomHeight,
		m_bloomBufferA, "ブルームバッファA")) return false;

	if (!CreateTex2DUAV(DXGI_FORMAT_R16G16B16A16_FLOAT, m_bloomWidth, m_bloomHeight,
		m_bloomBufferB, "ブルームバッファB")) return false;

	if (!CreateTex2DUAV(DXGI_FORMAT_R8G8B8A8_UNORM, kSubCamWidth, kSubCamHeight,
		m_subCamRawBuffer, "2カメRawバッファ")) return false;

	if (!CreateTex2DUAV(DXGI_FORMAT_R8G8B8A8_UNORM, kSubCamWidth, kSubCamHeight,
		m_subCamFilteredBuffer, "2カメFilteredバッファ")) return false;
	
	m_appliedPassScales = m_passScales;

	return true;
}

// ─────────────────────────────────────────────────────────────────────────────
//  DXR 用ディスクリプタヒープの生成とビュー登録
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

	auto getCpuHandle = [&](UINT slot)
	{
		auto handle = m_dxrDescHeap->GetCPUDescriptorHandleForHeapStart();
		handle.ptr += static_cast<SIZE_T>(slot) * m_dxrDescIncrementSize;
		return handle;
	};

	auto registerTexUAV = [&](UINT slot, ID3D12Resource* res, DXGI_FORMAT fmt) {
		D3D12_UNORDERED_ACCESS_VIEW_DESC uavDesc = {};
		uavDesc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
		uavDesc.Format = fmt;
		device->CreateUnorderedAccessView(res, nullptr, &uavDesc, getCpuHandle(slot));
	};

	auto registerTexSRV = [&](UINT slot, ID3D12Resource* res, DXGI_FORMAT fmt) {
		D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
		srvDesc.ViewDimension           = D3D12_SRV_DIMENSION_TEXTURE2D;
		srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srvDesc.Format                  = fmt;
		srvDesc.Texture2D.MipLevels     = 1;
		device->CreateShaderResourceView(res, &srvDesc, getCpuHandle(slot));
	};

	// DXR Pass 0・1・2用
	RegisterTexUAV(SLOT_SUBCAM_RAW_UAV, m_subCamRawBuffer.Get(), DXGI_FORMAT_R8G8B8A8_UNORM);
	RegisterTexUAV(SLOT_SUBCAM_FILTERED_UAV, m_subCamFilteredBuffer.Get(), DXGI_FORMAT_R8G8B8A8_UNORM);
	RegisterTexSRV(SLOT_SUBCAM_RAW_SRV, m_subCamRawBuffer.Get(), DXGI_FORMAT_R8G8B8A8_UNORM);
	RegisterTexSRV(SLOT_SUBCAM_FILTERED_SRV, m_subCamFilteredBuffer.Get(), DXGI_FORMAT_R8G8B8A8_UNORM);
	registerTexUAV(SLOT_HDR_UAV, m_hdrBuffer.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT);
	registerTexUAV(SLOT_HITDIST_UAV, m_hitDistBuffer.Get(), DXGI_FORMAT_R32_FLOAT);
	registerTexUAV(SLOT_VOLFOG_UAV, m_volFogBuffer.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT);
	registerTexUAV(SLOT_REFL_A_UAV, m_reflBufferA.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT);
	registerTexUAV(SLOT_REFL_GUIDE_UAV, m_reflGuideBuffer.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT);
	{
		// TLAS SRV
		D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
		srvDesc.ViewDimension = D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE;
		srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srvDesc.RaytracingAccelerationStructure.Location = m_tlas->GetGPUVirtualAddress();
		device->CreateShaderResourceView(nullptr, &srvDesc, getCpuHandle(SLOT_TLAS_SRV));
	}
	registerTexSRV(SLOT_HITDIST_SRV, m_hitDistBuffer.Get(), DXGI_FORMAT_R32_FLOAT);

	// 反射ブラー用 UAV / SRV (Pass 2.5)
	registerTexUAV(SLOT_REFL_B_UAV, m_reflBufferB.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT);
	registerTexSRV(SLOT_REFL_A_SRV, m_reflBufferA.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT);
	registerTexSRV(SLOT_REFL_B_SRV, m_reflBufferB.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT);
	registerTexSRV(SLOT_REFL_GUIDE_SRV, m_reflGuideBuffer.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT);
	registerTexSRV(SLOT_REFL_HITDIST_SRV, m_hitDistBuffer.Get(), DXGI_FORMAT_R32_FLOAT);

	// ブルーム・コンポジット用 UAV
	registerTexUAV(SLOT_OUTPUT_UAV, m_outputBuffer.Get(), DXGI_FORMAT_R8G8B8A8_UNORM);
	registerTexUAV(SLOT_BLOOM_A_UAV, m_bloomBufferA.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT);
	registerTexUAV(SLOT_BLOOM_B_UAV, m_bloomBufferB.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT);

	// コンポジット用SRV 4枚連続＋ブルーム入力用
	registerTexSRV(SLOT_HDR_SRV, m_hdrBuffer.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT);
	registerTexSRV(SLOT_COMP_HITDIST_SRV, m_hitDistBuffer.Get(), DXGI_FORMAT_R32_FLOAT);
	registerTexSRV(SLOT_VOLFOG_SRV, m_volFogBuffer.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT);
	registerTexSRV(SLOT_BLOOM_A_SRV, m_bloomBufferA.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT);
	registerTexSRV(SLOT_BLOOM_B_SRV, m_bloomBufferB.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT);

	// メッシュごとの頂点バッファ SRV / インデックスバッファ SRV
	// スロット配置: SLOT_TEX_BEGIN + i*SLOT_PER_MESH + {0:テクスチャ, 1:頂点, 2:インデックス}
	// テクスチャ SRV は LoadMaterial() が書き込む
	for (UINT g = 0; g < m_totalMeshes; g++) {
		// 通し番号 g から所属モデルとモデル内メッシュ番号を求める
		UINT m = kModelCount - 1;
		while (m > 0 && m_meshBase[m] > g) m--;
		const UINT i = g - m_meshBase[m];
		Objects::ModelBase* model = m_models[m];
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

void RayTracingScene::UpdateDescriptors(ID3D12GraphicsCommandList4* cmd, UINT currentIndex){
	// ── 0. 前フレーム（同スロット）のレイ本数を読み取って GUI へ渡す ──────
	ReadbackRayStats(currentIndex);

	// ── カウンタバッファを 0 クリア（UAV → COPY_DEST → UAV） ──────────────
	{
		D3D12_RESOURCE_BARRIER toCopyDst[RAY_CAM_COUNT] = {};
		D3D12_RESOURCE_BARRIER toUav[RAY_CAM_COUNT] = {};
		for(UINT c=0; c<RAY_CAM_COUNT; ++c){
			toCopyDst[c] = CD3DX12_RESOURCE_BARRIER::Transition(
				m_rayCountBuffer[c].Get(),
				D3D12_RESOURCE_STATE_COMMON,
				D3D12_RESOURCE_STATE_COPY_DEST);
			toUav[c] = CD3DX12_RESOURCE_BARRIER::Transition(
				m_rayCountBuffer[c].Get(),
				D3D12_RESOURCE_STATE_COPY_DEST,
				D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		}
		cmd->ResourceBarrier(RAY_CAM_COUNT, toCopyDst);
		for(UINT c=0; c<RAY_CAM_COUNT; ++c){
			cmd->CopyResource(m_rayCountBuffer[c].Get(), m_rayCountZeroUpload.Get());
		}

		cmd->ResourceBarrier(RAY_CAM_COUNT, toUav);
	}
	
	auto getGpuHandle = [&](UINT slot) {
		auto handle = m_dxrDescHeap->GetGPUDescriptorHandleForHeapStart();
		handle.ptr += static_cast<SIZE_T>(slot) * m_dxrDescIncrementSize;
		return handle;
	};

	// ── ディスクリプタヒープのバインド（Pass 1～3 共通） ──────────────────
	ID3D12DescriptorHeap* heaps[] = { m_dxrDescHeap.Get() };
	cmd->SetDescriptorHeaps(1, heaps);

	// =========================================================================
	//  Pass 0: 2カメ低解像度レイトレーシング (RayGen_SubCamera)
	//          m_subCamWriteBuffer (u0) → m_subCamDisplayBuffer (モニターSRV)
	// =========================================================================
	if(m_shouldRenderSubCam && m_subCamera && m_subCamRawBuffer && m_subCamFilteredBuffer){
		cmd->SetComputeRootSignature(m_pipeline.GetGlobalRootSignature());
		cmd->SetPipelineState1(m_pipeline.GetStateObject());

		cmd->SetComputeRootDescriptorTable(0, getGpuHandle(SLOT_SUBCAM_RAW_UAV));
		cmd->SetComputeRootDescriptorTable(1, getGpuHandle(SLOT_TLAS_SRV));
		cmd->SetComputeRootConstantBufferView(2, m_subRayTracingCB[currentIndex]->GetAddress());
		cmd->SetComputeRootConstantBufferView(3, m_shaderTuningCB[currentIndex]->GetAddress());
		cmd->SetComputeRootShaderResourceView(4, m_materialBuffer[currentIndex]->GetGPUVirtualAddress());
		cmd->SetComputeRootDescriptorTable(5, getGpuHandle(SLOT_SUBCAM_FILTERED_SRV));
		cmd->SetComputeRootUnorderedAccessView(6, m_rayCountBuffer[RAY_CAM_SUB]->GetGPUVirtualAddress());

		D3D12_DISPATCH_RAYS_DESC subCamDesc =
			m_pipeline.MakeDispatchRaysDesc(kSubCamWidth, kSubCamHeight, 2);
		cmd->DispatchRays(&subCamDesc);

		D3D12_RESOURCE_BARRIER toCopy[] = {
			CD3DX12_RESOURCE_BARRIER::Transition(
				m_subCamRawBuffer.Get(),
				D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
				D3D12_RESOURCE_STATE_COPY_SOURCE),
			CD3DX12_RESOURCE_BARRIER::Transition(
				m_subCamFilteredBuffer.Get(),
				D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
				D3D12_RESOURCE_STATE_COPY_DEST),
		};
		cmd->ResourceBarrier(_countof(toCopy), toCopy);

		cmd->CopyResource(m_subCamFilteredBuffer.Get(), m_subCamRawBuffer.Get());

		D3D12_RESOURCE_BARRIER afterCopy[] = {
			CD3DX12_RESOURCE_BARRIER::Transition(
				m_subCamRawBuffer.Get(),
				D3D12_RESOURCE_STATE_COPY_SOURCE,
				D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
			CD3DX12_RESOURCE_BARRIER::Transition(
				m_subCamFilteredBuffer.Get(),
				D3D12_RESOURCE_STATE_COPY_DEST,
				D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
		};
		cmd->ResourceBarrier(_countof(afterCopy), afterCopy);
	}

	// =========================================================================
	//  Pass 1: フル解像度HDRレイトレーシング (RayGen)
	// =========================================================================
	cmd->SetComputeRootSignature(m_pipeline.GetGlobalRootSignature());
	cmd->SetPipelineState1(m_pipeline.GetStateObject());

	cmd->SetComputeRootDescriptorTable(0, getGpuHandle(SLOT_HDR_UAV));  // u0..u2
	cmd->SetComputeRootDescriptorTable(1, getGpuHandle(SLOT_TLAS_SRV)); // t0..t1
	cmd->SetComputeRootConstantBufferView(2, m_rayTracingCB[currentIndex]->GetAddress());
	cmd->SetComputeRootConstantBufferView(3, m_shaderTuningCB[currentIndex]->GetAddress());
	cmd->SetComputeRootShaderResourceView(4, m_materialBuffer[currentIndex]->GetGPUVirtualAddress());
	cmd->SetComputeRootDescriptorTable(5, getGpuHandle(SLOT_SUBCAM_FILTERED_SRV));
	cmd->SetComputeRootUnorderedAccessView(6, m_rayCountBuffer[RAY_CAM_MAIN]->GetGPUVirtualAddress());

	D3D12_DISPATCH_RAYS_DESC primaryDesc =
		m_pipeline.MakeDispatchRaysDesc(WINDOW_WIDTH, WINDOW_HEIGHT, 0);
	cmd->DispatchRays(&primaryDesc);

	// ── バリア (Pass 1 → Pass 2): ヒット距離を UAV → SRV へ遷移 ────────────
	{
		D3D12_RESOURCE_BARRIER barrier = CD3DX12_RESOURCE_BARRIER::Transition(
			m_hitDistBuffer.Get(),
			D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
			D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE
		);
		cmd->ResourceBarrier(1, &barrier);
	}

	// =========================================================================
	//  Pass 2: 低解像度ボリュームフォグ (RayGen_VolFog)
	//          m_hitDistBuffer (t1) を読み、m_volFogBuffer (u2) へ書き込む
	// =========================================================================
	// グローバルRS・StateObject・ルートパラメータは Pass 1 から継続してそのまま使える
	D3D12_DISPATCH_RAYS_DESC volFogDesc =
		m_pipeline.MakeDispatchRaysDesc(m_volFogWidth, m_volFogHeight, 1);
	cmd->DispatchRays(&volFogDesc);

	// ── レイ本数カウンタを Readback バッファへコピー ──────────────────────
	{
		D3D12_RESOURCE_BARRIER toCopySrc[RAY_CAM_COUNT] = {};
		D3D12_RESOURCE_BARRIER toCommon[RAY_CAM_COUNT] = {};
		for(UINT c=0; c<RAY_CAM_COUNT; ++c){
			toCopySrc[c] = CD3DX12_RESOURCE_BARRIER::Transition(
				m_rayCountBuffer[c].Get(),
				D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
				D3D12_RESOURCE_STATE_COPY_SOURCE);
			toCommon[c] = CD3DX12_RESOURCE_BARRIER::Transition(
				m_rayCountBuffer[c].Get(),
				D3D12_RESOURCE_STATE_COPY_SOURCE,
				D3D12_RESOURCE_STATE_COMMON);
		}
		
		
		cmd->ResourceBarrier(RAY_CAM_COUNT, toCopySrc);

		for(UINT c = 0; c<RAY_CAM_COUNT; ++c){
			cmd->CopyResource(m_rayCountReadback[currentIndex][c].Get(), m_rayCountBuffer[c].Get());
		}

		cmd->ResourceBarrier(RAY_CAM_COUNT, toCommon);

		m_rayCountReady[currentIndex] = true;
	}

	// バリア (Pass 2 → Pass 2.5a): 生反射Aと反射ガイドをUAV→SRV
	{
		D3D12_RESOURCE_BARRIER barriers[] = {
			CD3DX12_RESOURCE_BARRIER::Transition(
				m_reflBufferA.Get(),
				D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
				D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
			CD3DX12_RESOURCE_BARRIER::Transition(
				m_reflGuideBuffer.Get(),
				D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
				D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
		};
		cmd->ResourceBarrier(_countof(barriers), barriers);
	}

	// =========================================================================
	//  Pass 2.5: roughness 連動バイラテラル反射ブラー ＋ HDR へ加算合成
	// =========================================================================
	{
		// BlurScale, MaxRadiusPx, NormalThreshold, DepthThreshold
		const float effectiveBlurScale = m_reflBlurParams.enabled
			? m_reflBlurParams.blurScale
			: 0.0f;
		const float reflBlurParams[6] = {
			effectiveBlurScale,
			m_reflBlurParams.maxRadiusPx,
			m_reflBlurParams.normalThreshold,
			m_reflBlurParams.depthThreshold,
			m_reflBlurParams.roughnessScale,
			m_reflBlurParams.roughnessSigma,
		};

		cmd->SetComputeRootSignature(m_pipeline.GetReflBlurRootSignature());
		cmd->SetComputeRootDescriptorTable(2, getGpuHandle(SLOT_REFL_GUIDE_SRV));
		cmd->SetComputeRoot32BitConstants(3, 6, reflBlurParams, 0);

		// 2.5a. 水平ブラー(m_reflBufferA→m_reflBufferB)
		const UINT reflGroupX = (m_reflWidth + 7) / 8;
		const UINT reflGroupY = (m_reflHeight + 7) / 8;
		cmd->SetPipelineState(m_pipeline.GetReflBlurHPSO());
		cmd->SetComputeRootDescriptorTable(0, getGpuHandle(SLOT_REFL_B_UAV));
		cmd->SetComputeRootDescriptorTable(1, getGpuHandle(SLOT_REFL_A_SRV));
		cmd->Dispatch(reflGroupX, reflGroupY, 1);

		// バリア(2.5a→2.5b): ReflB UAV→SRV
		D3D12_RESOURCE_BARRIER barriers25b[] = {
			CD3DX12_RESOURCE_BARRIER::Transition(
				m_reflBufferB.Get(),
				D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
				D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
			CD3DX12_RESOURCE_BARRIER::UAV(m_hdrBuffer.Get()),
		};
		cmd->ResourceBarrier(_countof(barriers25b), barriers25b);

		// 2.5b. 垂直ブラー + フル解像度HDRへ加算(m_reflBufferB→m_hdrBuffer)
		const UINT fullGroupX = (WINDOW_WIDTH + 7) / 8;
		const UINT fullGroupY = (WINDOW_HEIGHT + 7) / 8;
		cmd->SetPipelineState(m_pipeline.GetReflBlurVPSO());
		cmd->SetComputeRootDescriptorTable(0, getGpuHandle(SLOT_HDR_UAV));
		cmd->SetComputeRootDescriptorTable(1, getGpuHandle(SLOT_REFL_B_SRV));
		cmd->Dispatch(fullGroupX, fullGroupY, 1);
	}

	// バリア(Pass 2.5→Pass 3): HDRと低解像度フォグをUAV→SRV
	{
		D3D12_RESOURCE_BARRIER barriers[] = {
			CD3DX12_RESOURCE_BARRIER::Transition(
				m_hdrBuffer.Get(),
				D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
				D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
			CD3DX12_RESOURCE_BARRIER::Transition(
				m_volFogBuffer.Get(),
				D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
				D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
		};
		cmd->ResourceBarrier(_countof(barriers), barriers);
	}

	// =========================================================================
	//  Pass 3: 1/4 解像度ブルーム (抽出 → 水平ブラー → 垂直ブラー)
	// =========================================================================
	const UINT bloomGroupX = (m_bloomWidth + 7) / 8;
	const UINT bloomGroupY = (m_bloomHeight + 7) / 8;

	cmd->SetComputeRootSignature(m_pipeline.GetBloomRootSignature());

	// 3a．高輝度抽出 + 1/4縮小(m_hdrBuffer → m_bloomBufferA)
	{
		const float extractParams[4] = {
			m_postProcessTuning.bloomThreshold,
			m_postProcessTuning.bloomKnee,
			0.0f,0.0f };
		cmd->SetPipelineState(m_pipeline.GetBloomExtractPSO());
		cmd->SetComputeRootDescriptorTable(0, getGpuHandle(SLOT_BLOOM_A_UAV));
		cmd->SetComputeRootDescriptorTable(1, getGpuHandle(SLOT_HDR_SRV));
		cmd->SetComputeRoot32BitConstants(2, 4, extractParams, 0);
		cmd->Dispatch(bloomGroupX, bloomGroupY, 1);
	}

	// バリア(3a → 3b): BloomA UAV → SRV
	{
		D3D12_RESOURCE_BARRIER barrier = CD3DX12_RESOURCE_BARRIER::Transition(
			m_bloomBufferA.Get(),
			D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
			D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE
		);
		cmd->ResourceBarrier(1, &barrier);
	}

	// 3b．水平ガウシアンブラー(m_bloomBufferA → m_bloomBufferB)
	{
		const float blurHParams[4] = { 
			1.0f, // dirX
			0.0f, // dirY
			m_postProcessTuning.bloomSpread,
			0.0f };
		cmd->SetPipelineState(m_pipeline.GetBloomBlurPSO());
		cmd->SetComputeRootDescriptorTable(0, getGpuHandle(SLOT_BLOOM_B_UAV));
		cmd->SetComputeRootDescriptorTable(1, getGpuHandle(SLOT_BLOOM_A_SRV));
		cmd->SetComputeRoot32BitConstants(2, 4, blurHParams, 0);
		cmd->Dispatch(bloomGroupX, bloomGroupY, 1);
	}

	// バリア(3b → 3c): BloomA SRV → UAV, BloomB UAV → SRV
	{
		D3D12_RESOURCE_BARRIER barriers[] = {
			CD3DX12_RESOURCE_BARRIER::Transition(
				m_bloomBufferA.Get(),
				D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
				D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
			CD3DX12_RESOURCE_BARRIER::Transition(
				m_bloomBufferB.Get(),
				D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
				D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
		};
		cmd->ResourceBarrier(_countof(barriers), barriers);
	}

	// 3c．垂直ガウシアンブラー(m_bloomBufferB → m_bloomBufferA)
	{
		const float blurVParams[4] = {
			0.0f, // dirX
			1.0f, // dirY
			m_postProcessTuning.bloomSpread,
			0.0f };
		cmd->SetComputeRootDescriptorTable(0, getGpuHandle(SLOT_BLOOM_A_UAV));
		cmd->SetComputeRootDescriptorTable(1, getGpuHandle(SLOT_BLOOM_B_SRV));
		cmd->SetComputeRoot32BitConstants(2, 4, blurVParams, 0);
		cmd->Dispatch(bloomGroupX, bloomGroupY, 1);
	}

	// バリア(3c → Pass 4): BloomA UAV → SRV
	{
		D3D12_RESOURCE_BARRIER barriers[] = {
			CD3DX12_RESOURCE_BARRIER::Transition(
				m_bloomBufferA.Get(),
				D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
				D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
		};
		cmd->ResourceBarrier(_countof(barriers), barriers);
	}

	// =========================================================================
	//  Pass 4: バイラテラルフォグ合成 + ブルーム加算 + トーンマッピング
	// =========================================================================
	cmd->SetComputeRootSignature(m_pipeline.GetCompositeRootSignature());
	cmd->SetPipelineState(m_pipeline.GetCompositePSO());

	cmd->SetComputeRootDescriptorTable(0, getGpuHandle(SLOT_OUTPUT_UAV)); // u0 (LDR)
	cmd->SetComputeRootDescriptorTable(1, getGpuHandle(SLOT_HDR_SRV)); // t0..t3

	const float compositeParams[4] = {
		m_postProcessTuning.bilateralDepthSigma,
		m_postProcessTuning.bilateralSpatialSigma,
		m_postProcessTuning.bloomIntensity,
		m_postProcessTuning.tonemapExposure,
	};
	cmd->SetComputeRoot32BitConstants(2, 4, compositeParams, 0);

	const UINT groupX = (WINDOW_WIDTH + 7) / 8;
	const UINT groupY = (WINDOW_HEIGHT + 7) / 8;
	cmd->Dispatch(groupX, groupY, 1);

	// ── 次フレーム用の状態復帰バリア（全 SRV → UAV） ───────────────────────
	{
		D3D12_RESOURCE_BARRIER restoreBarriers[] = {
			CD3DX12_RESOURCE_BARRIER::Transition(
				m_hdrBuffer.Get(),
				D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
				D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
			CD3DX12_RESOURCE_BARRIER::Transition(
				m_hitDistBuffer.Get(),
				D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
				D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
			CD3DX12_RESOURCE_BARRIER::Transition(
				m_volFogBuffer.Get(),
				D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
				D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
			CD3DX12_RESOURCE_BARRIER::Transition(
				m_bloomBufferA.Get(),
				D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
				D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
			CD3DX12_RESOURCE_BARRIER::Transition(
				m_bloomBufferB.Get(),
				D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
				D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
			CD3DX12_RESOURCE_BARRIER::Transition(
				m_reflBufferA.Get(),
				D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
				D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
			CD3DX12_RESOURCE_BARRIER::Transition(
				m_reflBufferB.Get(),
				D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
				D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
			CD3DX12_RESOURCE_BARRIER::Transition(
				m_reflGuideBuffer.Get(),
				D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
				D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
		};
		cmd->ResourceBarrier(_countof(restoreBarriers), restoreBarriers);
	}
}

bool RayTracingScene::CreateTex2DUAV(
	DXGI_FORMAT fmt, UINT w, UINT h,
	ComPtr<ID3D12Resource>& outRes, const char* label)
{
	auto heapProp = CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_DEFAULT);
	auto desc = CD3DX12_RESOURCE_DESC::Tex2D(
		fmt, w, h, 1, 1, 1, 0, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);

	HRESULT hr = g_Engine->Device()->CreateCommittedResource(
		&heapProp, D3D12_HEAP_FLAG_NONE, &desc,
		D3D12_RESOURCE_STATE_UNORDERED_ACCESS, nullptr,
		IID_PPV_ARGS(outRes.GetAddressOf()));

	if(FAILED(hr)){
		DebugLog("%sの生成に失敗 (%ux%u)\n", label, w, h);
		return false;
	}
	return true;
}

void RayTracingScene::RegisterTexUAV(UINT slot, ID3D12Resource* res, DXGI_FORMAT fmt){
	auto cpuHandle = m_dxrDescHeap->GetCPUDescriptorHandleForHeapStart();
	cpuHandle.ptr += static_cast<SIZE_T>(slot) * m_dxrDescIncrementSize;

	D3D12_UNORDERED_ACCESS_VIEW_DESC uavDesc = {};
	uavDesc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
	uavDesc.Format = fmt;
	g_Engine->Device()->CreateUnorderedAccessView(res, nullptr, &uavDesc, cpuHandle);
}

void RayTracingScene::RegisterTexSRV(UINT slot, ID3D12Resource* res, DXGI_FORMAT fmt){
	auto cpuHandle = m_dxrDescHeap->GetCPUDescriptorHandleForHeapStart();
	cpuHandle.ptr += static_cast<SIZE_T>(slot) * m_dxrDescIncrementSize;

	D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
	srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	srvDesc.Format = fmt;
	srvDesc.Texture2D.MipLevels = 1;
	g_Engine->Device()->CreateShaderResourceView(res, &srvDesc, cpuHandle);
}

bool RayTracingScene::CreateMaterialBuffers()
{
	if (m_totalMeshes == 0) return true;
	const UINT64 bufferSize = sizeof(MaterialParam) * m_totalMeshes;

	for (UINT f = 0; f < Engine::FRAME_BUFFER_COUNT; ++f)
	{
		m_materialBuffer[f] = CreateBuffer(
			bufferSize,
			D3D12_RESOURCE_FLAG_NONE,
			D3D12_RESOURCE_STATE_GENERIC_READ,
			D3D12_HEAP_TYPE_UPLOAD);

		if (!m_materialBuffer[f]) return false;

		void* pMapped = nullptr;
		if (FAILED(m_materialBuffer[f]->Map(0, nullptr, &pMapped))) return false;
		m_mappedMaterials[f] = static_cast<MaterialParam*>(pMapped);

		SyncMaterialBuffer(f);
	}
	return true;
}

bool RayTracingScene::ApplyPassScalesIfNeeded(){
	if (m_passScales == m_appliedPassScales) return false;
	if (!m_dxrDescHeap) return false;

	const bool changeVolFog = (m_passScales.volFogDownScale != m_appliedPassScales.volFogDownScale);
	const bool changeRefl = (m_passScales.reflectionDownScale != m_appliedPassScales.reflectionDownScale);
	const bool changeBloom = (m_passScales.bloomDownScale != m_appliedPassScales.bloomDownScale);

	UINT newVolW = m_volFogWidth, newVolH = m_volFogHeight;
	UINT newReflW = m_reflWidth, newReflH = m_reflHeight;
	UINT newBloomW = m_bloomWidth, newBloomH = m_bloomHeight;

	ComPtr<ID3D12Resource> newVolFog;
	ComPtr<ID3D12Resource> newReflA, newReflB;
	ComPtr<ID3D12Resource> newBloomA, newBloomB;

	if(changeVolFog){
		const UINT s = static_cast<UINT>(std::clamp(m_passScales.volFogDownScale, 1, 8));
		newVolW = (WINDOW_WIDTH + s - 1) / s;
		newVolH = (WINDOW_HEIGHT + s - 1) / s;
		if(!CreateTex2DUAV(DXGI_FORMAT_R16G16B16A16_FLOAT, newVolW, newVolH, newVolFog, "フォグバッファ再生成")){
			m_passScales = m_appliedPassScales;
			return false;
		}
	}

	if(changeRefl){
		const UINT s = static_cast<UINT>(std::clamp(m_passScales.reflectionDownScale, 1, 8));
		newReflW = (WINDOW_WIDTH + s - 1) / s;
		newReflH = (WINDOW_HEIGHT + s - 1) / s;
		if (!CreateTex2DUAV(DXGI_FORMAT_R16G16B16A16_FLOAT, newReflW, newReflH, newReflA, "反射バッファA再生成")
			|| !CreateTex2DUAV(DXGI_FORMAT_R16G16B16A16_FLOAT, newReflW, newReflH, newReflB, "反射バッファB再生成"))
		{
			m_passScales = m_appliedPassScales;
			return false;
		}
	}

	if (changeBloom) {
		const UINT s = static_cast<UINT>(std::clamp(m_passScales.bloomDownScale, 1, 8));
		newBloomW = (WINDOW_WIDTH + s - 1) / s;
		newBloomH = (WINDOW_HEIGHT + s - 1) / s;
		if (!CreateTex2DUAV(DXGI_FORMAT_R16G16B16A16_FLOAT, newBloomW, newBloomH, newBloomA, "ブルームバッファA再生成")
			|| !CreateTex2DUAV(DXGI_FORMAT_R16G16B16A16_FLOAT, newBloomW, newBloomH, newBloomB, "ブルームバッファB再生成"))
		{
			m_passScales = m_appliedPassScales;
			return false;
		}
	}

	g_Engine->WaitForGpu();

	if(changeVolFog){
		m_volFogBuffer = std::move(newVolFog);
		m_volFogWidth = newVolW;
		m_volFogHeight = newVolH;
		RegisterTexUAV(SLOT_VOLFOG_UAV, m_volFogBuffer.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT);
		RegisterTexSRV(SLOT_VOLFOG_SRV, m_volFogBuffer.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT);
	}

	if (changeRefl) {
		m_reflBufferA = std::move(newReflA);
		m_reflBufferB = std::move(newReflB);
		m_reflWidth = newReflW;
		m_reflHeight = newReflH;
		RegisterTexUAV(SLOT_REFL_A_UAV, m_reflBufferA.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT);
		RegisterTexUAV(SLOT_REFL_B_UAV, m_reflBufferB.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT);
		RegisterTexSRV(SLOT_REFL_A_SRV, m_reflBufferA.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT);
		RegisterTexSRV(SLOT_REFL_B_SRV, m_reflBufferB.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT);
	}

	if (changeBloom) {
		m_bloomBufferA = std::move(newBloomA);
		m_bloomBufferB = std::move(newBloomB);
		m_bloomWidth = newBloomW;
		m_bloomHeight = newBloomH;
		RegisterTexUAV(SLOT_BLOOM_A_UAV, m_bloomBufferA.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT);
		RegisterTexUAV(SLOT_BLOOM_B_UAV, m_bloomBufferB.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT);
		RegisterTexSRV(SLOT_BLOOM_A_SRV, m_bloomBufferA.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT);
		RegisterTexSRV(SLOT_BLOOM_B_SRV, m_bloomBufferB.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT);
	}

	m_appliedPassScales = m_passScales;
	return true;
}

void RayTracingScene::SyncMaterialBuffer(UINT frameIndex)
{
	if (!m_mappedMaterials[frameIndex]) return;

	for (UINT m = 0; m < kModelCount; ++m)
	{
		if (!m_models[m]) continue;
		const auto& params = m_models[m]->GetMaterialParams();
		if (params.empty()) continue;

		std::memcpy(
			m_mappedMaterials[frameIndex] + m_meshBase[m],
			params.data(),
			sizeof(MaterialParam) * params.size());
	}
}

bool RayTracingScene::CreateRayCountBuffers()
{
	constexpr UINT64 bufferSize = sizeof(uint32_t) * kRayStatCount;

	// 1. GPU カウンタ本体（UAV 状態で作成）
	for(UINT c =0; c<RAY_CAM_COUNT; ++c){
		m_rayCountBuffer[c] = CreateBuffer(
			bufferSize,
			D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
			D3D12_RESOURCE_STATE_COMMON,
			D3D12_HEAP_TYPE_DEFAULT);
		if (!m_rayCountBuffer[c]) { return false; }
	}	

	// 2. 毎フレームの 0 クリア用 Upload バッファ
	m_rayCountZeroUpload = CreateBuffer(
		bufferSize,
		D3D12_RESOURCE_FLAG_NONE,
		D3D12_RESOURCE_STATE_GENERIC_READ,
		D3D12_HEAP_TYPE_UPLOAD);
	if (!m_rayCountZeroUpload) { return false; }

	void* pZero = nullptr;
	if (FAILED(m_rayCountZeroUpload->Map(0, nullptr, &pZero))) { return false; }
	std::memset(pZero, 0, bufferSize);
	m_rayCountZeroUpload->Unmap(0, nullptr);

	// 3. CPU 読み取り用 Readback バッファ（フレーム数分）
	for (UINT i = 0; i < Engine::FRAME_BUFFER_COUNT; ++i)
	{
		for(UINT c = 0; c<RAY_CAM_COUNT; ++c){
			m_rayCountReadback[i][c] = CreateBuffer(
				bufferSize,
				D3D12_RESOURCE_FLAG_NONE,
				D3D12_RESOURCE_STATE_COPY_DEST,
				D3D12_HEAP_TYPE_READBACK);
			if (!m_rayCountReadback[i][c]) { return false; }

			void* pMapped = nullptr;
			if (FAILED(m_rayCountReadback[i][c]->Map(0, nullptr, &pMapped))) { return false; }
			m_mappedRayCountReadback[i][c] = static_cast<const uint32_t*>(pMapped);
		}		
		m_rayCountReady[i] = false;
	}

	return true;
}

void RayTracingScene::ReadbackRayStats(UINT currentIndex)
{
	if (!m_rayCountReady[currentIndex]) return;

	PerformanceGUI::RayStats stats = {};

	// MoveToNextFrame() により、このスロットの前フレーム GPU 完了は保証済み
	for(UINT c=0; c<RAY_CAM_COUNT; ++c){
		const uint32_t* counts = m_mappedRayCountReadback[currentIndex][c];
		if (!counts) return;

		auto& cam = stats.cameras[c];
		cam.primary = counts[0];
		cam.reflect = counts[1];
		cam.shadow = counts[2];
		cam.volFog = counts[3];

		stats.primary += cam.primary;
		stats.reflect += cam.reflect;
		stats.shadow += cam.shadow;
		stats.volFog += cam.volFog;

		const uint32_t* mainCounts = m_mappedRayCountReadback[currentIndex][RAY_CAM_MAIN];
		if (mainCounts)
			m_subCamMonitorVisible = (mainCounts[4] > 0u);
	}
	stats.valid = true;
	g_Engine->SetRayStats(stats);
}