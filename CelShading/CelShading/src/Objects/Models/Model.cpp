#include "Core/Engine.h"
#include "Core/App.h"
#include "Objects/Models/Model.h"
#include "Objects/AssimpLoader.h"
#include "Graphics/Texture2D.h"

#include <filesystem>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>

namespace fs = std::filesystem;

namespace
{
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
}

namespace Objects {

	Model::Model(const wchar_t* filePath, bool inverseU, bool inverseV, bool loadBones)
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

		if (loadBones) {
			UpdateSkinning();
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
	}

	Model::~Model()
	{
		for (auto* vb : m_vertexBuffers)
		{
			delete vb;
		}

		m_vertexBuffers.clear();

		for (auto* ib : m_indexBuffers)
		{
			delete ib;
		}
		m_indexBuffers.clear();

		m_textures.clear();
	}

#pragma region 読み込み

	void Model::LoadMaterial(DescriptorHeap* descriptorHeap) {
		m_materialHandles.clear();
		for (size_t i = 0; i < m_meshes.size(); i++) {
			auto texPath = ReplaceExtension(m_meshes[i].DiffuseMap, "tga");
			auto mainTex = Texture2D::Get(texPath);

			if (!mainTex) {
				DebugLog("テクスチャ読み込み失敗: mesh[%zu] path=%ls\n", i, texPath.c_str());
				continue;
			}

			auto handle = descriptorHeap->Register(mainTex);
			m_materialHandles.push_back(handle);
		}
	}

	// DXR 用: シェーダービジブルなヒープに直接 SRV を書き込む
	void Model::LoadMaterial(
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

	bool Model::LoadAnimation(const wchar_t* filePath)
	{
		AssimpLoader loader;
		if (!loader.LoadAnimation(filePath, m_animation))
		{
			return false;
		}

		m_animTime = 0.0f;
		m_hasAnim = true;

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

	void Model::CreateTLAS(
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
	bool Model::CreateVertexBuffer() {
		m_vertexBuffers.reserve(m_meshes.size());
		for (size_t i = 0; i < m_meshes.size(); i++) {
			auto size = sizeof(Vertex) * m_meshes[i].Vertices.size();
			auto stride = sizeof(Vertex);
			auto vertices = m_meshes[i].Vertices.data();
			auto pVB = new VertexBuffer(size, stride, vertices);

			if (!pVB->IsValid()) return false;

			m_vertexBuffers.push_back(pVB);
		}

		return true;
	}

	bool Model::CreateIndexBuffer() {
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

#pragma endregion

#pragma region 更新処理

	void Model::UpdateSkinning() {
		if (m_skeleton.Bones.empty() || m_skeleton.Nodes.empty()) return;

		// 1．ノード階層を親→子の順にたどり、各ノードのグローバル行列を求める
		const size_t nodeCount = m_skeleton.Nodes.size();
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

			if (node.ParentIndex >= 0) {
				globalTransforms[i] = local * globalTransforms[node.ParentIndex];
			}
			else {
				globalTransforms[i] = local;
			}
		}

		// 2．各ボーンの最終スキニング行列(Offset * Global)を算出
		const size_t boneCount = m_skeleton.Bones.size();
		std::vector<XMMATRIX> boneMatrices(boneCount, XMMatrixIdentity());
		m_boneMatrices.resize(boneCount);

		for (size_t i = 0; i < nodeCount; ++i) {
			const int boneIdx = m_skeleton.Nodes[i].BoneIndex;
			if (boneIdx >= 0 && static_cast<size_t>(boneIdx) < boneCount) {
				XMMATRIX offset = XMLoadFloat4x4(&m_skeleton.Bones[boneIdx].OffsetMatrix);
				boneMatrices[boneIdx] = offset * globalTransforms[i];
				XMStoreFloat4x4(&m_boneMatrices[boneIdx], boneMatrices[boneIdx]);
			}
		}

		// 3．メッシュごとに頂点をスキニングして頂点バッファへ反映
		if (m_skinnedVertices.size() != m_meshes.size()) {
			m_skinnedVertices.resize(m_meshes.size());
		}

		for (size_t m = 0; m < m_meshes.size(); ++m) {
			const auto& mesh = m_meshes[m];
			auto& dstVerts = m_skinnedVertices[m];
			dstVerts.resize(mesh.Vertices.size());

			// ボーンウェイトを持たないメッシュはそのままコピー
			if (mesh.SkinData.size() != mesh.Vertices.size()) {
				dstVerts = mesh.Vertices;
				continue;
			}

			for (size_t v = 0; v < mesh.Vertices.size();++v) {
				const Vertex& src = mesh.Vertices[v];
				const VertexSkinData& skin = mesh.SkinData[v];

				// 最大4本のボーン行列をウェイトで線形合成する
				XMMATRIX skinMat = {};
				float weightSum = 0.0f;
				for (int k = 0; k < kMaxBonesPerVertex; ++k) {
					const float w = skin.BoneWeights[k];
					if (w > 0.0f && skin.BoneIndices[k] < boneCount) {
						skinMat += boneMatrices[skin.BoneIndices[k]] * w;
						weightSum += w;
					}
				}

				Vertex dst = src;
				if (weightSum > 0.0f) {
					// Position: 平行移動を含めて変形
					XMVECTOR pos = XMVector3TransformCoord(XMLoadFloat3(&src.Position), skinMat);
					XMStoreFloat3(&dst.Position, pos);

					// Normal/Tangent: 回転向き成分のみ変換して正規化
					XMVECTOR nrm = XMVector3Normalize(XMVector3TransformNormal(XMLoadFloat3(&src.Normal), skinMat));
					XMStoreFloat3(&dst.Normal, nrm);

					XMVECTOR tan = XMVector3Normalize(XMVector3TransformNormal(XMLoadFloat3(&src.Tangent), skinMat));
					XMStoreFloat3(&dst.Tangent, tan);
				}
				dstVerts[v] = dst;
			}

			// 4．GPUの頂点バッファを更新
			m_vertexBuffers[m]->Update(dstVerts.data(), sizeof(Vertex) * dstVerts.size());
		}
	}

	bool Model::UpdateAnimation(float deltaTime){
		if (!m_hasAnim || m_animation.Duration <= 0.0f) return false;

		const float prevTime = m_animTime;
		m_animTime += deltaTime * m_animation.TicksPerSecond;
		if(m_loopAnim){
			m_animTime = std::fmod(m_animTime, m_animation.Duration);
		}
		else if (m_animTime > m_animation.Duration){
			m_animTime = m_animation.Duration;
		}

		if (m_animTime == prevTime) return false;

		UpdateSkinning();
		return true;
	}

#pragma endregion

	// 拡張子を置き換える処理
	std::wstring Model::ReplaceExtension(const std::wstring& origin, const char* ext) {
		fs::path p = origin.c_str();
		return p.replace_extension(ext).c_str();
	}

	std::vector<Mesh>& Model::GetMeshes() { return m_meshes; }

	std::vector<VertexBuffer*>& Model::GetVertexBuffers() { return m_vertexBuffers; }

	std::vector<IndexBuffer*>& Model::GetIndexBuffers() { return m_indexBuffers; }

	std::vector<DescriptorHandle*>& Model::GetMaterialHandles() { return m_materialHandles; }

	std::vector<MaterialParam>& Model::GetMaterialParams() { return m_materialParams; }

	std::vector<ShaderType>& Model::GetShaderTypes() { return m_shaderTypes; }

	const Skeleton& Model::GetSkeleton() const { return m_skeleton; }

	bool Model::HasSkeleton() const { return !m_skeleton.Bones.empty(); }

}