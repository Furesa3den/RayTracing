#include "Core/App.h"
#include "Objects/Models/Model.h"
#include "Graphics/Texture2D.h"

namespace Objects {

	Model::Model(const wchar_t* filePath, bool inverseU, bool inverseV, bool loadBones)
		: ModelBase(filePath, inverseU, inverseV, loadBones)
	{
	}

	void Model::LoadMaterial(DescriptorHeap* descriptorHeap) {
		m_materialHandles.clear();
		for (size_t i = 0; i < m_meshes.size(); i++) {
			auto texPath = ReplaceExtension(m_meshes[i].DiffuseMap, "tga");
			auto mainTex = Texture2D::Get(texPath);

			if (!mainTex) {
				DebugLog("テクスチャ読み込み失敗: mesh[%zu] path=%ls\n", i, texPath.c_str());
				continue;
			}

			auto handle = descriptorHeap->Register(mainTex);
			m_materialHandles.push_back(handle);
		}
	}
}
