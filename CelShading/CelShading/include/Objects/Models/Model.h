#pragma once
#include "Objects/Models/ModelBase.h"

namespace Objects
{
	// FBX などの汎用モデル
	class Model : public ModelBase
	{
	public:
		Model(const wchar_t* filePath, bool inverseU, bool inverseV, bool loadBones = false);

		using ModelBase::LoadMaterial; // DXR用の LoadMaterial を隠さない
		virtual void LoadMaterial(DescriptorHeap* descriptorHeap); // ラスタライズ用（既存DescriptorHeap）
	};
}
