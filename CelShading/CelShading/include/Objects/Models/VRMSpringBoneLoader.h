#pragma once
#include "Objects/Models/VRMSpringBone.h"
#include <string>

struct Skeleton;

namespace Objects::Models::VRMSpringBoneLoader
{
	// VRM(0.x / 1.0)のJSONチャンクからSpringBone・Collider定義を読み込み、
	// Skeleton::Nodesのインデックスへ解決してoutDataへ格納する
	bool Load(
		const std::wstring& vrmPath,
		const Skeleton& skeleton,
		VRMSpringBoneData& outData);
}