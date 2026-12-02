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
			bool isSkinOrHair = (
				texName.find(L"face") != std::wstring::npos
				|| texName.find(L"body") != std::wstring::npos
				|| texName.find(L"hair") != std::wstring::npos
				|| texName.find(L"eye") != std::wstring::npos);

			if (isSkinOrHair)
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
			else
			{
				// 服の布質感
				m_materialParams[i] = {
					.emissive = {0.0f, 0.0f, 0.0f},
					.roughness = 0.85f,
					.metallic = 0.0f,
					.specularScale = 0.08f,
					.sheen = 0.65f,
					.wrap = 0.30f,
					.sheenColor = {1.0f, 0.98f, 0.95f},
					.fabricFreq = 350.0f
				};
			}
		}
	}
}
