#pragma once
#include <DirectXMath.h>
#include <string>
#include <vector>
#include <unordered_map>

struct VectorKey {
	float Time = 0.0f;
	DirectX::XMFLOAT3 Value = { 0.0f, 0.0f, 0.0f };
};

struct QuatKey {
	float Time = 0.0f;
	DirectX::XMFLOAT4 Value = { 0.0f, 0.0f, 0.0f, 1.0f };
};

// 1ノード(ボーン)分のキーフレーム列
struct NodeAnimation {
	std::string NodeName;
	std::vector<VectorKey> Positions;
	std::vector<QuatKey> Rotations;
	std::vector<VectorKey> Scales;
};

struct AnimationClip {
	std::string Name;
	float Duration = 0.0f; // 総時間(tick 単位)
	float TicksPerSecond = 30.0f; // 1秒当たりのtick数
	std::unordered_map<std::string, NodeAnimation> Channels; // Key: NodeName
};