#pragma once
#include "Graphics/Material.h"
#include <array>

namespace RTShaders
{
	// ── コンパイル済みシェーダーのパス ──────────────────────────────────────
#ifdef _DEBUG
#define RT_SHADER_DIR L"../x64/Debug/Shaders/"
#else
#define RT_SHADER_DIR L"../x64/Release/Shaders/"
#endif
	inline constexpr const wchar_t* kRayGenCso = RT_SHADER_DIR L"RayGen.cso";
	inline constexpr const wchar_t* kMissCso = RT_SHADER_DIR L"Miss.cso";
	inline constexpr const wchar_t* kClosestHitCso = RT_SHADER_DIR L"ClosestHit.cso";
	inline constexpr const wchar_t* kCompositeVolFogCso = RT_SHADER_DIR L"CompositeVolFogCS.cso";
	inline constexpr const wchar_t* kReflBlurHCso = RT_SHADER_DIR L"ReflectionBlurHCS.cso";
	inline constexpr const wchar_t* kReflBlurVCso = RT_SHADER_DIR L"ReflectionBlurVCS.cso";
	inline constexpr const wchar_t* kBloomExtractCso = RT_SHADER_DIR L"BloomExtractCS.cso";
	inline constexpr const wchar_t* kBloomBlurCso = RT_SHADER_DIR L"BloomBlurCS.cso";
	inline constexpr const wchar_t* kSkinningCso = RT_SHADER_DIR L"SkinningCS.cso";

#undef RT_SHADER_DIR

	// ── RayGen / Miss エントリポイント名 ────────────────────────────────────
	inline constexpr const wchar_t* kRayGenName = L"RayGen";
	inline constexpr const wchar_t* kRayGenVolFogName = L"RayGen_VolFog";
	inline constexpr const wchar_t* kRayGenSubCamName = L"RayGen_SubCamera";
	inline constexpr const wchar_t* kMissName = L"Miss";
	inline constexpr const wchar_t* kShadowMissName = L"ShadowMiss";

	// ── HitGroup 定義テーブル（ShaderType の定義順と 1対1 で対応） ──────────
	struct HitGroupEntry
	{
		ShaderType type;
		const wchar_t* hitGroupName;
		const wchar_t* closestHitName;
	};

	inline constexpr std::array<HitGroupEntry, static_cast<size_t>(ShaderType::Count)> kHitGroups = {
		{
			{ShaderType::Default, L"HitGroup", L"ClosestHit"},
			{ShaderType::Emissive, L"HitGroup_Emissive", L"ClosestHit_Emissive"},
			{ShaderType::Skin, L"HitGroup_Skin", L"ClosestHit_Skin"},
			{ShaderType::Hair, L"HitGroup_Hair", L"ClosestHit_Hair"},
			{ShaderType::Eye, L"HitGroup_Eye", L"ClosestHit_Eye"},
			{ShaderType::Cloth, L"HitGroup_Cloth", L"ClosestHit_Cloth"},
			{ShaderType::Monitor, L"HitGroup_Monitor", L"ClosestHit_Monitor"},
		}
	};
}
