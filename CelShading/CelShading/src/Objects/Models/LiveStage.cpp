#include "Objects/Models/LiveStage.h"

#include "Core/App.h"
#include "Core/Engine.h"
#include "Graphics/Texture2D.h"

namespace Objects::Models
{
	namespace
	{
		constexpr MaterialPreset kMatStageMain = {
			"StageMain",
			{
				.emissive = {0.0f, 0.0f, 0.0f},
				.roughness = 0.35f,
				.metallic = 0.5f,
				.specularScale = 0.30f,
				.sheen = 0.0f,
				.wrap = 0.0f,
				.sheenColor = {0.0f, 0.0f, 0.0f},
				.fabricFreq = 0.0f
			}
		};

		constexpr MaterialPreset kMatStageSub = {
			"StageSub",
			{
				.emissive = { 0.0f, 0.0f, 0.0f },
				.roughness = 0.15f,
				.metallic = 0.5f,
				.specularScale = 0.00f,
				.sheen = 0.0f,
				.wrap = 0.0f,
				.sheenColor = { 0.0f, 0.0f, 0.0f },
				.fabricFreq = 0.0f
			}
		};

		constexpr MaterialPreset kMatIron = {
			"Iron",
			{
				.emissive = { 0.0f, 0.0f, 0.0f },
				.roughness = 0.15f,
				.metallic = 0.35f,
				.specularScale = 0.00f,
				.sheen = 0.0f,
				.wrap = 0.0f,
				.sheenColor = { 0.0f, 0.0f, 0.0f },
				.fabricFreq = 0.0f
			}
		};

		constexpr MaterialPreset kMatStickLight = {
			"StickLight",
			{
				.emissive = {0.1f, 0.5f, 0.1f},
				.roughness = 0.15f,
				.metallic = 0.3f,
				.specularScale = 0.1f,
				.sheen = 0.0f,
				.wrap = 0.0f,
				.sheenColor = {0.0f, 0.0f, 0.0f},
				.fabricFreq = 0.0f
			}
		};

		constexpr MaterialPreset kMatScreen = {
			"Screen",
			{
				.emissive = {1.2f, 1.2f, 1.2f},
				.roughness = 0.15f,
				.metallic = 0.0f,
				.specularScale = 0.15f,
				.sheen = 0.0f,
				.wrap = 0.0f,
				.sheenColor = {0.0f, 0.0f, 0.0f},
				.fabricFreq = 0.0f
			}
		};

		constexpr MaterialPreset kMatSticker = {
			"Sticker",
			{
				.emissive = {0.0f, 0.0f, 0.0f},
				.roughness = 0.15f,
				.metallic = 0.3f,
				.specularScale = 0.1f,
				.sheen = 0.0f,
				.wrap = 0.0f,
				.sheenColor = {0.0f, 0.0f, 0.0f},
				.fabricFreq = 0.0f
			}
		};

		constexpr MaterialPreset kMatStageLight = {
			"StageLight",
			{
				.emissive = {0.0f, 1.3f, 1.3f},
				.roughness = 0.15f,
				.metallic = 0.3f,
				.specularScale = 0.1f,
				.sheen = 0.0f,
				.wrap = 0.0f,
				.sheenColor = {0.0f, 0.0f, 0.0f},
				.fabricFreq = 0.0f
			}
		};

		constexpr MaterialPreset kMatSpotLight = {
			"SpotLight",
			{
				.emissive = { 1.5f, 1.5f, 1.5f },
				.roughness = 0.15f,
				.metallic = 0.3f,
				.specularScale = 0.1f,
				.sheen = 0.0f,
				.wrap = 0.0f,
				.sheenColor = { 0.0f, 0.0f, 0.0f },
				.fabricFreq = 0.0f
			}
		};

		constexpr MeshConfig kMeshConfig[] = {
			{L"assets/models/LiveStage/Texture/Tex_A_Main.jpg", kMatStageMain },
			{L"assets/models/LiveStage/Texture/Tex_A_Main.jpg", kMatIron },
			{L"assets/models/LiveStage/Texture/Tex_C01_ScreenBack.jpg", kMatScreen, ShaderType::Monitor},
			{L"assets/models/LiveStage/Texture/Tex_A_Main.jpg", kMatStageSub },
			{L"assets/models/LiveStage/Texture/Tex_C03_ScreenFront02.jpg", kMatScreen, ShaderType::Monitor },
			{L"assets/models/LiveStage/Texture/Tex_C02_ScreenFront01.jpg", kMatScreen, ShaderType::Monitor },
			{L"assets/models/LiveStage/Texture/Tex_C04_ScreenCelling.jpg", kMatScreen, ShaderType::Monitor },
			{L"assets/models/LiveStage/Texture/Tex_A_Main.jpg", kMatStageSub },
			{L"assets/models/LiveStage/Texture/Tex_D_Light.jpg", kMatStickLight, ShaderType::Emissive },
			{ L"assets/models/LiveStage/Texture/Tex_C05_StickerCelling.jpg", kMatSticker },
			{ L"assets/models/LiveStage/Texture/Tex_C06_StickerStage.jpg", kMatSticker },
			{ L"assets/models/LiveStage/Texture/Tex_D_Light.jpg", kMatStageLight, ShaderType::Emissive },
			{ L"assets/models/LiveStage/Texture/Tex_D_Light.jpg", kMatStageLight, ShaderType::Emissive },
			{ L"assets/models/LiveStage/Texture/Tex_D_Light.jpg", kMatStageLight, ShaderType::Emissive },
			{ L"assets/models/LiveStage/Texture/Tex_D_Light.jpg", kMatSpotLight, ShaderType::Emissive },
		};
	}


	LiveStage::LiveStage()
		: Model(L"assets/models/LiveStage/LiveStage.fbx", false, true, true)
	{
		ApplyMeshConfigs(kMeshConfig, std::size(kMeshConfig), kMatStageSub, ShaderType::Default);
	}

	void LiveStage::LoadMaterial(
		ComPtr<ID3D12DescriptorHeap>& heap,
		UINT incrementSize,
		UINT slotBegin,
		UINT slotStride)
	{
		auto device = g_Engine->Device();

		for (size_t i = 0; i < m_meshes.size() && i<std::size(kMeshConfig); i++)
		{
			auto mainTex = Texture2D::Get(kMeshConfig[i].texPath);
			if (!mainTex)
			{
				DebugLog("テクスチャ読み込み失敗: mesh[%zu] path=%ls\n", i, kMeshConfig[i].texPath);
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
