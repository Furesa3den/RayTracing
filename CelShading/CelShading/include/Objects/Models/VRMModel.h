#pragma once
#include "Objects/Models/ModelBase.h"
#include <memory>
#include <string>
#include <vector>

namespace Objects::Models 
{
	class VRMSpringBone;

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
		~VRMModel() override;

		VRMModel* AsVRMModel() override { return this; }
		const VRMModel* AsVRMModel() const override { return this; }

		bool HasSpringBones() const;
		VRMSpringBone* GetSpringBone();
		const VRMSpringBone* GetSpringBone() const;

	protected:
		// .vrma はヒューマノイドボーン経由でリターゲットし、それ以外は既定(Assimp)で読む
		bool LoadAnimationClip(const wchar_t* filePath, AnimationClip& outClip) override;

	private:
		std::unique_ptr<VRMSpringBone> m_springBone;
	};
}
