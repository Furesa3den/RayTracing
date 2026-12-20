#pragma once
#include <string>
#include "Objects/Models/Animation.h"

struct Skeleton;

// VRM Animation(.vrma)を読み込み、指定モデルのスケルトンへリターゲットする
namespace VRMAnimationLoader
{
	// vrmaPath  : 読み込む .vrma ファイル
	// modelPath : 再生先の VRM モデル(0.x / 1.0)。ヒューマノイドボーンの対応表を読むために使う
	// skeleton  : 再生先モデルの読み込み済みスケルトン(初期姿勢の取得に使う)
	// outClip   : モデルのノード名をキーにした、モデルのローカル空間でのキーフレーム
	bool Load(
		const std::wstring& vrmaPath,
		const std::wstring& modelPath,
		const Skeleton& skeleton,
		AnimationClip& outClip);
}
