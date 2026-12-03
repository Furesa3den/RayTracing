#include "Objects/Models/LiveStage.h"

#include "Core/Engine.h"
#include "Objects/Models/Model.h"
#include "Graphics/Texture2D.h"

namespace Objects::Models
{
	LiveStage::LiveStage()
		: Model(L"assets/models/LiveStage/LiveStage.fbx", false, true)
	{
		for (size_t i = 0; i < m_materialParams.size(); i++)
		{
			// 例: テクスチャ名やメッシュ番号で服とそれ以外を分ける
			const auto& texName = m_meshes[i].DiffuseMap;
			bool isScreen = (
				texName.find(L"Screen") != std::wstring::npos);

			if (isScreen)
			{
				m_materialParams[i] = {
					.emissive = {1.0f, 1.0f, 1.0f},
					.roughness = 0.15f,
					.metallic = 0.5f,
					.specularScale = 0.3f,
					.sheen = 0.0f,
					.wrap = 0.0f,
					.sheenColor = {0.0f, 0.0f, 0.0f},
					.fabricFreq = 0.0f
				};
			}
			else
			{
				// ステージ全体の基本質感（床・金属パーツなど）
				m_materialParams[i] = {
					.emissive = {0.0f, 0.0f, 0.0f},
					.roughness = 0.15f,
					.metallic = 0.5f,
					.specularScale = 1.0f,
					.sheen = 0.0f,
					.wrap = 0.0f,
					.sheenColor = {0.0f, 0.0f, 0.0f},
					.fabricFreq = 0.0f
				};
			}
		}
	}

	void LiveStage::LoadMaterial(
		ComPtr<ID3D12DescriptorHeap>& heap,
		UINT incrementSize,
		UINT slotBegin,
		UINT slotStride)
	{
		auto device = g_Engine->Device();

		std::wstring texPath[] = {
			L"assets/models/LiveStage/Texture/Tex_LiveStage_A_Main.jpg",
			L"assets/models/empty.png",
			L"assets/models/LiveStage/Texture/",
			L"assets/models/LiveStage/Texture/",
			L"assets/models/LiveStage/Texture/",
			L"assets/models/LiveStage/Texture/",
			L"assets/models/LiveStage/Texture/",
			L"assets/models/LiveStage/Texture/",
			L"assets/models/LiveStage/Texture/",
			L"assets/models/LiveStage/Texture/",
		};

		for (size_t i = 0; i < m_meshes.size(); i++) {
			auto mainTex = Texture2D::Get(texPath[i]);

			D3D12_CPU_DESCRIPTOR_HANDLE cpuHandle = heap->GetCPUDescriptorHandleForHeapStart();
			cpuHandle.ptr += (slotBegin + i * slotStride) * incrementSize;

			auto srvDesc = mainTex->ViewDesc();
			device->CreateShaderResourceView(mainTex->Resource(), &srvDesc, cpuHandle);
		}
	}
}
