#include "Objects/AssimpLoader.h"
#include "Graphics/SharedStruct.h"
#include "Objects/Models/Skeleton.h"
#include "Core/App.h"
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>
#include <d3dx12.h>
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <cwctype>

#include <assimp/config.h>

namespace fs = std::filesystem;

namespace {
	using namespace DirectX;

	// aiMatrix4x4 → DirectXMath用XMFLOAT4x4(転地して変換)
	XMFLOAT4X4 ConvertMatrix(const aiMatrix4x4& m) {
		return XMFLOAT4X4(
			m.a1, m.b1, m.c1, m.d1,
			m.a2, m.b2, m.c2, m.d2,
			m.a3, m.b3, m.c3, m.d3,
			m.a4, m.b4, m.c4, m.d4
		);
	};

	// 1頂点に最大4本までボーン影響を書き込む
	void AddBoneWeight(VertexSkinData& skin, uint32_t boneIndex, float weight) {
		for (int i = 0; i < kMaxBonesPerVertex; i++) {
			if (skin.BoneWeights[i] == 0.0f) {
				skin.BoneIndices[i] = boneIndex;
				skin.BoneWeights[i] = weight;
				return;
			}
		}
	}

	// 最初にメッシュを持つaiNodeのグローバル変換行列を取得する
	// （PreTransformVerticesが頂点へ適用するZ-up→Y-up変換と同一）
	bool FindMeshNodeTransform(
		const aiNode* node,
		const XMMATRIX& parentGlobal,
		XMMATRIX& outTransform)
	{
		XMFLOAT4X4 localF = ConvertMatrix(node->mTransformation);
		XMMATRIX global = XMLoadFloat4x4(&localF) * parentGlobal;

		if(node->mNumMeshes > 0){
			outTransform = global;
			return true;
		}

		for(unsigned int c= 0; c<node->mNumChildren; ++c){
			if(FindMeshNodeTransform(node->mChildren[c], global, outTransform)) return true;
		}

		return false;
	}

	// OffsetMatrix(正確なバインドポーズ)から各ノードの初期LocalTransformを再構築する
	void FixBindPoseLocalTransforms(Skeleton& skeleton, const XMMATRIX& meshToWorld){
		const size_t nodeCount = skeleton.Nodes.size();
		if (nodeCount == 0 || skeleton.Bones.empty()) return;

		// 1．全ノードの正しいバインド時グローバル行列を求める
		std::vector<XMMATRIX> correctGlobal(nodeCount);
		for(size_t i = 0; i<nodeCount; ++i){
			const auto& node = skeleton.Nodes[i];
			if(node.BoneIndex >= 0 && static_cast<size_t>(node.BoneIndex)<skeleton.Bones.size()){
				XMMATRIX offset = XMLoadFloat4x4(&skeleton.Bones[node.BoneIndex].OffsetMatrix);
				XMVECTOR det;
				XMMATRIX invOffset = XMMatrixInverse(&det, offset);
				correctGlobal[i] = invOffset * meshToWorld;
			}
			else {
				// ボーンに対応しない中間ノードは元のローカル変換を累積
				XMMATRIX local = XMLoadFloat4x4(&node.LocalTransform);
				if(node.ParentIndex >= 0){
					correctGlobal[i] = local * correctGlobal[node.ParentIndex];
				}
				else{
					correctGlobal[i] = local;
				}
			}
		}

		// 2．正しいグローバル行列から各ノードのLocalTransformを逆算して上書きする
		for(size_t i = 0; i<nodeCount; ++i){
			auto& node = skeleton.Nodes[i];
			XMMATRIX newLocal = correctGlobal[i];
			if(node.ParentIndex >= 0){
				XMVECTOR det;
				XMMATRIX invParent = XMMatrixInverse(&det, correctGlobal[node.ParentIndex]);
				if(fabsf(XMVectorGetX(det))>1e-8f){
					newLocal = correctGlobal[i] * invParent;
				}
			}
			XMStoreFloat4x4(&node.LocalTransform, newLocal);
		}
	}
}

std::wstring GetDirectoryPath(const std::wstring& origin) {
	fs::path p = origin.c_str();
	return p.remove_filename().c_str();
}

std::string ToUTF8(const std::wstring& value) {
	auto length = WideCharToMultiByte(CP_UTF8, 0U, value.data(), -1, nullptr, 0, nullptr, nullptr);
	auto buffer = new char[length];

	WideCharToMultiByte(CP_UTF8, 0U, value.data(), -1, buffer, length, nullptr, nullptr);

	std::string result(buffer);
	delete[] buffer;
	buffer = nullptr;

	return result;
}

// std::string(マルチバイト文字列)からstd::wstring(ワイド文字列)を得る
std::wstring ToWideString(const std::string& str) {
	auto num1 = MultiByteToWideChar(CP_ACP, MB_PRECOMPOSED | MB_ERR_INVALID_CHARS, str.c_str(), -1, nullptr, 0);

	std::wstring wstr;
	wstr.resize(num1);

	auto num2 = MultiByteToWideChar(CP_ACP, MB_PRECOMPOSED | MB_ERR_INVALID_CHARS, str.c_str(), -1, &wstr[0], num1);

	assert(num1 == num2);
	return wstr;
}

bool AssimpLoader::Load(ImportSettings settings) {
	if (settings.filename == nullptr) return false;

	auto& meshes = settings.meshes;
	auto inverseU = settings.inverseU;
	auto inverseV = settings.inverseV;

	Assimp::Importer importer;
	int flag = 0;
	flag |= aiProcess_Triangulate;
	flag |= aiProcess_CalcTangentSpace;
	flag |= aiProcess_GenSmoothNormals;
	flag |= aiProcess_GenUVCoords;
	flag |= aiProcess_RemoveRedundantMaterials;

	if (settings.skeleton != nullptr) {
		// ボーン読み込み時: PreTransformVerticesは付けない
		flag |= aiProcess_LimitBoneWeights;
	}
	else {
		// 静的モデル時: 頂点へ初期返還を焼きこむ
		flag |= aiProcess_PreTransformVertices;
		flag |= aiProcess_OptimizeMeshes;
	}

	importer.SetPropertyBool(AI_CONFIG_IMPORT_FBX_PRESERVE_PIVOTS, false);

	std::wstring ext = fs::path(settings.filename).extension().wstring();
	std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);

	const aiScene* scene = nullptr;
	std::vector<uint8_t> fileBytes; // Importerが参照するためスコープを維持

	if (ext == L".vrm" || ext == L".glb") {
		std::ifstream ifs(settings.filename, std::ios::binary | std::ios::ate);
		if (!ifs) {
			DebugLog("VRMファイルが開けません: %ls\n", settings.filename);
			return false;
		}
		fileBytes.resize(static_cast<size_t>(ifs.tellg()));
		ifs.seekg(0, std::ios::beg);
		ifs.read(reinterpret_cast<char*>(fileBytes.data()), fileBytes.size());

		// 拡張子ヒントに"glb"を指定することでglTF2ローダーを強制使用
		scene = importer.ReadFileFromMemory(fileBytes.data(), fileBytes.size(), flag, "glb");
	}
	else {
		auto path = ToUTF8(settings.filename);
		scene = importer.ReadFile(path.c_str(), flag);
	}


	if (scene == nullptr) {
		// もし読み込みエラーが出たら表示する
		DebugLog("%s\n", importer.GetErrorString());
		return false;
	}

	// スケルトン初期化
	if (settings.skeleton != nullptr) {
		settings.skeleton->Bones.clear();
		settings.skeleton->BoneNameToIndex.clear();
		settings.skeleton->Nodes.clear();

		// ルート変換の逆行列を保存(アニメーション計算時に使用)
		DirectX::XMFLOAT4X4 rootMat = ConvertMatrix(scene->mRootNode->mTransformation);
		DirectX::XMMATRIX invRoot = DirectX::XMMatrixInverse(nullptr, DirectX::XMLoadFloat4x4(&rootMat));
		DirectX::XMStoreFloat4x4(&settings.skeleton->GlobalInverseTransform, invRoot);

	}

	// メッシュ・ボーン・テクスチャ読み込み
	meshes.clear();
	meshes.resize(scene->mNumMeshes);
	for (size_t i = 0;i < meshes.size(); ++i) {
		const auto pMesh = scene->mMeshes[i];
		LoadMesh(meshes[i], pMesh, inverseU, inverseV, settings.skeleton);

		if (pMesh->mMaterialIndex < scene->mNumMaterials) {
			const auto pMaterial = scene->mMaterials[pMesh->mMaterialIndex];
			LoadTexture(settings.filename, meshes[i], scene, pMaterial);
		}
		else {
			meshes[i].DiffuseMap.clear();
		}
	}

	if (settings.skeleton != nullptr && scene->mRootNode != nullptr) {
		LoadNodeHierarchy(scene->mRootNode, -1, *settings.skeleton);

		DirectX::XMMATRIX meshToWorldId = DirectX::XMMatrixIdentity();
		if(FindMeshNodeTransform(scene->mRootNode, DirectX::XMMatrixIdentity(), meshToWorldId)){
			FixBindPoseLocalTransforms(*settings.skeleton, meshToWorldId);
		}
	}

	return true;
}

bool AssimpLoader::LoadAnimation(const std::wstring& filePath, AnimationClip& outClip){
	Assimp::Importer importer;

	// ※ 重要：モデル本体（AssimpLoader::Load）と同じ左手座標系変換フラグを必ず揃える
	//    モデル読み込みで aiProcess_ConvertToLeftHanded を使っているならここにも付ける
	importer.SetPropertyBool(AI_CONFIG_IMPORT_FBX_PRESERVE_PIVOTS, false);
	unsigned int flags = 0;

	std::string path = ToUTF8(filePath);
	const aiScene* scene = importer.ReadFile(path, flags);

	// ※ 注意：モーション専用 FBX（メッシュなし）は AI_SCENE_FLAGS_INCOMPLETE が立つため
	//    フラグではなく scene != nullptr と mNumAnimations > 0 で判定する
	if (!scene || scene->mNumAnimations == 0) {
		DebugLog("アニメーション読み込み失敗: %ls (%s)\n",
			filePath.c_str(),
			scene ? "mNumAnimations == 0" : importer.GetErrorString());
		return false;
	}

	const aiAnimation* anim = scene->mAnimations[0];
	outClip.Name = anim->mName.C_Str();
	outClip.Duration = static_cast<float>(anim->mDuration);
	outClip.TicksPerSecond = (anim->mTicksPerSecond > 0.0)
		? static_cast<float>(anim->mTicksPerSecond)
		: 30.0f;
	outClip.Channels.clear();

	for(unsigned int i = 0; i<anim->mNumChannels; ++i){
		const aiNodeAnim* ch = anim->mChannels[i];
		NodeAnimation nodeAnim;
		nodeAnim.NodeName = ch->mNodeName.C_Str();

		nodeAnim.Positions.reserve(ch->mNumPositionKeys);
		for(unsigned int k = 0; k<ch->mNumPositionKeys; ++k){
			const auto& key = ch->mPositionKeys[k];
			nodeAnim.Positions.push_back({
				static_cast<float>(key.mTime),
				{ key.mValue.x, key.mValue.y, key.mValue.z }
			});
		}

		nodeAnim.Rotations.reserve(ch->mNumRotationKeys);
		for(unsigned int k = 0; k<ch->mNumRotationKeys; ++k){
			const auto& key = ch->mRotationKeys[k];
			// ※ Assimpは(w, x, y, z)、DirectXMathは(x, y, z, w)の順
			nodeAnim.Rotations.push_back({
				static_cast<float>(key.mTime),
				{ key.mValue.x, key.mValue.y, key.mValue.z, key.mValue.w }
			});
		}

		nodeAnim.Scales.reserve(ch->mNumScalingKeys);
		for (unsigned int k = 0; k < ch->mNumScalingKeys; ++k){
			const auto& key = ch->mScalingKeys[k];
			nodeAnim.Scales.push_back({
				static_cast<float>(key.mTime),
				{ key.mValue.x, key.mValue.y, key.mValue.z }
				});
		}

		outClip.Channels[nodeAnim.NodeName] = std::move(nodeAnim);
	}

#ifdef _DEBUG
	DebugLog("Animation loaded: %s (duration=%.2f, tps=%.2f, channels=%zu)\n",
		outClip.Name.c_str(), outClip.Duration, outClip.TicksPerSecond, outClip.Channels.size());
#endif
	return true;
}

void AssimpLoader::LoadMesh(Mesh& dst, const aiMesh* src, bool inverseU, bool inverseV, Skeleton* skeleton) {
	aiVector3D zero3D(0.0f, 0.0f, 0.0f);
	aiColor4D zeroColor(0.0f, 0.0f, 0.0f, 0.0f);

	dst.Name = src->mName.C_Str();
	dst.Vertices.resize(src->mNumVertices);

	for (auto i = 0u; i < src->mNumVertices; ++i) {
		auto position = &(src->mVertices[i]);
		auto normal = &(src->mNormals[i]);
		auto uv = (src->HasTextureCoords(0)) ? &(src->mTextureCoords[0][i]) : &zero3D;
		auto tangent = (src->HasTangentsAndBitangents()) ? &(src->mTangents[i]) : &zero3D;
		auto color = (src->HasVertexColors(0)) ? &(src->mColors[0][i]) : &zeroColor;

		// 反転オプションがあったらUVを反転させる
		if (inverseU) uv->x = 1 - uv->x;
		if (inverseV) uv->y = 1 - uv->y;

		Vertex vertex = {};
		vertex.Position = DirectX::XMFLOAT3(position->x, position->y, position->z);
		vertex.Normal = DirectX::XMFLOAT3(normal->x, normal->y, normal->z);
		vertex.UV = DirectX::XMFLOAT2(uv->x, uv->y);
		vertex.Tangent = DirectX::XMFLOAT3(tangent->x, tangent->y, tangent->z);
		vertex.Color = DirectX::XMFLOAT4(color->r, color->g, color->b, color->a);

		dst.Vertices[i] = vertex;
	}

	dst.Indices.resize(src->mNumFaces * 3);

	for (auto i = 0u;i < src->mNumFaces;++i) {
		const auto& face = src->mFaces[i];

		dst.Indices[i * 3 + 0] = face.mIndices[0];
		dst.Indices[i * 3 + 1] = face.mIndices[1];
		dst.Indices[i * 3 + 2] = face.mIndices[2];
	}

	if (skeleton != nullptr && src->HasBones()) {
		LoadBones(dst, src, *skeleton);
	}
}

void AssimpLoader::LoadBones(Mesh& dst, const aiMesh* src, Skeleton& skeleton) {
	dst.SkinData.assign(src->mNumVertices, VertexSkinData{});

	for (unsigned int b = 0; b < src->mNumBones; ++b) {
		const aiBone* pBone = src->mBones[b];
		std::string boneName = pBone->mName.C_Str();

		// 複数メッシュで同じボーン名を共有するため辞書で通し番号を管理
		int boneIndex = 0;
		auto it = skeleton.BoneNameToIndex.find(boneName);
		if (it == skeleton.BoneNameToIndex.end()) {
			boneIndex = static_cast<int>(skeleton.Bones.size());
			skeleton.BoneNameToIndex[boneName] = boneIndex;

			BoneInfo info = {};
			info.Name = boneName;
			info.OffsetMatrix = ConvertMatrix(pBone->mOffsetMatrix);
			skeleton.Bones.push_back(info);
		}
		else {
			boneIndex = it->second;
		}

		// このボーンが影響を与える頂点へインデックスとウェイトを登録
		for (unsigned int w = 0; w < pBone->mNumWeights; ++w) {
			const aiVertexWeight& vw = pBone->mWeights[w];
			if (vw.mVertexId < dst.SkinData.size() && vw.mWeight > 0.0f) {
				AddBoneWeight(dst.SkinData[vw.mVertexId], static_cast<uint32_t>(boneIndex), vw.mWeight);
			}
		}
	}

	// 全ボーンの登録が終わった後に1回だけ正規化する
	for (auto& skin : dst.SkinData) {
		float sum = skin.BoneWeights[0] + skin.BoneWeights[1] + skin.BoneWeights[2] + skin.BoneWeights[3];
		if (sum > 0.0f) {
			for (int i = 0; i < kMaxBonesPerVertex; ++i) {
				skin.BoneWeights[i] /= sum;
			}
		}
	}

}

void AssimpLoader::LoadNodeHierarchy(const aiNode* node, int parentIndex, Skeleton& skeleton) {
	SkeletonNode dstNode = {};
	dstNode.Name = node->mName.C_Str();
	dstNode.ParentIndex = parentIndex;
	dstNode.LocalTransform = ConvertMatrix(node->mTransformation);

	// このノードがボーンに対していればボーン番号を紐づける
	auto it = skeleton.BoneNameToIndex.find(dstNode.Name);
	if (it != skeleton.BoneNameToIndex.end()) {
		dstNode.BoneIndex = it->second;
	}

	int myIndex = static_cast<int>(skeleton.Nodes.size());
	skeleton.Nodes.push_back(dstNode);

	for (unsigned int c = 0; c < node->mNumChildren; ++c) {
		LoadNodeHierarchy(node->mChildren[c], myIndex, skeleton);
	}
}

void AssimpLoader::LoadTexture(
	const wchar_t* filename,
	Mesh& dst,
	const aiScene* scene,
	const aiMaterial* src)
{
	dst.DiffuseMap.clear();
	dst.EmbeddedDiffuse = {};
	if (src == nullptr) return;

	// マテリアル名を保存
	dst.MaterialName = src->GetName().C_Str();

	aiString path;
	// glTF2 / VRMはBASE_COLORに入るケースが多いため優先チェックし、なければDIFFUSEをみる
	bool hasTex = (src->GetTexture(aiTextureType_BASE_COLOR, 0, &path) == AI_SUCCESS)
		|| (src->GetTexture(aiTextureType_DIFFUSE, 0, &path) == AI_SUCCESS);

	if (!hasTex) return;

	// 埋め込みテクスチャ判定("*0"などの形式をAssimpが解決する)
	if (const aiTexture* embedded = scene->GetEmbeddedTexture(path.C_Str())) {
		dst.EmbeddedDiffuse.Key = path.C_Str();
		if (embedded->mHeight == 0) {
			// 圧縮画像(PNG/JPEG)のバイト列。mWidthにバイトサイズが入っている
			const auto* bytes = reinterpret_cast<const uint8_t*>(embedded->pcData);
			dst.EmbeddedDiffuse.Data.assign(bytes, bytes + embedded->mWidth);
		}
		else {
			// 非圧縮BGRA
			dst.EmbeddedDiffuse.Width = embedded->mWidth;
			dst.EmbeddedDiffuse.Height = embedded->mHeight;
			const size_t byteSize = static_cast<size_t>(embedded->mWidth) * embedded->mHeight * 4;
			const auto* bytes = reinterpret_cast<const uint8_t*>(embedded->pcData);
			dst.EmbeddedDiffuse.Data.assign(bytes, bytes + byteSize);
		}
		return;
	}

	// 外部ファイル参照
	auto dir = GetDirectoryPath(filename);
	dst.DiffuseMap = dir + ToWideString(std::string(path.C_Str()));
}
