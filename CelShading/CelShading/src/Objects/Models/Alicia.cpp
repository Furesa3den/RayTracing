#include "Objects/Models/Alicia.h"

#include "Core/App.h"
#include "Core/Engine.h"
#include "Graphics/Texture2D.h"

namespace Objects::Models
{
	namespace
	{
		constexpr MaterialParam kMatSkin = {
			.emissive = {0.0f, 0.0f, 0.0f},
			.roughness = 0.65f,
			.metallic = 0.0f,
			.specularScale = 0.15f,
			.sheen = 0.0f,
			.wrap = 0.15f,
			.sheenColor = {0.0f, 0.0f, 0.0f},
			.fabricFreq = 0.0f
		};

		constexpr MaterialParam kMatEye = {
			.emissive = {0.0f, 0.0f, 0.0f},
			.roughness = 0.65f,
			.metallic = 0.0f,
			.specularScale = 0.15f,
			.sheen = 0.0f,
			.wrap = 0.15f,
			.sheenColor = {0.0f, 0.0f, 0.0f},
			.fabricFreq = 0.0f
		};

		constexpr MaterialParam kMatHair = {
			.emissive = {0.0f, 0.0f, 0.0f},
			.roughness = 0.50f,
			.metallic = 0.10f,
			.specularScale = 0.30f,
			.sheen = 0.18f,
			.wrap = 0.30f,
			.sheenColor = {1.0f, 0.85f, 0.65f},
			.fabricFreq = 0.0f
		};

		constexpr MaterialParam kMatClothing = {
			.emissive = {0.0f, 0.0f, 0.0f},
			.roughness = 1.0f,
			.metallic = 0.00f,
			.specularScale = 0.02f,
			.sheen = 0.06f,
			.wrap = 0.25f,
			.sheenColor = {1.0f, 1.0f, 1.0f},
			.fabricFreq = 500.0f
		};

		constexpr MeshConfig kMeshConfig[] = {
			{L"assets/models/Alicia/Texture/Alicia_hair.tga", kMatHair, ShaderType::Hair},
			{L"assets/models/Alicia/Texture/Alicia_body.tga", kMatSkin},
			{L"assets/models/Alicia/Texture/Alicia_wear.tga", kMatClothing},
			{L"assets/models/Alicia/Texture/Alicia_face.tga", kMatSkin},
			{L"assets/models/Alicia/Texture/Alicia_face.tga", kMatSkin, ShaderType::Eye}, // 白目
			{L"assets/models/Alicia/Texture/Alicia_eye.tga", kMatEye},
			{L"assets/models/Alicia/Texture/Alicia_other.tga", kMatEmisive},
		};
	}

	Alicia::Alicia()
		: Model(L"assets/models/Alicia/Alicia_solid_Unity.FBX", false, true, true)
	{
		for (int i = 0; i < m_meshes.size(); i++)
		{
			if (std::size(kMeshConfig) < i) {
				m_materialParams[i] = kMeshConfig[i].material;
				m_shaderTypes[i] = kMeshConfig[i].shaderType;
			}
			else {
				m_materialParams[i] = kMatSkin;
				m_shaderTypes[i] = ShaderType::Default;
			}
		}
	}

	void Alicia::LoadMaterial(
		ComPtr<ID3D12DescriptorHeap>& heap,
		UINT incrementSize,
		UINT slotBegin,
		UINT slotStride)
	{
		auto device = g_Engine->Device();

		for (size_t i = 0; i < m_meshes.size(); i++)
		{
			auto mainTex = Texture2D::Get(kMeshConfig[i].texPath);

			if (!mainTex) {
				DebugLog("テクスチャ読み込み失敗: mesh[%zu] path=%ls\n", i, kMeshConfig[i].texPath);
				continue;
			}

			D3D12_CPU_DESCRIPTOR_HANDLE cpuHandle = heap->GetCPUDescriptorHandleForHeapStart();
			cpuHandle.ptr += (slotBegin + i * slotStride) * incrementSize;

			auto srvDesc = mainTex->ViewDesc();
			device->CreateShaderResourceView(mainTex->Resource(), &srvDesc, cpuHandle);
		}
	}
}
