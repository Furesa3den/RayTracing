#pragma once
#include "Objects/Models/Model.h"

namespace Objects::Models 
{
	struct ShaderRule
	{
		std::vector<std::string> keywords;
		ShaderType shaderType;
		MaterialParam material;
	};

	class VRMModel : public Model
	{
	public:
		VRMModel(const wchar_t* filePath, bool loadBones);
	};
}