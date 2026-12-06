#pragma once

#include <DirectXMath.h>
#include <string>
#include <vector>
#include <unordered_map>
#include <cstdint>

	static constexpr int kMaxBonesPerVertex = 4;

	// 頂点ごとのスキニング情報(Vertex構造体と分けておくとClosestHit.hlslを壊さない)
	struct VertexSkinData
	{
		uint32_t BoneIndices[kMaxBonesPerVertex] = { 0, 0, 0, 0 };
		float BoneWeights[kMaxBonesPerVertex] = { 0.0f, 0.0f, 0.0f, 0.0f };
	};

	// ボーン１本分の情報(メッシュのaiBoneから取得)
	struct BoneInfo
	{
		std::string Name;
		DirectX::XMFLOAT4X4 OffsetMatrix; // バインドポーズの逆行列(モデル空間+ボーン空間)
	};

	// シーンのノード階層(FBXはボーン間に補助ノードが入るためツリーごと保持する)
	struct SkeletonNode
	{
		std::string Name;
		int ParentIndex = -1; // ルートは-1
		int BoneIndex = -1; // ボーンに対応しないノードは-1
		DirectX::XMFLOAT4X4 LocalTransform; // 親からのローカル変換行列
	};

	struct Skeleton {
		std::vector<BoneInfo> Bones;
		std::unordered_map<std::string, int> BoneNameToIndex;
		std::vector<SkeletonNode> Nodes;
		DirectX::XMFLOAT4X4 GlobalInverseTransform; // ルートノードの逆行列
	};