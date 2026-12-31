#include "Objects/Models/VRMModel.h"
#include "Objects/Models/VRMAnimationLoader.h"
#include "Objects/Models/VRMSpringBone.h"

#include <algorithm>
#include <cwctype>
#include <filesystem>

namespace Objects::Models {
	namespace
	{
		constexpr MaterialPreset kMatSkin = {
			"Skin",
			{
				.emissive = { 0.0f, 0.0f, 0.0f },
				.roughness = 0.65f,
				.metallic = 0.0f,
				.specularScale = 0.15f,
				.sheen = 0.0f,
				.wrap = 0.75f,
				.sheenColor = { 0.0f, 0.0f, 0.0f },
				.fabricFreq = 0.0f
			}
		};

		constexpr MaterialPreset kMatEye = {
			"Eye",
			{
				.emissive = { 0.0f, 0.0f, 0.0f },
				.roughness = 0.65f,
				.metallic = 0.0f,
				.specularScale = 0.15f,
				.sheen = 0.0f,
				.wrap = 0.15f,
				.sheenColor = { 0.0f, 0.0f, 0.0f },
				.fabricFreq = 0.0f
			}
		};

		constexpr MaterialPreset kMatHair = {
			"Hair",
			{
				.emissive = { 0.0f, 0.0f, 0.0f },
				.roughness = 0.35f,
				.metallic = 0.05f,
				.specularScale = 0.35f,
				.sheen = 0.05f,
				.wrap = 0.20f,
				.sheenColor = { 1.0f, 0.85f, 0.65f },
				.fabricFreq = 0.0f
			}
		};

		constexpr MaterialPreset kMatClothing = {
			"Clothing",
			{
				.emissive = { 0.0f, 0.0f, 0.0f },
				.roughness = 0.85f,
				.metallic = 0.00f,
				.specularScale = 0.02f,
				.sheen = 0.12f,
				.wrap = 0.65f,
				.sheenColor = { 1.0f, 1.0f, 1.0f },
				.fabricFreq = 500.0f
			}
		};

		constexpr MaterialPreset kMatRibon = {
			"Ribon",
			{
				.emissive = { 0.0f, 0.0f, 0.0f },
				.roughness = 0.600f,
				.metallic = 0.010f,
				.specularScale = 0.02f,
				.sheen = 0.85f,
				.wrap = 0.0f,
				.sheenColor = { 1.0f, 1.0f, 1.0f },
				.fabricFreq = 800.0f
			}
		};

		constexpr MeshConfig kAliciaMeshConfig[] = {
			{ L"肌・上半身",
				kMatSkin, ShaderType::Skin },
			{ L"ハーネス",
				kMatClothing, ShaderType::Cloth },
			{ L"ワンピース上部",
				kMatClothing, ShaderType::Cloth },
			{ L"肌・下半身・靴",
				kMatSkin, ShaderType::Skin },
			{ L"ニーハイ",
				kMatClothing, ShaderType::Cloth },
			{ L"ワンピース下部",
				kMatClothing, ShaderType::Cloth },
			{ L"ワンピーススカート内側",
				kMatClothing, ShaderType::Cloth },
			{ L"ワンピース外スカート内側",
				kMatClothing, ShaderType::Cloth },
			{ L"ワンピースリボン",
				kMatClothing, ShaderType::Cloth },
			{ L"瞳",
				kMatEye, ShaderType::Eye },
			{ L"肌・顔",
				kMatSkin, ShaderType::Skin },
			{ L"白目",
				kMatEye, ShaderType::Eye },
			{ L"まつ毛",
				kMatHair },
			{ L"髪",
				kMatHair, ShaderType::Hair },
			{ L"前髪",
				kMatHair, ShaderType::Hair },
			{ L"リボン",
				kMatRibon, ShaderType::Cloth },
			{ L"頭皮(髪)",
				kMatHair, ShaderType::Hair },
			{ L"チョーカー",
				kMatRibon, ShaderType::Cloth },
			{ L"",
				kMatEmisive },
			{ L"",
				kMatEmisive },
		};
	}


	VRMModel::VRMModel(const wchar_t* filePath, bool loadBones)
		: ModelBase(filePath, false, true, loadBones)
	{
		ApplyMeshConfigs(kAliciaMeshConfig, std::size(kAliciaMeshConfig), kMatSkin, ShaderType::Default);

		if (HasSkeleton()) {
			auto springBone = std::make_unique<VRMSpringBone>();
			if (springBone->LoadFromVRM(filePath, m_skeleton)) {
				m_springBone = std::move(springBone);
			}
		}
	}

	VRMModel::~VRMModel() = default;

	bool VRMModel::HasSpringBones() const {
		return m_springBone && m_springBone->HasSprings();
	}

	VRMSpringBone* VRMModel::GetSpringBone() {
		return m_springBone.get();
	}

	const VRMSpringBone* VRMModel::GetSpringBone() const {
		return m_springBone.get();
	}

	bool VRMModel::LoadAnimationClip(const wchar_t* filePath, AnimationClip& outClip)
	{
		std::wstring ext = std::filesystem::path(filePath).extension().wstring();
		std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);

		if (ext == L".vrma") {
			// VRMA はヒューマノイドボーン経由でこのモデルのスケルトンへリターゲットする
			return VRMAnimationLoader::Load(filePath, modelFile, m_skeleton, outClip);
		}
		return ModelBase::LoadAnimationClip(filePath, outClip);
	}

	void VRMModel::PostEvaluatePose(
		float deltaTime,
		std::vector<DirectX::XMMATRIX>& localTransforms,
		std::vector<DirectX::XMMATRIX>& globalTransforms)
	{
		if (!m_springBone) return;
		m_springBone->Update(
			deltaTime,
			m_skeleton,
			localTransforms,
			globalTransforms,
			ComputeWorldToModelRotation());
	}

	bool VRMModel::NeedsPoseUpdate() const
	{
		return m_springBone && m_springBone->NeedsUpdate();
	}

	void VRMModel::OnAnimationReset()
	{
		if (m_springBone) {
			m_springBone->ResetPose();
		}
	}
}