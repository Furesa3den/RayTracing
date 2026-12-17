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
			.wrap = 0.75f,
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
			.roughness = 0.35f,
			.metallic = 0.05f,
			.specularScale = 0.35f,
			.sheen = 0.05f,
			.wrap = 0.20f,
			.sheenColor = {1.0f, 0.85f, 0.65f},
			.fabricFreq = 0.0f
		};

		constexpr MaterialParam kMatClothing = {
			.emissive = {0.0f, 0.0f, 0.0f},
			.roughness = 0.85f,
			.metallic = 0.00f,
			.specularScale = 0.02f,
			.sheen = 0.12f,
			.wrap = 0.65f,
			.sheenColor = {1.0f, 1.0f, 1.0f},
			.fabricFreq = 500.0f
		};

		constexpr MaterialParam kMatRibon = {
			.emissive = {0.0f, 0.0f, 0.0f},
			.roughness = 0.600f,
			.metallic = 0.010f,
			.specularScale = 0.02f,
			.sheen = 0.85f,
			.wrap = 0.0f,
			.sheenColor = {1.0f, 1.0f, 1.0f},
			.fabricFreq = 800.0f
		};

		constexpr MeshConfig kMeshConfig[] = {
			{L"assets/models/Alicia/Texture/Alicia_hair.tga", kMatHair, ShaderType::Hair}, // 髪
			{L"assets/models/Alicia/Texture/Alicia_hair.tga", kMatHair, ShaderType::Hair}, // 前髪
			{L"assets/models/Alicia/Texture/Alicia_hair.tga", kMatRibon, ShaderType::Cloth}, // リボン
			{L"assets/models/Alicia/Texture/Alicia_hair.tga", kMatHair, ShaderType::Hair}, // 内側髪
			{L"assets/models/Alicia/Texture/Alicia_body.tga", kMatSkin, ShaderType::Skin}, // 肌_全身
			{L"assets/models/Alicia/Texture/Alicia_body.tga", kMatClothing, ShaderType::Cloth}, // ハーネス、パンツ
			{L"assets/models/Alicia/Texture/Alicia_wear.tga", kMatClothing, ShaderType::Cloth}, // 服
			{L"assets/models/Alicia/Texture/Alicia_body.tga", kMatClothing, ShaderType::Cloth}, // 靴
			{L"assets/models/Alicia/Texture/Alicia_body.tga", kMatRibon, ShaderType::Cloth}, // チョーカー
			{L"assets/models/Alicia/Texture/Alicia_face.tga", kMatSkin, ShaderType::Skin}, // 肌_顔
			{L"assets/models/Alicia/Texture/Alicia_face.tga", kMatEye, ShaderType::Eye}, // 白目
			{L"assets/models/Alicia/Texture/Alicia_face.tga", kMatSkin, ShaderType::Skin}, // まつ毛
			{L"assets/models/Alicia/Texture/Alicia_eye.tga", kMatEye, ShaderType::Eye}, // 瞳
			{L"assets/models/Alicia/Texture/Alicia_face.tga", kMatSkin, ShaderType::Skin},
			{L"assets/models/Alicia/Texture/Alicia_other.tga", kMatEmisive},
			{L"assets/models/Alicia/Texture/Alicia_other.tga", kMatEmisive},
			{L"assets/models/Alicia/Texture/Alicia_other.tga", kMatEmisive},
			{L"assets/models/Alicia/Texture/Alicia_other.tga", kMatEmisive},
			{L"assets/models/Alicia/Texture/Alicia_other.tga", kMatEmisive},
		};
	}

	Alicia::Alicia()
		: Model(L"assets/models/Alicia/Alicia_solid_Unity.FBX", false, true, true)
	{
		for (int i = 0; i < m_meshes.size(); i++)
		{
			if (i < std::size(kMeshConfig)) {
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
			auto path = kMeshConfig[i].texPath != nullptr
				? kMeshConfig[i].texPath
				: L">_< NotFound";
			auto mainTex = Texture2D::Get(path);

			if (!mainTex) {
				DebugLog("テクスチャ読み込み失敗: mesh[%zu] path=%ls\n", i, path);
				continue;
			}
			m_textures.emplace_back(mainTex);

			D3D12_CPU_DESCRIPTOR_HANDLE cpuHandle = heap->GetCPUDescriptorHandleForHeapStart();
			cpuHandle.ptr += (slotBegin + i * slotStride) * incrementSize;

			auto srvDesc = mainTex->ViewDesc();
			device->CreateShaderResourceView(mainTex->Resource(), &srvDesc, cpuHandle);
		}
	}
}
