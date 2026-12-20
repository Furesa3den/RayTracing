#ifndef NOMINMAX
#define NOMINMAX // Windows.h の min/max マクロが nlohmann/json と衝突するのを防ぐ
#endif
#include <nlohmann/json.hpp>

#include "Objects/Models/VRMAnimationLoader.h"
#include "Objects/Models/Skeleton.h"
#include "Core/App.h"

#include <assimp/Importer.hpp>
#include <assimp/scene.h>

#include <DirectXMath.h>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <initializer_list>
#include <unordered_map>
#include <vector>

using json = nlohmann::json;
using namespace DirectX;

namespace
{
	// キーを順にたどる。途中でキーがない・オブジェクトでない場合は nullptr
	// (const json の operator[] はキーがないと未定義動作になるため使わない)
	const json* FindPath(const json& root, std::initializer_list<const char*> keys)
	{
		const json* cur = &root;
		for (const char* key : keys) {
			if (!cur->is_object()) return nullptr;
			auto it = cur->find(key);
			if (it == cur->end()) return nullptr;
			cur = &(*it);
		}
		return cur;
	}

	int NodeIndexOf(const json& info, const char* key = "node")
	{
		if (!info.is_object()) return -1;
		auto it = info.find(key);
		return (it != info.end() && it->is_number_integer()) ? it->get<int>() : -1;
	}

	// ノードの初期姿勢(グローバル行列と親のグローバル行列)
	struct RestPose
	{
		XMMATRIX Global;
		XMMATRIX ParentGlobal;
	};

	bool ReadFileBytes(const std::wstring& path, std::vector<uint8_t>& out)
	{
		std::ifstream ifs(path, std::ios::binary | std::ios::ate);
		if (!ifs) return false;
		out.resize(static_cast<size_t>(ifs.tellg()));
		ifs.seekg(0, std::ios::beg);
		ifs.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
		return static_cast<bool>(ifs);
	}

	// glb の先頭チャンク(JSON)を取り出してパースする
	// ヘッダ: magic(4) version(4) length(4) / チャンク: length(4) type(4) data
	bool ParseGlbJson(const std::vector<uint8_t>& bytes, json& out)
	{
		constexpr uint32_t kMagicGlTF = 0x46546C67; // "glTF"
		constexpr uint32_t kChunkJSON = 0x4E4F534A; // "JSON"
		if (bytes.size() < 20) return false;

		uint32_t magic = 0, chunkLength = 0, chunkType = 0;
		std::memcpy(&magic, bytes.data() + 0, 4);
		std::memcpy(&chunkLength, bytes.data() + 12, 4);
		std::memcpy(&chunkType, bytes.data() + 16, 4);
		if (magic != kMagicGlTF || chunkType != kChunkJSON) return false;
		if (static_cast<size_t>(chunkLength) > bytes.size() - 20) return false;

		const auto* begin = bytes.data() + 20;
		out = json::parse(begin, begin + chunkLength, nullptr, false);
		return !out.is_discarded();
	}

	std::string NodeName(const json& gltf, int nodeIndex)
	{
		const json* nodes = FindPath(gltf, { "nodes" });
		if (!nodes || !nodes->is_array()) return {};
		if (nodeIndex < 0 || static_cast<size_t>(nodeIndex) >= nodes->size()) return {};
		const json& node = (*nodes)[static_cast<size_t>(nodeIndex)];
		if (!node.is_object()) return {};
		auto it = node.find("name");
		return (it != node.end() && it->is_string()) ? it->get<std::string>() : std::string();
	}

	// VRM 0.x の親指のボーン名を VRM 1.0 の名前へそろえる
	std::string ToVRM1BoneName(const std::string& vrm0Name)
	{
		static const std::unordered_map<std::string, std::string> kThumb = {
			{ "leftThumbProximal", "leftThumbMetacarpal" },
			{ "leftThumbIntermediate", "leftThumbProximal" },
			{ "rightThumbProximal", "rightThumbMetacarpal" },
			{ "rightThumbIntermediate", "rightThumbProximal" },
		};
		auto it = kThumb.find(vrm0Name);
		return (it != kThumb.end()) ? it->second : vrm0Name;
	}

	// モデル側: ヒューマノイドボーン名(VRM 1.0 名) → ノード名
	bool ReadModelHumanoid(
		const json& gltf,
		std::unordered_map<std::string, std::string>& outBoneToNode,
		bool& outIsVRM0)
	{
		outBoneToNode.clear();

		// VRM 1.0: extensions.VRMC_vrm.humanoid.humanBones = { "hips": { "node": 3 }, ... }
		if (const json* bones = FindPath(gltf, { "extensions", "VRMC_vrm", "humanoid", "humanBones" })) {
			if (!bones->is_object()) return false;
			for (const auto& [bone, info] : bones->items()) {
				const std::string name = NodeName(gltf, NodeIndexOf(info));
				if (!name.empty()) outBoneToNode[bone] = name;
			}
			outIsVRM0 = false;
			return !outBoneToNode.empty();
		}

		// VRM 0.x: extensions.VRM.humanoid.humanBones = [ { "bone": "hips", "node": 3 }, ... ]
		if (const json* bones = FindPath(gltf, { "extensions", "VRM", "humanoid", "humanBones" })) {
			if (!bones->is_array()) return false;
			for (const auto& info : *bones) {
				if (!info.is_object()) continue;
				auto b = info.find("bone");
				if (b == info.end() || !b->is_string()) continue;
				const std::string name = NodeName(gltf, NodeIndexOf(info));
				if (!name.empty()) outBoneToNode[ToVRM1BoneName(b->get<std::string>())] = name;
			}
			outIsVRM0 = true;
			return !outBoneToNode.empty();
		}

		return false;
	}

	// VRMA 側: ノード名 → ヒューマノイドボーン名
	bool ReadVRMAHumanoid(
		const json& gltf,
		std::unordered_map<std::string, std::string>& outNodeToBone)
	{
		outNodeToBone.clear();
		const json* bones = FindPath(gltf, { "extensions", "VRMC_vrm_animation", "humanoid", "humanBones" });
		if (!bones || !bones->is_object()) return false;
		for (const auto& [bone, info] : bones->items()) {
			const std::string name = NodeName(gltf, NodeIndexOf(info));
			if (!name.empty()) outNodeToBone[name] = bone;
		}
		return !outNodeToBone.empty();
	}

	// aiMatrix4x4 → 行ベクトル形式の XMMATRIX(AssimpLoader と同じく転置する)
	XMMATRIX ToXMMatrix(const aiMatrix4x4& m)
	{
		XMFLOAT4X4 f(
			m.a1, m.b1, m.c1, m.d1,
			m.a2, m.b2, m.c2, m.d2,
			m.a3, m.b3, m.c3, m.d3,
			m.a4, m.b4, m.c4, m.d4);
		return XMLoadFloat4x4(&f);
	}

	void CollectRestPoses(
		const aiNode* node,
		const XMMATRIX& parentGlobal,
		std::unordered_map<std::string, RestPose>& out)
	{
		const XMMATRIX global = ToXMMatrix(node->mTransformation) * parentGlobal;
		out.try_emplace(node->mName.C_Str(), RestPose{ global, parentGlobal });
		for (unsigned int c = 0; c < node->mNumChildren; ++c) {
			CollectRestPoses(node->mChildren[c], global, out);
		}
	}

	// モデルのスケルトンから初期姿勢を求める(Nodes は親→子の順に並んでいる)
	void CollectRestPoses(const Skeleton& skeleton, std::unordered_map<std::string, RestPose>& out)
	{
		std::vector<XMMATRIX> globals(skeleton.Nodes.size());
		for (size_t i = 0; i < skeleton.Nodes.size(); ++i) {
			const auto& node = skeleton.Nodes[i];
			const XMMATRIX local = XMLoadFloat4x4(&node.LocalTransform);
			const XMMATRIX parent = (node.ParentIndex >= 0) ? globals[node.ParentIndex] : XMMatrixIdentity();
			globals[i] = local * parent;
			out.try_emplace(node.Name, RestPose{ globals[i], parent });
		}
	}

	XMVECTOR RotationOf(const XMMATRIX& m)
	{
		XMVECTOR s, r, t;
		if (!XMMatrixDecompose(&s, &r, &t, m)) return XMQuaternionIdentity();
		return XMQuaternionNormalize(r);
	}

	// VRM 0.x は -Z 向き、VRMA(VRM 1.0)は +Z 向きなので Y 軸まわりに 180 度回す
	XMVECTOR FlipQuatY180(FXMVECTOR q)
	{
		return XMVectorMultiply(q, XMVectorSet(-1.0f, 1.0f, -1.0f, 1.0f));
	}

	XMVECTOR FlipPosY180(FXMVECTOR p)
	{
		return XMVectorMultiply(p, XMVectorSet(-1.0f, 1.0f, -1.0f, 1.0f));
	}
}

bool VRMAnimationLoader::Load(
	const std::wstring& vrmaPath,
	const std::wstring& modelPath,
	const Skeleton& skeleton,
	AnimationClip& outClip)
{
	// 1. VRMA とモデルの JSON からヒューマノイドボーンの対応表を作る
	std::vector<uint8_t> vrmaBytes, modelBytes;
	if (!ReadFileBytes(vrmaPath, vrmaBytes)) {
		DebugLog("VRMAファイルが開けません: %ls\n", vrmaPath.c_str());
		return false;
	}
	if (!ReadFileBytes(modelPath, modelBytes)) {
		DebugLog("VRMモデルファイルが開けません: %ls\n", modelPath.c_str());
		return false;
	}

	json vrmaJson, modelJson;
	if (!ParseGlbJson(vrmaBytes, vrmaJson) || !ParseGlbJson(modelBytes, modelJson)) {
		DebugLog("glbのJSONチャンクを読めません\n");
		return false;
	}

	std::unordered_map<std::string, std::string> vrmaNodeToBone;
	if (!ReadVRMAHumanoid(vrmaJson, vrmaNodeToBone)) {
		DebugLog("VRMC_vrm_animation のヒューマノイド情報がありません: %ls\n", vrmaPath.c_str());
		return false;
	}

	std::unordered_map<std::string, std::string> modelBoneToNode;
	bool isVRM0 = false;
	if (!ReadModelHumanoid(modelJson, modelBoneToNode, isVRM0)) {
		DebugLog("モデルにVRMのヒューマノイド情報がありません: %ls\n", modelPath.c_str());
		return false;
	}

	// 2. キーフレームは Assimp の glTF2 ローダーで読む(拡張子 .vrma は認識されないのでヒントを渡す)
	Assimp::Importer importer;
	const aiScene* scene = importer.ReadFileFromMemory(vrmaBytes.data(), vrmaBytes.size(), 0, "glb");
	if (!scene || !scene->mRootNode || scene->mNumAnimations == 0) {
		DebugLog("VRMAのアニメーション読み込み失敗: %ls (%s)\n",
			vrmaPath.c_str(), scene ? "mNumAnimations == 0" : importer.GetErrorString());
		return false;
	}

	// 3. 双方の初期姿勢
	std::unordered_map<std::string, RestPose> vrmaRest, modelRest;
	CollectRestPoses(scene->mRootNode, XMMatrixIdentity(), vrmaRest);
	CollectRestPoses(skeleton, modelRest);

	// hips の高さの比で移動量をスケールする
	float hipsScale = 1.0f;
	{
		std::string vrmaHips;
		for (const auto& [node, bone] : vrmaNodeToBone) {
			if (bone == "hips") { vrmaHips = node; break; }
		}
		auto mh = modelBoneToNode.find("hips");
		auto va = vrmaRest.find(vrmaHips);
		auto mb = (mh != modelBoneToNode.end()) ? modelRest.find(mh->second) : modelRest.end();
		if (va != vrmaRest.end() && mb != modelRest.end()) {
			const float vrmaHeight = XMVectorGetY(va->second.Global.r[3]);
			const float modelHeight = XMVectorGetY(mb->second.Global.r[3]);
			if (vrmaHeight > 1e-4f && modelHeight > 1e-4f) hipsScale = modelHeight / vrmaHeight;
		}
	}

	// 4. チャンネルごとにリターゲットする
	const aiAnimation* anim = scene->mAnimations[0];
	outClip.Name = anim->mName.C_Str();
	outClip.Duration = static_cast<float>(anim->mDuration);
	outClip.TicksPerSecond = (anim->mTicksPerSecond > 0.0) ? static_cast<float>(anim->mTicksPerSecond) : 30.0f;
	outClip.Channels.clear();

	for (unsigned int i = 0; i < anim->mNumChannels; ++i) {
		const aiNodeAnim* ch = anim->mChannels[i];
		const std::string vrmaNode = ch->mNodeName.C_Str();

		auto boneIt = vrmaNodeToBone.find(vrmaNode);
		if (boneIt == vrmaNodeToBone.end()) continue; // ヒューマノイド以外のノード
		const std::string& bone = boneIt->second;

		auto modelNodeIt = modelBoneToNode.find(bone);
		if (modelNodeIt == modelBoneToNode.end()) continue; // モデルにないボーン(upperChest など)
		const std::string& modelNode = modelNodeIt->second;

		auto vr = vrmaRest.find(vrmaNode);
		auto mr = modelRest.find(modelNode);
		if (vr == vrmaRest.end() || mr == modelRest.end()) continue;

		// 回転のリターゲット(ハミルトン積で書くと)
		//   正規化回転     n = Pv * q * Wv^-1
		//   モデルのローカル = Pm^-1 * n * Wm
		// XMQuaternionMultiply(a, b) はハミルトン積の b * a なので順番を逆に書く
		const XMVECTOR Pv = RotationOf(vr->second.ParentGlobal);
		const XMVECTOR WvInv = XMQuaternionInverse(RotationOf(vr->second.Global));
		const XMVECTOR PmInv = XMQuaternionInverse(RotationOf(mr->second.ParentGlobal));
		const XMVECTOR Wm = RotationOf(mr->second.Global);

		NodeAnimation nodeAnim;
		nodeAnim.NodeName = modelNode;

		nodeAnim.Rotations.reserve(ch->mNumRotationKeys);
		for (unsigned int k = 0; k < ch->mNumRotationKeys; ++k) {
			const auto& key = ch->mRotationKeys[k];
			const XMVECTOR q = XMVectorSet(key.mValue.x, key.mValue.y, key.mValue.z, key.mValue.w);

			XMVECTOR n = XMQuaternionMultiply(XMQuaternionMultiply(WvInv, q), Pv);
			if (isVRM0) n = FlipQuatY180(n);
			const XMVECTOR local = XMQuaternionNormalize(
				XMQuaternionMultiply(XMQuaternionMultiply(Wm, n), PmInv));

			QuatKey dst;
			dst.Time = static_cast<float>(key.mTime);
			XMStoreFloat4(&dst.Value, local);
			nodeAnim.Rotations.push_back(dst);
		}

		// 移動は hips のみ使う(他のボーンはモデルの体型を保つため初期姿勢のまま)
		if (bone == "hips") {
			XMVECTOR det;
			const XMMATRIX modelParentInv = XMMatrixInverse(&det, mr->second.ParentGlobal);

			nodeAnim.Positions.reserve(ch->mNumPositionKeys);
			for (unsigned int k = 0; k < ch->mNumPositionKeys; ++k) {
				const auto& key = ch->mPositionKeys[k];
				// VRMA の親空間 → ワールド → スケール・向きを合わせる → モデルの親空間
				XMVECTOR p = XMVectorSet(key.mValue.x, key.mValue.y, key.mValue.z, 1.0f);
				p = XMVector3TransformCoord(p, vr->second.ParentGlobal);
				p = XMVectorScale(p, hipsScale);
				if (isVRM0) p = FlipPosY180(p);
				p = XMVector3TransformCoord(p, modelParentInv);

				VectorKey dst;
				dst.Time = static_cast<float>(key.mTime);
				XMStoreFloat3(&dst.Value, p);
				nodeAnim.Positions.push_back(dst);
			}
		}

		outClip.Channels[modelNode] = std::move(nodeAnim);
	}

#ifdef _DEBUG
	DebugLog("VRMA loaded: %s (duration=%.2f, tps=%.2f, channels=%zu, vrm0=%d, hipsScale=%.3f)\n",
		outClip.Name.c_str(), outClip.Duration, outClip.TicksPerSecond,
		outClip.Channels.size(), isVRM0 ? 1 : 0, hipsScale);
#endif
	return !outClip.Channels.empty();
}
