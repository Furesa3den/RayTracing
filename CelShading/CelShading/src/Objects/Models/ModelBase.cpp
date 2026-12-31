#include "Core/Engine.h"
#include "Core/App.h"
#include "Objects/Models/ModelBase.h"
#include "Objects/AssimpLoader.h"
#include "Graphics/Texture2D.h"

#include <filesystem>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace fs = std::filesystem;

namespace
{
	std::string PathStemToUtf8(const std::wstring& pathStr) {
		if (pathStr.empty()) return {};
		const auto u8 = fs::path(pathStr).stem().u8string();
		return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
	}

	// "kMat"接頭辞がついている場合は省略して成形する
	std::string FormatPreseName(const char* rawName, size_t fallbackIndex)
	{
		if (!rawName || rawName[0] == '\0') {
			return "Material_" + std::to_string(fallbackIndex);
		}

		std::string_view sv(rawName);
		if (sv.size() > 4 && sv.substr(0, 4) == "kMat") {
			sv.remove_prefix(4);
		}
		return std::string(sv);
	}

	XMVECTOR SampleVectorKeys(
		const std::vector<VectorKey>& keys,
		float time,
		XMVECTOR defaultValue)
	{
		if (keys.empty()) return defaultValue;
		if (keys.size() == 1 || time <= keys.front().Time) return XMLoadFloat3(&keys.front().Value);
		if (time >= keys.back().Time) return XMLoadFloat3(&keys.back().Value);

		for (size_t i = 0; i + 1 < keys.size(); ++i)
		{
			if (time < keys[i + 1].Time)
			{
				float dt = keys[i + 1].Time - keys[i].Time;
				float t = (dt > 0.0f) ? (time - keys[i].Time) / dt : 0.0f;
				return XMVectorLerp(
					XMLoadFloat3(&keys[i].Value),
					XMLoadFloat3(&keys[i + 1].Value),
					t);
			}
		}
		return XMLoadFloat3(&keys.back().Value);
	}

	XMVECTOR SampleQuatKeys(
		const std::vector<QuatKey>& keys,
		float time,
		XMVECTOR defaultValue)
	{
		if (keys.empty()) return defaultValue;
		if (keys.size() == 1 || time <= keys.front().Time) return XMLoadFloat4(&keys.front().Value);
		if (time >= keys.back().Time) return XMLoadFloat4(&keys.back().Value);

		for (size_t i = 0; i + 1 < keys.size(); ++i)
		{
			if (time < keys[i + 1].Time)
			{
				float dt = keys[i + 1].Time - keys[i].Time;
				float t = (dt > 0.0f) ? (time - keys[i].Time) / dt : 0.0f;
				XMVECTOR q0 = XMLoadFloat4(&keys[i].Value);
				XMVECTOR q1 = XMLoadFloat4(&keys[i + 1].Value);

				// XMQuaternionSlerpは内部で最短毛色を選択しt球面線形補完する
				return XMQuaternionNormalize(XMQuaternionSlerp(q0, q1, t));
			}
		}
		return XMLoadFloat4(&keys.back().Value);
	}

	ComPtr<ID3D12Resource> CreateUploadBufferWithData(const void* data, size_t size) {
		auto heapProp = CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_UPLOAD);
		auto desc = CD3DX12_RESOURCE_DESC::Buffer(size);

		ComPtr<ID3D12Resource> buf;
		if (FAILED(g_Engine->Device()->CreateCommittedResource(
			&heapProp,
			D3D12_HEAP_FLAG_NONE,
			&desc,
			D3D12_RESOURCE_STATE_GENERIC_READ,
			nullptr,
			IID_PPV_ARGS(buf.GetAddressOf()))))
		{
			return nullptr;
		}

		if (data != nullptr) {
			void* mapped = nullptr;
			if (SUCCEEDED(buf->Map(0, nullptr, &mapped))) {
				std::memcpy(mapped, data, size);
				buf->Unmap(0, nullptr);
			}
		}
		return buf;
	}
}

namespace Objects {

	ModelBase::ModelBase(const wchar_t* filePath, bool inverseU, bool inverseV, bool loadBones)
	{
		modelFile = filePath;
		ImportSettings importSetting{
			modelFile,
			m_meshes,
			inverseU,
			inverseV,
			loadBones ? &m_skeleton : nullptr
		};

		AssimpLoader loader;
		if (!loader.Load(importSetting)) {
			DebugLog("モデル読み込みに失敗\n");
			return;
		}

#ifdef _DEBUG
		if (loadBones) {
			DebugLog("Skeleton: bones=%zu nodes=%zu\n", m_skeleton.Bones.size(), m_skeleton.Nodes.size());
			for (size_t b = 0; b < m_skeleton.Bones.size(); ++b) {
				DebugLog("  bone[%zu] %s\n", b, m_skeleton.Bones[b].Name.c_str());
			}
		}

		// 診断用: メッシュごとの頂点数・三角形数・テクスチャ・バウンディングボックスを出力する。
		// メッシュ同士の重なり（バウンディングボックスの交差）や、テクスチャの割り当てを確認するためのもの。
		for (size_t i = 0; i < m_meshes.size(); i++) {
			const auto& m = m_meshes[i];
			float mn[3] = { FLT_MAX,  FLT_MAX,  FLT_MAX };
			float mx[3] = { -FLT_MAX, -FLT_MAX, -FLT_MAX };
			for (const auto& v : m.Vertices) {
				mn[0] = (std::min)(mn[0], v.Position.x); mx[0] = (std::max)(mx[0], v.Position.x);
				mn[1] = (std::min)(mn[1], v.Position.y); mx[1] = (std::max)(mx[1], v.Position.y);
				mn[2] = (std::min)(mn[2], v.Position.z); mx[2] = (std::max)(mx[2], v.Position.z);
			}
			DebugLog("mesh[%zu] verts=%zu tris=%zu tex=%ls%s bounds=(%.1f,%.1f,%.1f)-(%.1f,%.1f,%.1f)\n",
				i, m.Vertices.size(), m.Indices.size() / 3,
				m.DiffuseMap.c_str(), m.EmbeddedDiffuse.Key.c_str(),
				mn[0], mn[1], mn[2], mx[0], mx[1], mx[2]);
		}
#endif

		if (!CreateVertexBuffer()) {
			DebugLog("頂点バッファの生成に失敗\n");
			return;
		}

		if (!CreateIndexBuffer()) {
			DebugLog("インデックスバッファの生成に失敗\n");
			return;
		}

		if (HasSkeleton()) {
			if (!CreateGpuSkinningBuffers()) {
				DebugLog("GPUスキニング用バッファの生成に失敗\n");
				return;
			}
		}

		m_materialParams.resize(
			m_meshes.size(),
			MaterialParam{
				.emissive = {0.0f, 0.0f, 0.0f},
				.roughness = 0.8f,
				.metallic = 0.0f,
				.specularScale = 0.1f,
				.sheen = 0.0f,
				.wrap = 0.0f,
				.sheenColor = {0.0f, 0.0f, 0.0f},
				.fabricFreq = 0.0f
			}
		);

		m_shaderTypes.resize(m_meshes.size(), ShaderType::Default);

		m_name = PathStemToUtf8(modelFile ? modelFile : L"");
		if (m_name.empty()) m_name = "Model";

		// ApplyMeshConfigsを呼ばない汎用モデル用の初期スロット
		if (!m_meshes.empty()) {
			MaterialSlot defaultSlot;
			defaultSlot.name = "Default";
			defaultSlot.param = m_materialParams[0];
			defaultSlot.shaderTypeMask = (1u << static_cast<uint32_t>(ShaderType::Default));
			defaultSlot.meshIndices.resize(m_meshes.size());
			for (size_t i = 0; i < m_meshes.size(); ++i) {
				defaultSlot.meshIndices[i] = i;
			}
			m_materialSlots.push_back(std::move(defaultSlot));
		}

	}

	ModelBase::~ModelBase()
	{
		for (size_t f = 0; f < m_boneMatrixBuffers.size(); ++f) {
			if (m_boneMatrixBuffers[f] && m_mappedBoneMatrices[f]) {
				m_boneMatrixBuffers[f]->Unmap(0, nullptr);
				m_mappedBoneMatrices[f] = nullptr;
			}
		}
		m_boneMatrixBuffers.clear();
		m_mappedBoneMatrices.clear();
		m_bindVertexBuffers.clear();
		m_skinDataBuffers.clear();

		for (auto* vb : m_vertexBuffers) { delete vb; }
		m_vertexBuffers.clear();

		for (auto* ib : m_indexBuffers) { delete ib; }
		m_indexBuffers.clear();

		m_textures.clear();
	}

	Models::VRMModel* ModelBase::AsVRMModel() { return nullptr; }
	const Models::VRMModel* ModelBase::AsVRMModel() const { return nullptr; }

	void ModelBase::ApplyMeshConfigs(
		const MeshConfig* configs,
		size_t configCount,
		const MaterialBinding& fallbackMaterial,
		ShaderType fallbackShader)
	{
		m_materialSlots.clear();
		if (m_meshes.empty()) return;

		for (size_t i = 0; i < m_meshes.size(); ++i) {
			const bool inRange = (configs != nullptr) && (i < configCount);
			const MaterialBinding& binding = inRange ? configs[i].material : fallbackMaterial;
			const ShaderType shaderType = inRange ? configs[i].shaderType : fallbackShader;

			m_materialParams[i] = binding.param;
			m_shaderTypes[i] = shaderType;

			const uint32_t typeBit = (1u << static_cast<uint32_t>(shaderType));

			// 同一のマテリアル定数を参照する既存スロットを検索
			auto it = std::find_if(m_materialSlots.begin(), m_materialSlots.end(),
				[&](const MaterialSlot& slot)
				{
					if (binding.presetKey != nullptr) {
						return slot.presetKey == binding.presetKey;
					}
					return slot.presetKey == nullptr
						&& binding.name != nullptr
						&& slot.name == FormatPreseName(binding.name, 0);
				});

			if (it != m_materialSlots.end()) {
				it->meshIndices.push_back(i);
				it->shaderTypeMask |= typeBit;
			}
			else {
				MaterialSlot slot;
				slot.name = FormatPreseName(binding.name, m_materialSlots.size());
				slot.presetKey = binding.presetKey;
				slot.param = binding.param;
				slot.defaultParam = binding.param;
				slot.meshIndices.push_back(i);
				slot.shaderTypeMask = typeBit;
				slot.userModified = false;
				m_materialSlots.push_back(std::move(slot));
			}
		}
	}

	void ModelBase::PostEvaluatePose(
		float /*deltaTime*/,
		std::vector<DirectX::XMMATRIX>& /*localTransforms*/,
		std::vector<DirectX::XMMATRIX>& /*globalTransforms*/)
	{
	}

	bool ModelBase::NeedsPoseUpdate() const { return false; }

	void ModelBase::OnAnimationReset() {}

	DirectX::XMMATRIX ModelBase::ComputeWorldToModelRotation() const
	{
		// m_transform は列ベクトル規約の 3x4 (ObjectToWorld)
		// 各列がモデルローカル X/Y/Z 軸のワールド方向を表す
		auto normalizeCol = [](float x, float y, float z, XMVECTOR fallback) {
			const XMVECTOR v = XMVectorSet(x, y, z, 0.0f);
			return (XMVectorGetX(XMVector3LengthSq(v)) > 1e-8f) ? XMVector3Normalize(v) : fallback;
			};

		const XMVECTOR c0 = normalizeCol(m_transform[0][0], m_transform[1][0], m_transform[2][0], XMVectorSet(1.0f, 0.0f, 0.0f, 0.0f));
		const XMVECTOR c1 = normalizeCol(m_transform[0][1], m_transform[1][1], m_transform[2][1], XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f));
		const XMVECTOR c2 = normalizeCol(m_transform[0][2], m_transform[1][2], m_transform[2][2], XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f));

		XMFLOAT3 f0{}, f1{}, f2{};
		XMStoreFloat3(&f0, c0);
		XMStoreFloat3(&f1, c1);
		XMStoreFloat3(&f2, c2);

		// 行ベクトル規約で XMVector3TransformNormal(vWorld, mat) = (dot(vWorld, c0), dot(vWorld, c1), dot(vWorld, c2))
		XMFLOAT4X4 m(
			f0.x, f1.x, f2.x, 0.0f,
			f0.y, f1.y, f2.y, 0.0f,
			f0.z, f1.z, f2.z, 0.0f,
			0.0f, 0.0f, 0.0f, 1.0f);
		return XMLoadFloat4x4(&m);
	}

#pragma region 読み込み

	// DXR 用: シェーダービジブルなヒープに直接 SRV を書き込む
	void ModelBase::LoadMaterial(
		ComPtr<ID3D12DescriptorHeap>& heap,
		UINT incrementSize,
		UINT slotBegin,
		UINT slotStride)
	{
		auto device = g_Engine->Device();
		m_textures.clear();
		std::unordered_map<std::string, Texture2D*> embeddedCache;

		for (size_t i = 0; i < m_meshes.size(); i++) {
			Texture2D* mainTex = nullptr;
			const auto& emb = m_meshes[i].EmbeddedDiffuse;

			if (!emb.Data.empty() && emb.Height == 0) {
				auto it = embeddedCache.find(emb.Key);
				if (it != embeddedCache.end()) {
					mainTex = it->second;
				}
				else {
					mainTex = Texture2D::GetFromMemory(emb.Data.data(), emb.Data.size());
					embeddedCache[emb.Key] = mainTex;
					if (mainTex) m_textures.emplace_back(mainTex);
				}
			}
			else if(!m_meshes[i].DiffuseMap.empty()) {
				auto texPath = ReplaceExtension(m_meshes[i].DiffuseMap, "tga");
				mainTex = Texture2D::Get(texPath);
				if (mainTex) m_textures.emplace_back(mainTex);
			}
			else {
				mainTex = Texture2D::GetWhite();
				if (mainTex) m_textures.emplace_back(mainTex);
			}

			if (!mainTex) continue;

			D3D12_CPU_DESCRIPTOR_HANDLE cpuHandle = heap->GetCPUDescriptorHandleForHeapStart();
			cpuHandle.ptr += (slotBegin + i * slotStride) * incrementSize;

			auto srvDesc = mainTex->ViewDesc();
			device->CreateShaderResourceView(mainTex->Resource(), &srvDesc, cpuHandle);
		}
	}

	bool ModelBase::LoadAnimationClip(const wchar_t* filePath, AnimationClip& outClip)
	{
		AssimpLoader loader;
		return loader.LoadAnimation(filePath, outClip);
	}

	bool ModelBase::LoadAnimation(const wchar_t* filePath)
	{
		if (!LoadAnimationClip(filePath, m_animation))
		{
			return false;
		}

		m_animTime = 0.0f;
		m_hasAnim = true;
		m_animPaused = false;
		m_animPoseDirty = true;
		OnAnimationReset();

#ifdef _DEBUG
		// モデル側と一致したチャンネル数を確認(0件ならボーン名不一致)
		size_t matched = 0;
		for (const auto& node:m_skeleton.Nodes)
		{
			if (m_animation.Channels.count(node.Name)) ++matched;
		}
		DebugLog("Animation channel match: %zu / %zu nodes\n", matched, m_skeleton.Nodes.size());
#endif
		return true;
	}

#pragma endregion

#pragma region 生成処理

	void ModelBase::CreateTLAS(
		D3D12_RAYTRACING_INSTANCE_DESC* instanceDescs,
		UINT meshBase,
		const std::vector<ComPtr<ID3D12Resource>>& blas)
	{
		for (UINT i = 0; i < static_cast<UINT>(m_meshes.size()); i++)
		{
			const UINT g = meshBase + i; // 通し番号
			auto& inst = instanceDescs[g];
			memset(&inst, 0, sizeof(inst));
			// 単位行列 + X 方向の平行移動（行優先 3x4）
			for (int i = 0; i < 3; i++)
			{
				for (int k = 0; k < 4; k++)
				{
					inst.Transform[i][k] = m_transform[i][k];
				}
			}
			inst.InstanceID = i; // モデル内メッシュ番号（デバッグ色を両モデルで揃える）
			inst.InstanceMask = 0xFF;
			inst.InstanceContributionToHitGroupIndex = g; // ヒットグループレコードは通し番号で参照
			inst.Flags = D3D12_RAYTRACING_INSTANCE_FLAG_NONE;
			inst.AccelerationStructure = blas[g]->GetGPUVirtualAddress();
		}
	}

	// メッシュの数だけ頂点バッファを用意する
	bool ModelBase::CreateVertexBuffer() {
		m_vertexBuffers.reserve(m_meshes.size());
		for (size_t i = 0; i < m_meshes.size(); i++) {
			const auto& mesh = m_meshes[i];
			auto size = sizeof(Vertex) * mesh.Vertices.size();
			auto stride = sizeof(Vertex);

			const bool isSkinnedMesh = HasSkeleton() && (mesh.SkinData.size() == mesh.Vertices.size());
			VertexBuffer* pVB = isSkinnedMesh
				? VertexBuffer::CreateUAV(size, stride)
				: new VertexBuffer(size, stride, mesh.Vertices.data());

			if (!pVB->IsValid()) {
				delete pVB;
				return false;
			}

			m_vertexBuffers.push_back(pVB);
		}

		return true;
	}

	bool ModelBase::CreateIndexBuffer() {
		m_indexBuffers.reserve(m_meshes.size());
		for (size_t i = 0; i < m_meshes.size(); i++) {
			auto size = sizeof(uint32_t) * m_meshes[i].Indices.size();
			auto indices = m_meshes[i].Indices.data();
			auto pIB = new IndexBuffer(size, indices);

			if (!pIB->IsValid()) return false;

			m_indexBuffers.push_back(pIB);
		}

		return true;
	}

	bool ModelBase::CreateGpuSkinningBuffers() {
		const size_t meshCount = m_meshes.size();
		m_bindVertexBuffers.resize(meshCount);
		m_skinDataBuffers.resize(meshCount);

		for (size_t m = 0; m < meshCount; ++m) {
			const auto& mesh = m_meshes[m];
			if (mesh.SkinData.size() != mesh.Vertices.size() || mesh.Vertices.empty()) continue;

			m_bindVertexBuffers[m] = CreateUploadBufferWithData(
				mesh.Vertices.data(), sizeof(Vertex) * mesh.Vertices.size());
			m_skinDataBuffers[m] = CreateUploadBufferWithData(
				mesh.SkinData.data(), sizeof(VertexSkinData) * mesh.SkinData.size());

			if (!m_bindVertexBuffers[m] || !m_skinDataBuffers[m]) return false;
		}

		// ボーン行列バッファをフレーム数分確保して永続マップ
		const size_t boneBufSize = sizeof(DirectX::XMFLOAT4X4) * m_skeleton.Bones.size();
		m_boneMatrixBuffers.resize(Engine::FRAME_BUFFER_COUNT);
		m_mappedBoneMatrices.resize(Engine::FRAME_BUFFER_COUNT, nullptr);

		for (UINT f = 0; f < Engine::FRAME_BUFFER_COUNT; ++f) {
			m_boneMatrixBuffers[f] = CreateUploadBufferWithData(nullptr, boneBufSize);
			if (!m_boneMatrixBuffers[f]) return false;

			void* mapped = nullptr;
			if (FAILED(m_boneMatrixBuffers[f]->Map(0, nullptr, &mapped))) return false;
			m_mappedBoneMatrices[f] = static_cast<DirectX::XMFLOAT4X4*>(mapped);
		}
		
		return true;
	}

#pragma endregion

#pragma region 更新処理

	void ModelBase::UpdateBoneMatrices(UINT frameIndex, float deltaTime)
	{
		if (m_skeleton.Bones.empty() || m_skeleton.Nodes.empty()) return;
		if (frameIndex >= m_mappedBoneMatrices.size() || !m_mappedBoneMatrices[frameIndex]) return;

		// 1．ノード階層を親→子の順にたどり、各ノードのグローバル行列を求める
		const size_t nodeCount = m_skeleton.Nodes.size();
		std::vector<XMMATRIX> localTransforms(nodeCount);
		std::vector<XMMATRIX> globalTransforms(nodeCount);

		for (size_t i = 0; i < nodeCount; ++i) {
			const auto& node = m_skeleton.Nodes[i];
			XMMATRIX local = XMLoadFloat4x4(&node.LocalTransform);

			// 再生中のアニメーションにこのノードのチャンネルがあれば補間行列に差し替え
			if(m_hasAnim){
				auto it = m_animation.Channels.find(node.Name);
				if(it != m_animation.Channels.end()){
					const auto& ch = it->second;
					XMVECTOR baseS, baseR, baseT;
					if(!XMMatrixDecompose(&baseS, &baseR, &baseT, local)){
						baseS = XMVectorSet(1.0f, 1.0f, 1.0f, 0.0f);
						baseR = XMQuaternionIdentity();
						baseT = XMVectorZero();
					}

					XMVECTOR S = SampleVectorKeys(ch.Scales, m_animTime, baseS);
					XMVECTOR R = SampleQuatKeys(ch.Rotations, m_animTime, baseR);
					XMVECTOR T = SampleVectorKeys(ch.Positions, m_animTime, baseT);
					local = XMMatrixScalingFromVector(S)
						* XMMatrixRotationQuaternion(R)
						* XMMatrixTranslationFromVector(T);
				}
			}

			localTransforms[i] = local;
			globalTransforms[i] = (node.ParentIndex >= 0)
				? (local * globalTransforms[node.ParentIndex])
				: local;
		}

		// 1.5．派生モデル固有のポストポーズ処理（VRM SpringBone など）
		PostEvaluatePose(deltaTime, localTransforms, globalTransforms);

		// 2．各ボーンの最終スキニング行列(Offset * Global)を算出してGPUバッファへコピー
		const size_t boneCount = m_skeleton.Bones.size();
		m_boneMatrices.resize(boneCount);
		for (size_t b = 0; b < boneCount; ++b) {
			XMStoreFloat4x4(&m_boneMatrices[b], XMMatrixIdentity());
		}

		for (size_t i = 0; i < nodeCount; ++i) {
			const int boneIdx = m_skeleton.Nodes[i].BoneIndex;
			if (boneIdx >= 0 && static_cast<size_t>(boneIdx) < boneCount) {
				XMMATRIX offset = XMLoadFloat4x4(&m_skeleton.Bones[boneIdx].OffsetMatrix);
				XMStoreFloat4x4(&m_boneMatrices[boneIdx], offset * globalTransforms[i]);
			}
		}

		std::memcpy(
			m_mappedBoneMatrices[frameIndex],
			m_boneMatrices.data(),
			sizeof(XMFLOAT4X4) * boneCount);
	}

	void ModelBase::DispatchSkinning(
		ID3D12GraphicsCommandList* cmd,
		ID3D12RootSignature* rootSig,
		ID3D12PipelineState* pso,
		UINT frameIndex)
	{
		if (!HasSkeleton() || frameIndex >= m_boneMatrixBuffers.size()) return;

		std::vector<D3D12_RESOURCE_BARRIER> toUav;
		std::vector<D3D12_RESOURCE_BARRIER> toSrv;
		toUav.reserve(m_meshes.size());
		toSrv.reserve(m_meshes.size());

		for (size_t m = 0; m < m_meshes.size(); ++m) {
			if (!m_bindVertexBuffers[m] || !m_skinDataBuffers[m]) continue;
			ID3D12Resource* outVB = m_vertexBuffers[m]->GetResource();
			toUav.push_back(CD3DX12_RESOURCE_BARRIER::Transition(
				outVB,
				D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
				D3D12_RESOURCE_STATE_UNORDERED_ACCESS));
			toSrv.push_back(CD3DX12_RESOURCE_BARRIER::Transition(
				outVB,
				D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
				D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE));
		}
		if (toUav.empty()) return;

		// 1. 全メッシュの出力VBをまとめて SRV → UAV へ遷移
		cmd->ResourceBarrier(static_cast<UINT>(toUav.size()), toUav.data());

		cmd->SetComputeRootSignature(rootSig);
		cmd->SetPipelineState(pso);
		cmd->SetComputeRootShaderResourceView(2, m_boneMatrixBuffers[frameIndex]->GetGPUVirtualAddress());

		const UINT boneCount = static_cast<UINT>(m_skeleton.Bones.size());

		// 2. メッシュごとにDispatch（GPU内で並列実行される）
		for (size_t m = 0; m < m_meshes.size(); ++m) {
			if (!m_bindVertexBuffers[m] || !m_skinDataBuffers[m]) continue;

			const UINT vertCount = static_cast<UINT>(m_meshes[m].Vertices.size());
			const UINT constants[2] = { vertCount, boneCount };

			cmd->SetComputeRootShaderResourceView(0, m_bindVertexBuffers[m]->GetGPUVirtualAddress());
			cmd->SetComputeRootShaderResourceView(1, m_skinDataBuffers[m]->GetGPUVirtualAddress());
			cmd->SetComputeRootUnorderedAccessView(3, m_vertexBuffers[m]->GetResource()->GetGPUVirtualAddress());
			cmd->SetComputeRoot32BitConstants(4, 2, constants, 0);

			const UINT groupX = (vertCount + 63u) / 64u;
			cmd->Dispatch(groupX, 1, 1);
		}

		// 3. 全メッシュの出力VBをまとめて UAV → SRV へ遷移（UpdateBLAS / ClosestHit 用）
		cmd->ResourceBarrier(static_cast<UINT>(toSrv.size()), toSrv.data());
	}

	bool ModelBase::UpdateAnimation(float deltaTime, UINT frameIndex){
		if (!HasSkeleton()) return false;

		bool dirty = m_animPoseDirty;
		m_animPoseDirty = false;

		if (m_hasAnim && m_animation.Duration > 0.0f && !m_animPaused && m_animSpeed > 0.0f) {
			const float prevTime = m_animTime;
			m_animTime += deltaTime * m_animation.TicksPerSecond * m_animSpeed;
			if (m_loopAnim) {
				m_animTime = std::fmod(m_animTime, m_animation.Duration);
				if (m_animTime < 0.0f) m_animTime += m_animation.Duration;
			}
			else if (m_animTime > m_animation.Duration) {
				m_animTime = m_animation.Duration;
				m_animPaused = true;
			}

			if (m_animTime != prevTime) dirty = true;
		}

		if (!dirty && !NeedsPoseUpdate()) return false;

		UpdateBoneMatrices(frameIndex, deltaTime);
		return true;
	}

#pragma endregion

#pragma region マテリアル管理
	void ModelBase::SetName(std::string name) { m_name = std::move(name); }

	int ModelBase::FindMaterialSlotIndex(std::string_view name) const {
		if (name.size() > 4 && name.substr(0, 4) == "kMat") {
			name.remove_prefix(4);
		}
		for (size_t i = 0; i < m_materialSlots.size(); ++i) {
			if (m_materialSlots[i].name == name) return static_cast<int>(i);
		}
		return -1;
	}

	void ModelBase::SetMaterialSlotParam(
		size_t slotIndex, const MaterialParam& param, bool markUserModified)
	{
		if (slotIndex >= m_materialSlots.size()) return;

		auto& slot = m_materialSlots[slotIndex];
		slot.param = param;
		if (markUserModified) {
			slot.userModified = true;
		}

		// 同じマテリアルを使用しているすべてのメッシュへ一括反映
		for (size_t meshIdx : slot.meshIndices) {
			if (meshIdx < m_materialParams.size()) {
				m_materialParams[meshIdx] = param;
			}
		}
	}

	void ModelBase::ResetMaterialSlot(size_t slotIndex) {
		if (slotIndex >= m_materialSlots.size()) return;

		auto& slot = m_materialSlots[slotIndex];
		slot.userModified = false;
		SetMaterialSlotParam(slotIndex, slot.defaultParam, false);
	}

	void ModelBase::ResetAllMaterialSlots() {
		for (size_t i = 0; i < m_materialSlots.size(); ++i) {
			ResetMaterialSlot(i);
		}
	}

	const std::string& ModelBase::GetName() const { return m_name; }
	size_t ModelBase::GetMaterialSlotCount() const { return m_materialSlots.size(); }
	const MaterialSlot& ModelBase::GetMaterialSlot(size_t slotIndex) const {
		static const MaterialSlot kDummy{};
		return slotIndex < m_materialSlots.size()
			? m_materialSlots[slotIndex]
			: kDummy;
	}
	

#pragma endregion

#pragma region アニメーション制御
	void ModelBase::SetAnimPaused(bool paused){
		// 非ループで終端に達している状態で再生を押したら先頭から再生し直す
		if(!paused && !m_loopAnim && m_animTime >= m_animation.Duration){
			m_animTime = 0.0f;
			m_animPoseDirty = true;
			OnAnimationReset();
		}
		m_animPaused = paused;
	}

	void ModelBase::SetAnimLoop(bool loop) { m_loopAnim = loop; }

	void ModelBase::SetAnimSpeed(float speed) { m_animSpeed = (std::max)(speed, 0.0f); }

	void ModelBase::SetAnimTimeSec(float timeSec){
		if (!HasAnimation()) return;
		const float ticks = std::clamp(timeSec * m_animation.TicksPerSecond, 0.0f, m_animation.Duration);
		if(ticks != m_animTime){
			m_animTime = ticks;
			m_animPoseDirty = true;
			OnAnimationReset();
		}
	}
	void ModelBase::ResetAnimation(){
		m_animTime = 0.0f;
		m_animPoseDirty = true;
		OnAnimationReset();
	}

	bool ModelBase::IsAnimPaused() const { return m_animPaused; }

	bool ModelBase::IsAnimLoop() const { return m_loopAnim; }

	float ModelBase::GetAnimSpeed() const { return m_animSpeed; }

	float ModelBase::GetAnimTimeSec() const{
		return (m_animation.TicksPerSecond > 0.0f)
			? (m_animTime / m_animation.TicksPerSecond)
			: 0.0f;
	}
	
	float ModelBase::GetAnimDurationSec() const{
		return (m_animation.TicksPerSecond > 0.0f)
			? (m_animation.Duration / m_animation.TicksPerSecond)
			: 0.0f;
	}

#pragma endregion

	// 拡張子を置き換える処理
	std::wstring ModelBase::ReplaceExtension(const std::wstring& origin, const char* ext) {
		fs::path p = origin.c_str();
		return p.replace_extension(ext).c_str();
	}

	std::vector<Mesh>& ModelBase::GetMeshes() { return m_meshes; }

	std::vector<VertexBuffer*>& ModelBase::GetVertexBuffers() { return m_vertexBuffers; }

	std::vector<IndexBuffer*>& ModelBase::GetIndexBuffers() { return m_indexBuffers; }

	std::vector<DescriptorHandle*>& ModelBase::GetMaterialHandles() { return m_materialHandles; }

	std::vector<MaterialParam>& ModelBase::GetMaterialParams() { return m_materialParams; }

	std::vector<ShaderType>& ModelBase::GetShaderTypes() { return m_shaderTypes; }

	const Skeleton& ModelBase::GetSkeleton() const { return m_skeleton; }

	const std::string& ModelBase::GetAnimationName() const { return m_animation.Name; }

	bool ModelBase::HasSkeleton() const { return !m_skeleton.Bones.empty(); }

	bool ModelBase::HasAnimation() const { return m_hasAnim && m_animation.Duration > 0.0f; }

}