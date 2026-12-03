#include "Objects/Models/Alicia.h"

namespace Objects::Models
{
	Alicia::Alicia()
		: Model(L"assets/models/Alicia/Alicia_solid_Unity.FBX", false, true)
	{
		for (size_t i = 0; i < m_meshes.size(); i++)
		{
			// 例: テクスチャ名やメッシュ番号で服とそれ以外を分ける
			const auto& texName = m_meshes[i].DiffuseMap;
			bool isSkin = (
				texName.find(L"face") != std::wstring::npos
				|| texName.find(L"body") != std::wstring::npos
				|| texName.find(L"eye") != std::wstring::npos);

			bool isHair = texName.find(L"hair") != std::wstring::npos;

			if (isSkin)
			{
				m_materialParams[i] = {
					.emissive = {0.0f, 0.0f, 0.0f},
					.roughness = 0.65f,
					.metallic = 0.0f,
					.specularScale = 0.15f,
					.sheen = 0.0f,
					.wrap = 0.15f,
					.sheenColor = {0.0f, 0.0f, 0.0f},
					.fabricFreq = 0.0f
				};
			}
			else if (isHair)
			{
				m_materialParams[i] = {
					.emissive = {0.0f, 0.0f, 0.0f},
					.roughness = 0.0f,
					.metallic = 0.10f,
					.specularScale = 0.00f,
					.sheen = 0.0f,
					.wrap = 0.0f,
					.sheenColor = {0.0f, 0.0f, 0.0f},
					.fabricFreq = 0.0f
				};
			}
			else
			{
				// 服の布質感
				m_materialParams[i] = {
					.emissive = {0.0f, 0.0f, 0.0f},
					.roughness = 1.0f,
					.metallic = 0.0f,
					.specularScale = 0.02f,
					.sheen = 0.06f,
					.wrap = 0.25f,
					.sheenColor = {1.0f, 1.0f, 1.0f},
					.fabricFreq = 500.0f
				};
			}
		}
	}
}
