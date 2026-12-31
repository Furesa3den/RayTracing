#include "Core/Utility/GlbJsonUtil.h"
#include "Objects/Models/VRMSpringBoneLoader.h"
#include "Objects/Models/Skeleton.h"
#include "Core/App.h"

#include <DirectXMath.h>
#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Objects::Models::VRMSpringBoneLoader
{
	using json = nlohmann::json;
	using namespace DirectX;
	using namespace GlbJson;

	namespace
	{
		constexpr float kDefaultVirtualBoneLength = 0.07f; // 末端ボーン用の仮想長 [m]

		float ReadFloat(const json& obj, const char* key, float defaultVal)
		{
			if (!obj.is_object()) return defaultVal;
			auto it = obj.find(key);
			return (it != obj.end() && it->is_number()) ? it->get<float>() : defaultVal;
		}

		std::string ReadString(const json& obj, const char* key, const std::string& defaultVal = {})
		{
			if (!obj.is_object()) return defaultVal;
			auto it = obj.find(key);
			return (it != obj.end() && it->is_string()) ? it->get<std::string>() : defaultVal;
		}

		// 配列 [x, y, z] (VRM 1.0) と オブジェクト {"x":..,"y":..,"z":..} (VRM 0.x) の両方を読む
		XMFLOAT3 ReadVec3(const json& obj, const char* key, const XMFLOAT3& defaultVal)
		{
			if (!obj.is_object()) return defaultVal;
			auto it = obj.find(key);
			if (it == obj.end()) return defaultVal;

			if (it->is_array() && it->size() >= 3 &&
				(*it)[0].is_number() && (*it)[1].is_number() && (*it)[2].is_number())
			{
				return {
					(*it)[0].get<float>(),
					(*it)[1].get<float>(),
					(*it)[2].get<float>()
				};
			}

			if (it->is_object()) {
				return {
					ReadFloat(*it, "x", defaultVal.x),
					ReadFloat(*it, "y", defaultVal.y),
					ReadFloat(*it, "z", defaultVal.z)
				};
			}

			return defaultVal;
		}

		XMFLOAT3 NormalizeOrDefault(const XMFLOAT3& v, const XMFLOAT3& fallback)
		{
			const XMVECTOR vec = XMLoadFloat3(&v);
			if (XMVectorGetX(XMVector3LengthSq(vec)) <= 1e-8f) {
				return fallback;
			}
			XMFLOAT3 out{};
			XMStoreFloat3(&out, XMVector3Normalize(vec));
			return out;
		}

		// Skeleton の解析用キャッシュ
		struct SkeletonLookup
		{
			std::unordered_map<std::string, int> nameToIndex;
			std::vector<std::vector<int>> children;
			std::vector<XMMATRIX> restGlobals;
		};

		SkeletonLookup BuildSkeletonLookup(const Skeleton& skeleton)
		{
			SkeletonLookup lookup;
			const size_t nodeCount = skeleton.Nodes.size();
			lookup.children.resize(nodeCount);
			lookup.restGlobals.resize(nodeCount, XMMatrixIdentity());

			for (size_t i = 0; i < nodeCount; ++i) {
				const auto& node = skeleton.Nodes[i];
				lookup.nameToIndex.try_emplace(node.Name, static_cast<int>(i));

				if (node.ParentIndex >= 0 && static_cast<size_t>(node.ParentIndex) < nodeCount) {
					lookup.children[static_cast<size_t>(node.ParentIndex)].push_back(static_cast<int>(i));
				}

				const XMMATRIX local = XMLoadFloat4x4(&node.LocalTransform);
				const XMMATRIX parent = (node.ParentIndex >= 0)
					? lookup.restGlobals[static_cast<size_t>(node.ParentIndex)]
					: XMMatrixIdentity();
				lookup.restGlobals[i] = local * parent;
			}
			return lookup;
		}

		int ResolveGltfNode(const json& gltf, int gltfNodeIdx, const SkeletonLookup& lookup)
		{
			if (gltfNodeIdx < 0) return -1;
			const std::string name = NodeName(gltf, gltfNodeIdx);
			if (name.empty()) return -1;
			auto it = lookup.nameToIndex.find(name);
			return (it != lookup.nameToIndex.end()) ? it->second : -1;
		}

		// ノードの初期姿勢から initialLocalRot / initialLocalDir / boneLength を算出して SpringJoint を構築
		SpringJoint MakeJoint(
			int nodeIdx,
			int childNodeIdx,
			const SpringJointParam& param,
			const Skeleton& skeleton,
			const SkeletonLookup& lookup)
		{
			SpringJoint joint;
			joint.nodeIndex = nodeIdx;
			joint.childNodeIndex = childNodeIdx;
			joint.param = param;
			joint.defaultParam = param;

			const auto& node = skeleton.Nodes[static_cast<size_t>(nodeIdx)];
			const XMMATRIX local = XMLoadFloat4x4(&node.LocalTransform);
			XMVECTOR s, r, t;
			if (XMMatrixDecompose(&s, &r, &t, local)) {
				XMStoreFloat4(&joint.initialLocalRot, XMQuaternionNormalize(r));
			}

			const XMMATRIX& nodeGlobal = lookup.restGlobals[static_cast<size_t>(nodeIdx)];
			XMVECTOR det;
			const XMMATRIX nodeGlobalInv = XMMatrixInverse(&det, nodeGlobal);
			const XMVECTOR nodePos = nodeGlobal.r[3];

			XMVECTOR localDir = XMVectorSet(0.0f, -1.0f, 0.0f, 0.0f);
			float boneLen = kDefaultVirtualBoneLength;

			if (childNodeIdx >= 0) {
				const XMVECTOR childPos = lookup.restGlobals[static_cast<size_t>(childNodeIdx)].r[3];
				const XMVECTOR diffModel = childPos - nodePos;
				const float len = XMVectorGetX(XMVector3Length(diffModel));
				if (len > 1e-4f) {
					boneLen = len;
					const XMVECTOR childInLocal = XMVector3TransformCoord(childPos, nodeGlobalInv);
					if (XMVectorGetX(XMVector3LengthSq(childInLocal)) > 1e-8f) {
						localDir = XMVector3Normalize(childInLocal);
					}
				}
			}
			else if (node.ParentIndex >= 0) {
				// 末端ノード: 親→自ノード方向の延長線上に仮想テイルを配置
				const XMVECTOR parentPos = lookup.restGlobals[static_cast<size_t>(node.ParentIndex)].r[3];
				const XMVECTOR diffModel = nodePos - parentPos;
				if (XMVectorGetX(XMVector3LengthSq(diffModel)) > 1e-8f) {
					const XMVECTOR dirInLocal = XMVector3TransformNormal(diffModel, nodeGlobalInv);
					if (XMVectorGetX(XMVector3LengthSq(dirInLocal)) > 1e-8f) {
						localDir = XMVector3Normalize(dirInLocal);
					}
				}
			}

			joint.boneLength = boneLen;
			XMStoreFloat3(&joint.initialLocalDir, localDir);
			return joint;
		}

		// VRM 0.x: ルートボーンから子孫チェーンを再帰展開（親→子順を維持）
		void ExpandVRM0ChainRecursive(
			int nodeIdx,
			const SpringJointParam& param,
			const Skeleton& skeleton,
			const SkeletonLookup& lookup,
			std::unordered_set<int>& visited,
			std::vector<SpringJoint>& outJoints)
		{
			if (nodeIdx < 0 || !visited.insert(nodeIdx).second) return;

			const auto& children = lookup.children[static_cast<size_t>(nodeIdx)];
			const int primaryChild = children.empty() ? -1 : children[0];
			outJoints.push_back(MakeJoint(nodeIdx, primaryChild, param, skeleton, lookup));

			for (int childIdx : children) {
				ExpandVRM0ChainRecursive(childIdx, param, skeleton, lookup, visited, outJoints);
			}
		}

		// VRM 1.0: extensions.VRMC_springBone
		bool LoadVRM1(const json& gltf, const json& ext, const Skeleton& skeleton, const SkeletonLookup& lookup, VRMSpringBoneData& outData)
		{
			outData.isVRM0 = false;

			// 1. colliders
			std::vector<int> colliderMap; // glTF collider index -> outData.colliders index (-1 = invalid)
			if (const json* colliders = FindPath(ext, { "colliders" }); colliders && colliders->is_array()) {
				colliderMap.resize(colliders->size(), -1);
				for (size_t i = 0; i < colliders->size(); ++i) {
					const json& c = (*colliders)[i];
					if (!c.is_object()) continue;

					const int skelNode = ResolveGltfNode(gltf, NodeIndexOf(c, "node"), lookup);
					if (skelNode < 0) continue;

					const json* shape = FindPath(c, { "shape" });
					if (!shape || !shape->is_object()) continue;

					SpringCollider dst;
					dst.nodeIndex = skelNode;

					if (const json* sphere = FindPath(*shape, { "sphere" }); sphere && sphere->is_object()) {
						dst.shape = SpringColliderShape::Sphere;
						dst.offset = ReadVec3(*sphere, "offset", { 0.0f, 0.0f, 0.0f });
						dst.radius = ReadFloat(*sphere, "radius", 0.0f);
					}
					else if (const json* capsule = FindPath(*shape, { "capsule" }); capsule && capsule->is_object()) {
						dst.shape = SpringColliderShape::Capsule;
						dst.offset = ReadVec3(*capsule, "offset", { 0.0f, 0.0f, 0.0f });
						dst.tail = ReadVec3(*capsule, "tail", dst.offset);
						dst.radius = ReadFloat(*capsule, "radius", 0.0f);
					}
					else {
						continue;
					}

					colliderMap[i] = static_cast<int>(outData.colliders.size());
					outData.colliders.push_back(dst);
				}
			}

			// 2. colliderGroups
			std::vector<int> groupMap;
			if (const json* cGroups = FindPath(ext, { "colliderGroups" }); cGroups && cGroups->is_array()) {
				groupMap.resize(cGroups->size(), -1);
				for (size_t i = 0; i < cGroups->size(); ++i) {
					const json& cg = (*cGroups)[i];
					if (!cg.is_object()) continue;

					SpringColliderGroup dst;
					dst.name = ReadString(cg, "name", "ColliderGroup_" + std::to_string(i));
					if (const json* list = FindPath(cg, { "colliders" }); list && list->is_array()) {
						for (const json& item : *list) {
							if (!item.is_number_integer()) continue;
							const int rawIdx = item.get<int>();
							if (rawIdx >= 0 && static_cast<size_t>(rawIdx) < colliderMap.size() && colliderMap[rawIdx] >= 0) {
								dst.colliderIndices.push_back(static_cast<size_t>(colliderMap[rawIdx]));
							}
						}
					}

					groupMap[i] = static_cast<int>(outData.colliderGroups.size());
					outData.colliderGroups.push_back(std::move(dst));
				}
			}

			// 3. springs
			const json* springs = FindPath(ext, { "springs" });
			if (!springs || !springs->is_array()) return false;

			for (size_t s = 0; s < springs->size(); ++s) {
				const json& sp = (*springs)[s];
				if (!sp.is_object()) continue;

				const json* joints = FindPath(sp, { "joints" });
				if (!joints || !joints->is_array() || joints->empty()) continue;

				SpringGroup group;
				group.name = ReadString(sp, "name");
				group.centerNodeIndex = ResolveGltfNode(gltf, NodeIndexOf(sp, "center"), lookup);

				// 解決済みの (nodeIndex, param) 列を抽出
				struct RawJoint { int nodeIdx; SpringJointParam param; };
				std::vector<RawJoint> rawJoints;
				rawJoints.reserve(joints->size());

				for (const json& j : *joints) {
					if (!j.is_object()) continue;
					const int skelNode = ResolveGltfNode(gltf, NodeIndexOf(j, "node"), lookup);
					if (skelNode < 0) continue;

					SpringJointParam param;
					param.hitRadius = ReadFloat(j, "hitRadius", 0.0f);
					param.stiffness = ReadFloat(j, "stiffness", 1.0f);
					param.gravityPower = ReadFloat(j, "gravityPower", 0.0f);
					param.gravityDir = NormalizeOrDefault(
						ReadVec3(j, "gravityDir", { 0.0f, -1.0f, 0.0f }),
						{ 0.0f, -1.0f, 0.0f });
					param.dragForce = ReadFloat(j, "dragForce", 0.5f);
					rawJoints.push_back({ skelNode, param });
				}

				if (rawJoints.empty()) continue;

				// VRM 1.0: joints[k] → joints[k+1] が1つの揺れボーン区間。末尾は末端位置の基準のみ
				if (rawJoints.size() >= 2) {
					for (size_t k = 0; k + 1 < rawJoints.size(); ++k) {
						group.joints.push_back(MakeJoint(
							rawJoints[k].nodeIdx,
							rawJoints[k + 1].nodeIdx,
							rawJoints[k].param,
							skeleton,
							lookup));
					}
				}
				else {
					group.joints.push_back(MakeJoint(
						rawJoints[0].nodeIdx, -1, rawJoints[0].param, skeleton, lookup));
				}

				if (group.name.empty()) {
					group.name = skeleton.Nodes[static_cast<size_t>(group.joints[0].nodeIndex)].Name;
					if (group.name.empty()) group.name = "Spring_" + std::to_string(s);
				}

				// 先頭ジョイントのパラメータをグループ代表値とする
				group.groupParam = group.joints[0].param;
				group.defaultGroupParam = group.joints[0].defaultParam;

				if (const json* cgList = FindPath(sp, { "colliderGroups" }); cgList && cgList->is_array()) {
					for (const json& item : *cgList) {
						if (!item.is_number_integer()) continue;
						const int rawIdx = item.get<int>();
						if (rawIdx >= 0 && static_cast<size_t>(rawIdx) < groupMap.size() && groupMap[rawIdx] >= 0) {
							group.colliderGroupIndices.push_back(static_cast<size_t>(groupMap[rawIdx]));
						}
					}
				}

				outData.groups.push_back(std::move(group));
			}

			return !outData.groups.empty();
		}

		// VRM 0.x: extensions.VRM.secondaryAnimation
		bool LoadVRM0(const json& gltf, const json& secAnim, const Skeleton& skeleton, const SkeletonLookup& lookup, VRMSpringBoneData& outData)
		{
			outData.isVRM0 = true;

			// 1. colliderGroups（0.x ではグループ内に直接 colliders がネストされている）
			std::vector<int> groupMap;
			if (const json* cGroups = FindPath(secAnim, { "colliderGroups" }); cGroups && cGroups->is_array()) {
				groupMap.resize(cGroups->size(), -1);
				for (size_t i = 0; i < cGroups->size(); ++i) {
					const json& cg = (*cGroups)[i];
					if (!cg.is_object()) continue;

					const int skelNode = ResolveGltfNode(gltf, NodeIndexOf(cg, "node"), lookup);
					if (skelNode < 0) continue;

					SpringColliderGroup dstGroup;
					dstGroup.name = skeleton.Nodes[static_cast<size_t>(skelNode)].Name;

					if (const json* list = FindPath(cg, { "colliders" }); list && list->is_array()) {
						for (const json& c : *list) {
							if (!c.is_object()) continue;
							SpringCollider dst;
							dst.nodeIndex = skelNode;
							dst.shape = SpringColliderShape::Sphere;
							dst.offset = ReadVec3(c, "offset", { 0.0f, 0.0f, 0.0f });
							dst.radius = ReadFloat(c, "radius", 0.0f);

							dstGroup.colliderIndices.push_back(outData.colliders.size());
							outData.colliders.push_back(dst);
						}
					}

					groupMap[i] = static_cast<int>(outData.colliderGroups.size());
					outData.colliderGroups.push_back(std::move(dstGroup));
				}
			}

			// 2. boneGroups
			const json* boneGroups = FindPath(secAnim, { "boneGroups" });
			if (!boneGroups || !boneGroups->is_array()) return false;

			for (size_t g = 0; g < boneGroups->size(); ++g) {
				const json& bg = (*boneGroups)[g];
				if (!bg.is_object()) continue;

				const json* bones = FindPath(bg, { "bones" });
				if (!bones || !bones->is_array() || bones->empty()) continue;

				SpringJointParam param;
				// VRM 0.x 仕様のキー名はタイポの "stiffiness"（念のため "stiffness" にもフォールバック）
				if (bg.contains("stiffiness")) {
					param.stiffness = ReadFloat(bg, "stiffiness", 1.0f);
				}
				else {
					param.stiffness = ReadFloat(bg, "stiffness", 1.0f);
				}
				param.gravityPower = ReadFloat(bg, "gravityPower", 0.0f);
				param.gravityDir = NormalizeOrDefault(
					ReadVec3(bg, "gravityDir", { 0.0f, -1.0f, 0.0f }),
					{ 0.0f, -1.0f, 0.0f });
				param.dragForce = ReadFloat(bg, "dragForce", 0.4f);
				param.hitRadius = ReadFloat(bg, "hitRadius", 0.02f);

				SpringGroup group;
				group.name = ReadString(bg, "comment");
				group.centerNodeIndex = ResolveGltfNode(gltf, NodeIndexOf(bg, "center"), lookup);
				group.groupParam = param;
				group.defaultGroupParam = param;

				std::unordered_set<int> visited;
				for (const json& bItem : *bones) {
					if (!bItem.is_number_integer()) continue;
					const int rootSkelNode = ResolveGltfNode(gltf, bItem.get<int>(), lookup);
					if (rootSkelNode < 0) continue;
					ExpandVRM0ChainRecursive(rootSkelNode, param, skeleton, lookup, visited, group.joints);
				}

				if (group.joints.empty()) continue;

				if (group.name.empty()) {
					group.name = skeleton.Nodes[static_cast<size_t>(group.joints[0].nodeIndex)].Name;
					if (group.name.empty()) group.name = "SpringGroup_" + std::to_string(g);
				}

				if (const json* cgList = FindPath(bg, { "colliderGroups" }); cgList && cgList->is_array()) {
					for (const json& item : *cgList) {
						if (!item.is_number_integer()) continue;
						const int rawIdx = item.get<int>();
						if (rawIdx >= 0 && static_cast<size_t>(rawIdx) < groupMap.size() && groupMap[rawIdx] >= 0) {
							group.colliderGroupIndices.push_back(static_cast<size_t>(groupMap[rawIdx]));
						}
					}
				}

				outData.groups.push_back(std::move(group));
			}

			return !outData.groups.empty();
		}
	}

	bool Load(
		const std::wstring& vrmPath,
		const Skeleton& skeleton,
		VRMSpringBoneData& outData)
	{
		outData = VRMSpringBoneData{};
		if (skeleton.Nodes.empty()) return false;

		std::vector<uint8_t> bytes;
		if (!ReadFileBytes(vrmPath, bytes)) {
			DebugLog("VRMSpringBone: VRMファイルが開けません: %ls\n", vrmPath.c_str());
			return false;
		}

		json gltf;
		if (!ParseGlbJson(bytes, gltf)) {
			DebugLog("VRMSpringBone: glb JSONチャンクの解析に失敗: %ls\n", vrmPath.c_str());
			return false;
		}

		const SkeletonLookup lookup = BuildSkeletonLookup(skeleton);
		bool loaded = false;

		if (const json* vrm1Ext = FindPath(gltf, { "extensions", "VRMC_springBone" })) {
			loaded = LoadVRM1(gltf, *vrm1Ext, skeleton, lookup, outData);
		}
		else if (const json* vrm0Sec = FindPath(gltf, { "extensions", "VRM", "secondaryAnimation" })) {
			loaded = LoadVRM0(gltf, *vrm0Sec, skeleton, lookup, outData);
		}

#ifdef _DEBUG
		if (loaded) {
			size_t totalJoints = 0;
			for (const auto& grp : outData.groups) totalJoints += grp.joints.size();

			DebugLog("VRMSpringBone loaded (%s): groups=%zu, joints=%zu, colliderGroups=%zu, colliders=%zu\n",
				outData.isVRM0 ? "VRM 0.x" : "VRM 1.0",
				outData.groups.size(),
				totalJoints,
				outData.colliderGroups.size(),
				outData.colliders.size());

			for (size_t g = 0; g < outData.groups.size(); ++g) {
				const auto& grp = outData.groups[g];
				DebugLog("  group[%zu] \"%s\": joints=%zu, collGroups=%zu, stiff=%.2f, drag=%.2f, grav=%.2f, hitR=%.3f\n",
					g, grp.name.c_str(), grp.joints.size(), grp.colliderGroupIndices.size(),
					grp.groupParam.stiffness, grp.groupParam.dragForce,
					grp.groupParam.gravityPower, grp.groupParam.hitRadius);
			}
		}
		else {
			DebugLog("VRMSpringBone: スプリングボーン定義なし (%ls)\n", vrmPath.c_str());
		}
#endif
		return loaded;
	}
}