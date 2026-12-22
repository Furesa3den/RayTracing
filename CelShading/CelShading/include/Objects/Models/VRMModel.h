#pragma once
#include "Objects/Models/ModelBase.h"
#include <string>
#include <vector>

namespace Objects::Models 
{
	struct ShaderRule
	{
		std::vector<std::string> keywords;
		ShaderType shaderType;
		MaterialParam material;
	};

	class VRMModel : public ModelBase
	{
	public:
		VRMModel(const wchar_t* filePath, bool loadBones);

		VRMModel* AsVRMModel() override { return this; }
		const VRMModel* AsVRMModel() const override { return this; }

		bool HasSpringBones() const { return false; }

	protected:
		// .vrma はヒューマノイドボーン経由でリターゲットし、それ以外は既定(Assimp)で読む
		bool LoadAnimationClip(const wchar_t* filePath, AnimationClip& outClip) override;
	};
}
