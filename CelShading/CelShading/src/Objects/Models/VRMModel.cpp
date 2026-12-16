#include "Objects/Models/VRMModel.h"

#include <algorithm>

namespace Objects::Models {
	namespace
	{
		constexpr MaterialParam kMatSkin = {
			.emissive = { 0.0f, 0.0f, 0.0f },
			.roughness = 0.65f,
			.metallic = 0.0f,
			.specularScale = 0.15f,
			.sheen = 0.0f,
			.wrap = 0.75f,
			.sheenColor = { 0.0f, 0.0f, 0.0f },
			.fabricFreq = 0.0f
		};

		constexpr MaterialParam kMatEye = {
			.emissive = { 0.0f, 0.0f, 0.0f },
			.roughness = 0.65f,
			.metallic = 0.0f,
			.specularScale = 0.15f,
			.sheen = 0.0f,
			.wrap = 0.15f,
			.sheenColor = { 0.0f, 0.0f, 0.0f },
			.fabricFreq = 0.0f
		};

		constexpr MaterialParam kMatHair = {
			.emissive = { 0.0f, 0.0f, 0.0f },
			.roughness = 0.35f,
			.metallic = 0.05f,
			.specularScale = 0.35f,
			.sheen = 0.05f,
			.wrap = 0.20f,
			.sheenColor = { 1.0f, 0.85f, 0.65f },
			.fabricFreq = 0.0f
		};

		constexpr MaterialParam kMatClothing = {
			.emissive = { 0.0f, 0.0f, 0.0f },
			.roughness = 0.85f,
			.metallic = 0.00f,
			.specularScale = 0.02f,
			.sheen = 0.12f,
			.wrap = 0.65f,
			.sheenColor = { 1.0f, 1.0f, 1.0f },
			.fabricFreq = 500.0f
		};

		constexpr MaterialParam kMatRibon = {
			.emissive = { 0.0f, 0.0f, 0.0f },
			.roughness = 0.600f,
			.metallic = 0.010f,
			.specularScale = 0.02f,
			.sheen = 0.85f,
			.wrap = 0.0f,
			.sheenColor = { 1.0f, 1.0f, 1.0f },
			.fabricFreq = 800.0f
		};
	}


	VRMModel::VRMModel(const wchar_t* filePath, bool loadBones)
		: Model(filePath, false, true, loadBones)
	{
		// 優先度順にルールを定義
		const std::vector<ShaderRule> rules = {
			{ { "eye", "iris", "pupil", "hitomi", "highlight" }, ShaderType::Eye, kMatEye },
			{ { "hair", "kami", "bang" }, ShaderType::Hair, kMatHair },
			{ { "skin", "body", "face", "hada", "brow", "lash", "mouth" }, ShaderType::Skin, kMatSkin },
			{ { "cloth", "wear", "tops", "bottom", "skirt", "ribbon", "shoe", "dress", "fuku" }, ShaderType::Cloth, kMatClothing },
		};

		for (size_t i = 0; i < m_meshes.size(); ++i) {
			std::string target = m_meshes[i].MaterialName + " " + m_meshes[i].Name;
			std::transform(target.begin(), target.end(), target.begin(),
				[](unsigned char c) {return static_cast<char>(std::tolower(c));});

			bool matched = false;
			for (const auto& rule : rules) {
				for (const auto& kw : rule.keywords) {
					if (target.find(kw) != std::string::npos) {
						m_shaderTypes[i] = rule.shaderType;
						m_materialParams[i] = rule.material;
						matched = true;
						break;
					}
				}
				if (matched) break;
			}
			if (!matched) m_shaderTypes[i] = ShaderType::Default;
		}
	}
}