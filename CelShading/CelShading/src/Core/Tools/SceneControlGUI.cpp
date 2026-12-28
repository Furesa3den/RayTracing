#include "Core/Tools/SceneControlGUI.h"
#include "Graphics/ShaderTuning.h"
#include "Objects/Models/ModelBase.h"
#include "Objects/Models/VRMModel.h"
#include "Objects/Lights/SpotLightController.h"
#include "imgui.h"
#include <algorithm>
#include <cfloat>
#include <string>

namespace Tools{
	using namespace Objects::Lights;

	namespace {
		constexpr const char* kPresetNames[] = {
			"Static [1]",
			"LiveSweep [2]",
			"PartyColor [3]",
			"SoloFocus [4]",
		};

		constexpr const char* kAimModeNames[] = { "Fixed", "Sweep", "Orbit", };
		constexpr const char* kIntensityModeNames[] = { "Constant", "Pulse", "Strobe" };
		constexpr const char* kColorModeNames[] = { "Constant", "LerpTwoColor", "HueCycle" };

		constexpr const int kScaleValues[] = { 1, 2, 4, 8 };
		constexpr const char* kScaleLabels[] = { "1x", "1/2", "1/4", "1/8" };

		constexpr uint32_t ShaderBit(ShaderType type) {
			return 1u << static_cast<uint32_t>(type);
		}

		const char* ShaderTypeToString(ShaderType type) {
			switch (type) {
			case ShaderType::Default:  return "Default";
			case ShaderType::Emissive: return "Emissive";
			case ShaderType::Skin:     return "Skin";
			case ShaderType::Hair:     return "Hair";
			case ShaderType::Eye:      return "Eye";
			case ShaderType::Cloth:    return "Cloth";
			case ShaderType::Monitor:  return "Monitor";
			default:                   return "Unknown";
			}
		}

		std::string FormatShaderMask(uint32_t mask) {
			std::string out;
			for (uint32_t i = 0; i < static_cast<uint32_t>(ShaderType::Count); ++i) {
				if ((mask & (1u << i)) == 0) continue;
				if (!out.empty()) out += ", ";
				out += ShaderTypeToString(static_cast<ShaderType>(i));
			}
			return out.empty() ? "Default" : out;
		}

		bool DrawScaleCombo(const char* label, int& scaleValue, int optionCount){
			int currentIdx = 0;
			for(int i=0; i<optionCount; ++i){
				if(kScaleValues[i] == scaleValue){
					currentIdx = i;
					break;
				}
			}

			ImGui::SetNextItemWidth(160.0f);
			if(ImGui::Combo(label, &currentIdx, kScaleLabels, optionCount)){
				scaleValue = kScaleValues[currentIdx];
				return true;
			}
			return false;
		}
	}

	// =========================================================================
	//  タブ別エントリポイント
	// =========================================================================
	void SceneControlGUI::DrawModelAnimTab(const SceneControlContext& ctx) {
		DrawAnimationSection(ctx.animModel);

		if (ctx.models && ctx.modelCount > 0)
			DrawModelSection(ctx.models, ctx.modelCount);

		if (ctx.spotCtrl)
			DrawSpotLightSection(*ctx.spotCtrl);
	}

	void SceneControlGUI::DrawShaderTab(const SceneControlContext& ctx){
		if(!ctx.shaderTuning){
			ImGui::TextDisabled("Shader tuning is not available.");
			return;
		}
		DrawShaderTuningSection(*ctx.shaderTuning);
	}

	void SceneControlGUI::DrawPostProcessTab(const SceneControlContext& ctx){
		if (ctx.passScales)
			DrawPassScaleSection(*ctx.passScales);
		
		if (ctx.reflBlur)
			DrawReflectionBlurSection(*ctx.reflBlur);

		if (ctx.shaderTuning && ctx.postProcess)
			DrawEnvPostSection(*ctx.shaderTuning, *ctx.postProcess);
	}

	// =========================================================================
	//  Model / Anim タブ内セクション
	// =========================================================================
	void SceneControlGUI::DrawAnimationSection(Objects::ModelBase* animModel){
		if (!ImGui::CollapsingHeader("Animation", ImGuiTreeNodeFlags_DefaultOpen)) return;

		if(!animModel || !animModel->HasSkeleton()){
			ImGui::TextDisabled("No skeletal model active.");
			return;
		}

		if(!animModel->HasAnimation()){
			ImGui::TextDisabled("No animation clip loaded.");
			return;
		}

		const auto& clipName = animModel->GetAnimationName();
		ImGui::Text("Clip: %s", clipName.empty() ? "(Unnamed)" : clipName.c_str());

		// Play / Pause & Reset
		const bool paused = animModel->IsAnimPaused();
		if(ImGui::Button(paused ? "Play" : "Pause", ImVec2(80.0f, 0.0f)))
			animModel->SetAnimPaused(!paused);
		ImGui::SameLine();
		if(ImGui::Button("Reset", ImVec2(70.0f, 0.0f)))
			animModel->ResetAnimation();
		ImGui::SameLine();
		bool loop = animModel->IsAnimLoop();
		if(ImGui::Checkbox("Loop", &loop))
			animModel->SetAnimLoop(loop);

		// タイムラインシークバー(一時停止中もポーズが追従)
		float timeSec = animModel->GetAnimTimeSec();
		const float durationSec = animModel->GetAnimDurationSec();
		ImGui::SetNextItemWidth(220.0f);
		if (ImGui::SliderFloat("Time (s)", &timeSec, 0.0f, durationSec, "%.2f s"))
			animModel->SetAnimTimeSec(timeSec);
		ImGui::SameLine();
		ImGui::TextDisabled("/ %.2f", durationSec);

		// 再生速度
		float speed = animModel->GetAnimSpeed();
		ImGui::SetNextItemWidth(220.0f);
		if(ImGui::SliderFloat("Speed", &speed, 0.0f, 2.5f, "%.2fx"))
			animModel->SetAnimSpeed(speed);
		ImGui::SameLine();
		if (ImGui::SmallButton("1.0x##AnimSpeed"))
			animModel->SetAnimSpeed(1.0f);
	}

	void SceneControlGUI::DrawModelSection(Objects::ModelBase* const* models, size_t modelCount) {
		if (!ImGui::CollapsingHeader("Models", ImGuiTreeNodeFlags_DefaultOpen)) return;

		ImGui::PushStyleVar(ImGuiStyleVar_IndentSpacing, 14.0f);

		for (size_t m = 0; m < modelCount; ++m) {
			if (!models[m]) continue;
			ImGui::PushID(static_cast<int>(m));
			DrawModelNode(*models[m], m);
			ImGui::PopID();
		}

		ImGui::PopStyleVar();
	}

	void SceneControlGUI::DrawModelNode(Objects::ModelBase& model, size_t modelIndex) {
		const bool isVrm = model.AsVRMModel() != nullptr;
		const char* name = model.GetName().empty() ? "Unnamed" : model.GetName().c_str();

		// 1段目: モデル
		if (!ImGui::TreeNode(reinterpret_cast<void*>(modelIndex),
			"[%zu] %s%s", modelIndex, name, isVrm ? "[VRM]" : ""))
		{
			return;
		}

		// 2段目(A): マテリアル一覧
		DrawModelMaterialsNode(model);

		// 2段目(B): VRM揺れモノ設定
		if (auto* vrm = model.AsVRMModel()) {
			if (vrm->HasSpringBones()) {
				DrawVrmSpringBoneNode(*vrm);
			}
		}

		ImGui::TreePop();
	}

	void SceneControlGUI::DrawModelMaterialsNode(Objects::ModelBase& model) {
		const size_t slotCount = model.GetMaterialSlotCount();

		// 2段目: マテリアル一覧
		if (!ImGui::TreeNode("Materials", "Materials(%zu)", slotCount))return;

		if (ImGui::SmallButton("Reset All Materials"))
			model.ResetAllMaterialSlots();

		for (size_t s = 0; s < slotCount; ++s) {
			ImGui::PushID(static_cast<int>(s));
			DrawMaterialDetailNode(model, s);
			ImGui::PopID();
		}

		ImGui::TreePop();
	}

	void SceneControlGUI::DrawMaterialDetailNode(Objects::ModelBase& model, size_t slotIndex) {
		const auto& slot = model.GetMaterialSlot(slotIndex);
		const size_t meshCount = slot.meshIndices.size();
		const char* matName = slot.name.empty() ? "Material" : slot.name.c_str();

		// 3段目: マテリアル詳細
		if (!ImGui::TreeNode(
			reinterpret_cast<void*>(slotIndex),
			"%s (%zu %s)%s",
			matName,
			meshCount,
			meshCount == 1 ? "mesh" : "meshes",
			slot.userModified ? " *" : ""))
		{
			return;
		}

		const std::string shaderStr = FormatShaderMask(slot.shaderTypeMask);
		ImGui::TextDisabled("Shader: %s", shaderStr.c_str());

		ImGui::SameLine();

		if (ImGui::SmallButton("Reset")) {
			model.ResetMaterialSlot(slotIndex);
			ImGui::TreePop();
			return;
		}

		const uint32_t mask = slot.shaderTypeMask;
		constexpr uint32_t kSurfaceMask =
			ShaderBit(ShaderType::Default)
			| ShaderBit(ShaderType::Skin)
			| ShaderBit(ShaderType::Hair)
			| ShaderBit(ShaderType::Cloth)
			| ShaderBit(ShaderType::Monitor);
		constexpr uint32_t kWrapMask =
			ShaderBit(ShaderType::Default)
			| ShaderBit(ShaderType::Skin)
			| ShaderBit(ShaderType::Hair)
			| ShaderBit(ShaderType::Cloth);
		constexpr uint32_t kSheenMask =
			ShaderBit(ShaderType::Hair) |
			ShaderBit(ShaderType::Cloth);
		constexpr uint32_t kFabricMask =
			ShaderBit(ShaderType::Cloth);

		if (mask == ShaderBit(ShaderType::Eye)) {
			ImGui::TextDisabled("Edit in 'Shader Tuning > Eye'.");
			ImGui::TreePop();
			return;
		}

		MaterialParam edited = slot.param;
		bool changed = false;

		ImGui::PushItemWidth(-110.0f);

		// HDR発光色
		changed |= ImGui::ColorEdit3("Emissive", &edited.emissive.x,
			ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_Float);

		if ((mask & kSurfaceMask) != 0) {
			changed |= ImGui::SliderFloat("Roughness", &edited.roughness, 0.0f, 1.0f, "%.3f");
			changed |= ImGui::SliderFloat("Metallic", &edited.metallic, 0.0f, 1.0f, "%.3f");
			changed |= ImGui::SliderFloat("Specular", &edited.specularScale, 0.0f, 1.0f, "%.3f");
		}

		if ((mask & kWrapMask) != 0) {
			changed |= ImGui::SliderFloat("Wrap", &edited.wrap, 0.0f, 1.0f, "%.3f");
		}

		if ((mask & kSheenMask) != 0) {
			changed |= ImGui::SliderFloat("Sheen", &edited.sheen, 0.0f, 1.0f, "%.3f");
			changed |= ImGui::ColorEdit3("Sheen Color", &edited.sheenColor.x, ImGuiColorEditFlags_Float);

		}

		if ((mask & kFabricMask) != 0) {
			changed |= ImGui::SliderFloat("Fabric Freq", &edited.fabricFreq, 0.0f, 10000.0f, "%.0f");
		}

		ImGui::PopItemWidth();

		if (changed) {
			model.SetMaterialSlotParam(slotIndex, edited, true);
		}

		ImGui::TreePop();

	}

	void SceneControlGUI::DrawVrmSpringBoneNode(Objects::Models::VRMModel& vrmModel) {
		// 今後の揺れもの(SpringBone)パラメータ調整の実装ポイント
		// Materials と並列でモデル直下に展開される想定:
		//   if (!ImGui::TreeNode("SpringBone", "Spring Bone (%zu)", ...)) return;
		//   - 全体設定 (Enable / Gravity Scale / Wind / Reset Pose)
		//   - ボーングループ一覧 ＞ 詳細 (Stiffness / Gravity Power / Drag Force / Hit Radius)
		//   ImGui::TreePop();
	}

	void SceneControlGUI::DrawSpotLightSection(SpotLightController& spotCtrl){
		if (!ImGui::CollapsingHeader("SpotLight Animation", ImGuiTreeNodeFlags_DefaultOpen)) return;

		// プリセット選択
		int presetIdx = static_cast<int>(spotCtrl.GetCurrentPreset());
		ImGui::SetNextItemWidth(220.0f);
		if (ImGui::Combo("Preset", &presetIdx, kPresetNames, IM_ARRAYSIZE(kPresetNames)))
			spotCtrl.ApplyPreset(static_cast<StageLightPreset>(presetIdx));

		// 再生制御(Spaceキー)
		const bool paused = spotCtrl.IsPaused();
		if (ImGui::Button(paused ? "Play [Space]" : "Pause [Space]", ImVec2(115.0f, 0.0f)))
			spotCtrl.SetPaused(!paused);
		ImGui::SameLine();
		if(ImGui::Button("Reset Time", ImVec2(95.0f, 0.0f)))
			spotCtrl.ResetTime();
		ImGui::SameLine();
		ImGui::TextDisabled("%.1fs", spotCtrl.GetTime());

		// 時間倍率
		float timeScale = spotCtrl.GetTimeScale();
		ImGui::SetNextItemWidth(220.0f);
		if (ImGui::SliderFloat("Time Scale", &timeScale, 0.0f, 3.0f, "%.2fx"))
			spotCtrl.SetTimeScale(timeScale);
		ImGui::SameLine();
		if (ImGui::SmallButton("1.0x##LightSpeed"))
			spotCtrl.SetTimeScale(1.0f);

		// 個別ライトの詳細編集
		if(ImGui::TreeNode("Individual Light Settings")){
			ImGui::SetNextItemWidth(160.0f);
			ImGui::SliderInt("Light Index", &m_selectedLight, 0,
				static_cast<int>(SpotLightController::kMaxLights) - 1);

			const size_t idx = static_cast<size_t>(m_selectedLight);

			// 基準パラメータ
			SpotLightDesc desc = spotCtrl.GetBaseDesc(idx);
			bool descChanged = false;
			descChanged |= ImGui::DragFloat3("Position", &desc.position.x, 5.0f);
			descChanged |= ImGui::DragFloat3("Target", &desc.target.x, 2.0f);
			descChanged |= ImGui::ColorEdit3("Color (Lin)", &desc.color.x);
			descChanged |= ImGui::SliderFloat("Intensity", &desc.intensity, 0.0f, 1.5f, "%.2f");
			descChanged |= ImGui::SliderFloat("Inner Deg", &desc.innerDeg, 0.5f, 45.0f, "%.1f");
			descChanged |= ImGui::SliderFloat("Outer Deg", &desc.outerDeg, 1.0f, 60.0f, "%.1f");

			if(descChanged){
				// smoothstep(OuterCos, InnerCos, theta)の逆転を防ぐ
				if (desc.outerDeg <= desc.innerDeg + 0.1f)
					desc.outerDeg = desc.innerDeg + 0.1f;
				spotCtrl.SetBaseDesc(idx, desc);
			}

			ImGui::Separator();

			// アニメーショントラック(SpotAnimTrack)
			SpotAnimTrack track = spotCtrl.GetAnimTrack(idx);
			bool trackChanged = false;

			int aimMode = static_cast<int>(track.aimMode);
			if(ImGui::Combo("Aim Mode", &aimMode, kAimModeNames, IM_ARRAYSIZE(kAimModeNames))){
				track.aimMode = static_cast<SpotAimMode>(aimMode);
				trackChanged = true;
			}
			if(track.aimMode != SpotAimMode::Fixed){
				trackChanged |= ImGui::DragFloat3("Aim Amp", &track.aimAmp.x, 2.0f, 0.0f, 1000.0f);
				trackChanged |= ImGui::SliderFloat("Aim Speed", &track.aimSpeed, 0.0f, 5.0f, "%.2f");
			}

			int intMode = static_cast<int>(track.intensityMode);
			if(ImGui::Combo("Intensity Mode", &intMode, kIntensityModeNames, IM_ARRAYSIZE(kIntensityModeNames))){
				track.intensityMode = static_cast<SpotIntensityMode>(intMode);
				trackChanged = true;
			}
			if(track.intensityMode != SpotIntensityMode::Constant){
				trackChanged |= ImGui::SliderFloat("Min Scale", &track.minIntensityScale, 0.0f, 2.0f, "%.2f");
				trackChanged |= ImGui::SliderFloat("Max Scale", &track.maxIntensityScale, 0.0f, 2.5f, "%.2f");
				trackChanged |= ImGui::SliderFloat("Int Speed", &track.intensitySpeed, 0.0f, 10.0f, "%.2f");

				if (track.intensityMode == SpotIntensityMode::Strobe)
					trackChanged |= ImGui::SliderFloat("Strobe Duty", &track.strobeDuty, 0.05f, 0.95f, "%.2f");
			}

			int colMode = static_cast<int>(track.colorMode);
			if(ImGui::Combo("Color Mode", &colMode, kColorModeNames, IM_ARRAYSIZE(kColorModeNames))){
				track.colorMode = static_cast<SpotColorMode>(colMode);
				trackChanged = true;
			}
			if (track.colorMode == SpotColorMode::LerpTwoColor)
				trackChanged |= ImGui::ColorEdit3("Alt Color", &track.altColor.x);
			if (track.colorMode != SpotColorMode::Constant)
				trackChanged |= ImGui::SliderFloat("Color Speed", &track.colorSpeed, 0.0f, 2.0f, "%.2f");
			
			if (trackChanged) spotCtrl.SetAnimTrack(idx, track);

			ImGui::TreePop();
		}
	}

	// =========================================================================
	//  Shader タブ内セクション
	// =========================================================================
	void SceneControlGUI::DrawShaderTuningSection(ShaderTuningCB& tuning){
		if (!ImGui::CollapsingHeader("Shader Tuning")) return;

		if(ImGui::SmallButton("Reset All Shaders")){
			const SkyFogTuning keepSkyFog = tuning.SkyFog;
			tuning = ShaderTuningCB{};
			tuning.SkyFog = keepSkyFog;
		}

		ImGui::PushStyleVar(ImGuiStyleVar_IndentSpacing, 14.0f);
		DrawCommonLightingTuning(tuning);
		DrawSkinTuning(tuning);
		DrawHairTuning(tuning);
		DrawEyeTuning(tuning);
		DrawClothTuning(tuning);
		DrawMonitorTuning(tuning);
		ImGui::PopStyleVar();
	}

	void SceneControlGUI::DrawCommonLightingTuning(ShaderTuningCB& tuning) {
		if (!ImGui::TreeNode("Default / Common Lighting")) return;

		auto& t = tuning.Common;
		if (ImGui::SmallButton("Reset##Common")) t = CommonLightingTuning{};

		ImGui::PushItemWidth(-140.0f);
		ImGui::SliderFloat("Shininess Min", &t.specShininessMin, 1.0f, 64.0f, "%.1f");
		ImGui::SliderFloat("Shininess Max", &t.specShininessMax, 8.0f, 512.0f, "%.1f");
		if (t.specShininessMax < t.specShininessMin) t.specShininessMax = t.specShininessMin;
		ImGui::SliderFloat("Dielectric F0", &t.dielectricF0, 0.0f, 0.25f, "%.3f");
		ImGui::SliderFloat("Fresnel Power", &t.fresnelPower, 1.0f, 10.0f, "%.2f");

		ImGui::Separator();
		ImGui::SliderFloat("Refl Rough Max", &t.reflectRoughnessMax, 0.0f, 1.0f, "%.3f");
		ImGui::SliderFloat("Refl Eff Min", &t.reflectEffectiveMin, 0.0f, 0.1f, "%.4f");
		ImGui::SliderFloat("Shadow Bias", &t.shadowNormalBias, 0.001f, 0.5f, "%.3f");
		ImGui::SliderFloat("SubCam Exposure", &t.subCamExposure, 0.1f, 4.0f, "%.2f");
		ImGui::PopItemWidth();

		ImGui::TreePop();
	}

	void SceneControlGUI::DrawSkinTuning(ShaderTuningCB& tuning) {
		if (!ImGui::TreeNode("Skin")) return;

		auto& t = tuning.Skin;
		if (ImGui::SmallButton("Reset##Skin")) t = SkinTuning{};

		ImGui::PushItemWidth(-140.0f);
		ImGui::ColorEdit3("Shadow Ting", &t.shadowTint.x, ImGuiColorEditFlags_Float);
		ImGui::ColorEdit3("SSS Color", &t.sssColor.x, ImGuiColorEditFlags_Float);
		ImGui::SliderFloat("SSS Strength", &t.sssStrength, 0.0f, 2.0f, "%.2f");
		ImGui::SliderFloat("SSS Shadow Keep", &t.sssShadowKeep, 0.0f, 1.0f, "%.2f");
		ImGui::SliderFloat("Light Color Blend", &t.lightColorBlend, 0.0f, 1.0f, "%.2f");
		ImGui::PopItemWidth();

		ImGui::TreePop();
	}

	void SceneControlGUI::DrawHairTuning(ShaderTuningCB& tuning) {
		if (!ImGui::TreeNode("Hair")) return;

		auto& t = tuning.Hair;
		if (ImGui::SmallButton("Reset##Hair")) t = HairTuning{};

		bool worldDown = (t.useWorldDown != 0u);
		if (ImGui::Checkbox("Use World Down", &worldDown)) t.useWorldDown = worldDown ? 1u : 0u;
		ImGui::SameLine();
		bool alongV = (t.strandAlongV != 0u);
		if (ImGui::Checkbox("Strand Along V", &alongV)) t.strandAlongV = alongV ? 1u : 0u;

		ImGui::PushItemWidth(-140.0f);
		ImGui::SliderFloat("Spec Diff Suppress", &t.specDiffuseSuppress, 0.0f, 1.0f, "%.2f");

		if(ImGui::TreeNode("Strand Detail")){
			ImGui::SliderFloat("Detail Fade LOD", &t.detailFadeLod, 0.0f, 10.0f, "%.2f");
			ImGui::SliderFloat("Strand Freq", &t.strandFreq, 1.0f, 200.0f, "%.1f");
			ImGui::SliderFloat("Strand Fine Freq", &t.strandFineFreq, 10.0f, 500.0f, "%.1f");
			ImGui::SliderFloat("Strand Bump", &t.strandBump, 0.0f, 0.5f, "%.3f");
			ImGui::SliderFloat("Strand Albedo Amp", &t.strandAlbedoAmp, 0.0f, 0.25f, "%.2f");
			ImGui::SliderFloat("Crown Fade Start", &t.crownFadeStart, 0.0f, 0.99f, "%.2f");
			ImGui::SliderFloat("Crown Fade End", &t.crownFadeEnd, 0.01f, 1.0f, "%.2f");
			if (t.crownFadeEnd < t.crownFadeStart + 0.01f) t.crownFadeEnd = t.crownFadeStart + 0.01f;
			ImGui::TreePop();
		}

		if(ImGui::TreeNode("Primary Specular (1st)")){
			ImGui::ColorEdit3("Spec1 Color", &t.spec1Color.x, ImGuiColorEditFlags_Float);
			ImGui::SliderFloat("Spec1 Shift", &t.spec1Shift, -1.0f, 1.0f, "%.3f");
			ImGui::SliderFloat("Spec1 Exponent", &t.spec1Exponent, 1.0f, 300.0f, "%.1f");
			ImGui::SliderFloat("Spec1 Scale", &t.spec1Scale, 0.0f, 1.5f, "%.2f");
			ImGui::SliderFloat("Spec1 White Blend", &t.spec1WhiteBlend, 0.0f, 1.0f, "%.2f");
			ImGui::SliderFloat("Spec1 Cel Blend", &t.spec1CelBlend, 0.0f, 1.0f, "%.2f");
			ImGui::SliderFloat("Spec1 Cel Min", &t.spec1CelMin, 0.0f, 0.99f, "%.2f");
			ImGui::SliderFloat("Spec1 Cel Max", &t.spec1CelMax, 0.01f, 1.0f, "%.2f");
			if (t.spec1CelMax < t.spec1CelMin + 0.01f)t.spec1CelMax = t.spec1CelMin + 0.01f;
			ImGui::TreePop();
		}

		if(ImGui::TreeNode("Secondary Specular & Jitter")){
			ImGui::SliderFloat("Spec2 Shift", &t.spec2Shift, -1.0f, 1.0f, "%.3f");
			ImGui::SliderFloat("Spec2 Exponent", &t.spec2Exponent, 1.0f, 150.0f, "%.1f");
			ImGui::SliderFloat("Spec2 Scale", &t.spec2Scale, 0.0f, 1.5f, "%.2f");
			ImGui::SliderFloat("Spec2 Albedo Boost", &t.spec2AlbedoBoost, 0.0f, 2.5f, "%.2f");
			ImGui::SliderFloat("Jitter Freq", &t.jitterFreq, 0.0f, 150.0f, "%.1f");
			ImGui::SliderFloat("Jitter Amp", &t.jitterAmp, 0.0f, 0.4f, "%.3f");
			ImGui::SliderFloat("Spec Wrap Min", &t.specWrapMin, -1.0f, 0.99f, "%.2f");
			ImGui::SliderFloat("Spec Wrap Max", &t.specWrapMax, -0.99f, 1.0f, "%.2f");
			if (t.specWrapMax < t.specWrapMin + 0.01f) t.specWrapMax = t.specWrapMin + 0.01f;
			ImGui::TreePop();
		}

		if(ImGui::TreeNode("Rim Light")){
			ImGui::SliderFloat("Rim Power", &t.rimPower, 0.5f, 10.0f, "%.2f");
			ImGui::SliderFloat("Rim Strength", &t.rimStrength, 0.0f, 2.0f, "%.2f");
			ImGui::SliderFloat("Rim Backlight Min", &t.rimBacklightMin, 0.0f, 1.0f, "%.2f");
			ImGui::SliderFloat("Rim Wrap Min", &t.rimWrapMin, 0.0f, 1.0f, "%.2f");
			ImGui::SliderFloat("Rim Albedo Boost", &t.rimAlbedoBoost, 0.0f, 2.5f, "%.2f");
			ImGui::SliderFloat("Rim Color Blend", &t.rimColorBlend, 0.0f, 1.0f, "%.2f");
			ImGui::TreePop();
		}

		ImGui::PopItemWidth();
		ImGui::TreePop();
	}

	void SceneControlGUI::DrawEyeTuning(ShaderTuningCB& tuning) {
		if (!ImGui::TreeNode("Eye")) return;

		auto& t = tuning.Eye;
		if (ImGui::SmallButton("Reset##Eye")) t = EyeTuning{};

		ImGui::PushItemWidth(-140.0f);
		ImGui::SliderFloat("Light Color Blend", &t.lightColorBlend, 0.0f, 1.0f, "%.2f");
		ImGui::SliderFloat("Diffuse Wrap", &t.diffuseWrap, 0.0f, 2.0f, "%.2f");
		ImGui::SliderFloat("Light Scale", &t.lightScale, 0.0f, 2.0f, "%.2f");

		ImGui::Separator();
		ImGui::ColorEdit3("Lid Shadow Tint", &t.lidShadowTint.x, ImGuiColorEditFlags_Float);
		ImGui::SliderFloat("Lid Shadow Start", &t.lidShadowStart, -1.0f, 0.99f, "%.2f");
		ImGui::SliderFloat("Lid Shadow End", &t.lidShadowEnd, -0.99f, 1.0f, "%.2f");
		if (t.lidShadowEnd < t.lidShadowStart + 0.01f) t.lidShadowEnd = t.lidShadowStart + 0.01f;

		ImGui::Separator();
		ImGui::SliderFloat("Catchlight Exp", &t.catchlightExponent, 4.0f, 400.0f, "%.1f");
		ImGui::SliderFloat("Catchlight Edge Min", &t.catchlightEdgeMin, 0.0f, 0.99f, "%.2f");
		ImGui::SliderFloat("Catchlight Edge Max", &t.catchlightEdgeMax, 0.01f, 1.0f, "%.2f");
		if (t.catchlightEdgeMax < t.catchlightEdgeMin + 0.01f) t.catchlightEdgeMax = t.catchlightEdgeMin + 0.01f;
		ImGui::SliderFloat("Catchlight Strength", &t.catchlightStrength, 0.0f, 3.0f, "%.2f");
		ImGui::SliderFloat("Catchlight Color Mix", &t.catchlightColorMix, 0.0f, 1.0f, "%.2f");
		ImGui::SliderFloat("Catchlight Lid Atten", &t.catchlightLidAtten, 0.0f, 1.0f, "%.2f");
		ImGui::SliderFloat("Catchlight Max Lum", &t.catchlightMaxLum, 0.0f, 3.0f, "%.2f");
		ImGui::PopItemWidth();

		ImGui::TreePop();
	}

	void SceneControlGUI::DrawClothTuning(ShaderTuningCB& tuning) {
		if (!ImGui::TreeNode("Cloth / Fabric")) return;

		auto& t = tuning.Cloth;
		if (ImGui::SmallButton("Reset##Cloth")) t = ClothTuning{};

		ImGui::PushItemWidth(-140.0f);
		ImGui::SliderFloat("Weave Fade LOD", &t.weaveFadeEndLod, 0.0f, 10.0f, "%.2f");
		ImGui::SliderFloat("Weave Bump", &t.weaveBumpStrength, 0.0f, 0.5f, "%.3f");
		ImGui::SliderFloat("Weave Albedo Amp", &t.weaveAlbedoAmp, 0.0f, 0.2f, "%.3f");
		ImGui::SliderFloat("Delight Gamma", &t.delightGamma, 0.4f, 1.5f, "%.2f");
		ImGui::SliderFloat("Delight Blend", &t.delightBlend, 0.0f, 1.0f, "%.2f");

		ImGui::Separator();
		ImGui::SliderFloat("Sheen Rim Power", &t.sheenRimPower, 0.5f, 10.0f, "%.2f");
		ImGui::SliderFloat("Sheen Dark Base", &t.sheenDarkBase, 0.0f, 1.0f, "%.2f");
		ImGui::SliderFloat("Sheen Albedo Lift", &t.sheenAlbedoLift, 0.0f, 0.5f, "%.3f");
		ImGui::SliderFloat("Sheen Tint Blend", &t.sheenTintBlend, 0.0f, 1.0f, "%.2f");
		ImGui::SliderFloat("Amb Sheen Power", &t.ambientSheenPower, 0.5f, 10.0f, "%.2f");
		ImGui::SliderFloat("Amb Sheen Scale", &t.ambientSheenScale, 0.0f, 2.0f, "%.2f");
		ImGui::SliderFloat("Shadow Bounce", &t.shadowBounce, 0.0f, 1.0f, "%.2f");
		ImGui::PopItemWidth();

		ImGui::TreePop();
	}

	void SceneControlGUI::DrawMonitorTuning(ShaderTuningCB& tuning) {
		if (!ImGui::TreeNode("Monitor")) return;

		auto& t = tuning.Monitor;
		if (ImGui::SmallButton("Reset##Monitor")) t = MonitorTuning{};

		ImGui::PushItemWidth(-140.0f);
		ImGui::SliderFloat("LED Texel Step", &t.ledTexelStep, 1.0f, 32.0f, "%.1f");
		ImGui::SliderFloat("LED Radius", &t.ledRadius, 0.05f, 0.50f, "%.3f");
		ImGui::SliderFloat("LED Softness", &t.ledSoftness, 0.005f, 0.25f, "%.3f");
		ImGui::SliderFloat("LED Darken", &t.ledDarken, 0.0f, 1.0f, "%.2f");
		ImGui::SliderFloat("LED Core Boost", &t.ledCoreBoost, 0.0f, 1.5f, "%.2f");
		ImGui::SliderFloat("LED Fade LOD", &t.ledFadeEndLod, 0.0f, 8.0f, "%.2f");
		ImGui::SliderFloat("LED Snap Width", &t.ledSnapBlendWidth, 0.01f, 1.0f, "%.2f");

		ImGui::Separator();
		ImGui::SliderFloat("Scanline Count", &t.scanlineCount, 10.0f, 600.0f, "%.0f");
		ImGui::SliderFloat("Scanline Strength", &t.scanlineStrength, 0.0f, 1.0f, "%.2f");
		ImGui::SliderFloat("Scanline Fade LOD", &t.scanlineFadeEndLod, 0.0f, 8.0f, "%.2f");

		ImGui::Separator();
		ImGui::SliderFloat("Scroll Speed", &t.scrollSpeed, -2.0f, 2.0f, "%.2f");
		ImGui::SliderFloat("Scroll Width", &t.scrollWidth, 0.01f, 0.50f, "%.2f");
		ImGui::SliderFloat("Scroll Boost", &t.scrollBoost, 0.0f, 1.0f, "%.2f");
		ImGui::PopItemWidth();

		ImGui::TreePop();
	}

	// =========================================================================
	//  Post Process タブ内セクション
	// =========================================================================
	void SceneControlGUI::DrawPassScaleSection(PassScaleParams& scales) {
		if (!ImGui::CollapsingHeader("Pass Resolution Scale")) return;

		if (ImGui::Button("Reset##PassScales", ImVec2(70.0f, 0.0f))) {
			scales = PassScaleParams{};
		}

		DrawScaleCombo("Volumetric Fog##Scales", scales.volFogDownScale, 4);
		DrawScaleCombo("Reflection", scales.reflectionDownScale, 4);
		DrawScaleCombo("Bloom", scales.bloomDownScale, 4);
	}

	void SceneControlGUI::DrawReflectionBlurSection(ReflectionBlurParams& reflBlur){
		if (!ImGui::CollapsingHeader("Reflection Blur")) return;

		ImGui::Checkbox("Enable Blur", &reflBlur.enabled);
		ImGui::SameLine();
		if(ImGui::Button("Reset##ReflBlur", ImVec2(70.0f, 0.0f))){
			reflBlur = ReflectionBlurParams{};
		}

		ImGui::BeginDisabled(!reflBlur.enabled);

		ImGui::SetNextItemWidth(190.0f);
		ImGui::SliderFloat("Blur Scale", &reflBlur.blurScale, 0.0f, 3.0f, "%.2f");

		ImGui::SetNextItemWidth(190.0f);
		ImGui::SliderFloat("Max Radius", &reflBlur.maxRadiusPx, 0.0f, 48.0f, "%.1f px");

		ImGui::SetNextItemWidth(190.0f);
		ImGui::SliderFloat("Normal Thresh", &reflBlur.normalThreshold, 0.50f, 0.995f, "%.3f");

		ImGui::SetNextItemWidth(190.0f);
		ImGui::SliderFloat("Depth Thresh", &reflBlur.depthThreshold, 0.005f, 0.25f, "%.3f");

		ImGui::SetNextItemWidth(190.0f);
		ImGui::SliderFloat("Roughness Scale", &reflBlur.roughnessScale, 0.5f, 10.0f, "%.2f");

		ImGui::SetNextItemWidth(190.0f);
		ImGui::SliderFloat("Roughness Sigma", &reflBlur.roughnessSigma, 0.01f, 0.50f, "%.3f");

		ImGui::EndDisabled();
	}

	void SceneControlGUI::DrawEnvPostSection(ShaderTuningCB& tuning, PostProcessTuning& post) {
		if (!ImGui::CollapsingHeader("Environment & Post Process")) return;

		if (ImGui::SmallButton("Reset All Env & Post")) {
			tuning.SkyFog = SkyFogTuning{};
			post = PostProcessTuning{};
		}

		auto& sf = tuning.SkyFog;
		ImGui::PushStyleVar(ImGuiStyleVar_IndentSpacing, 14.0f);
		ImGui::PushItemWidth(-140.0f);

		if (ImGui::TreeNode("Ambient & Sky")) {
			if (ImGui::SmallButton("Reset##AmbSky")) {
				post.ambientColor = PostProcessTuning{}.ambientColor;
				sf.skyHorizonColor = SkyFogTuning{}.skyHorizonColor;
				sf.skyZenithColor = SkyFogTuning{}.skyZenithColor;
			}
			ImGui::ColorEdit3("Ambient Color", &post.ambientColor.x, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR);
			ImGui::ColorEdit3("Sky Horizon", &sf.skyHorizonColor.x, ImGuiColorEditFlags_Float);
			ImGui::ColorEdit3("Sky Zenith", &sf.skyZenithColor.x, ImGuiColorEditFlags_Float);
			ImGui::TreePop();
		}

		if (ImGui::TreeNode("Distance / Height Fog")) {
			if (ImGui::SmallButton("Reset##DistFog")) {
				const SkyFogTuning def{};
				sf.fogColor = def.fogColor;
				sf.fogMaxOpacity = def.fogMaxOpacity;
				sf.fogStartDistance = def.fogStartDistance;
				sf.fogDensity = def.fogDensity;
				sf.fogHeightBase = def.fogHeightBase;
				sf.fogHeightFalloff = def.fogHeightFalloff;
				sf.fogHeightDensity = def.fogHeightDensity;
				sf.fogSkyHeightMax = def.fogSkyHeightMax;
			}
			ImGui::ColorEdit3("Fog Color", &sf.fogColor.x, ImGuiColorEditFlags_Float);
			ImGui::SliderFloat("Max Opacity", &sf.fogMaxOpacity, 0.0f, 1.0f, "%.2f");
			ImGui::SliderFloat("Start Distance", &sf.fogStartDistance, 0.0f, 2000.0f, "%.0f");
			ImGui::SliderFloat("Density", &sf.fogDensity, 0.0f, 0.005f, "%.5f", ImGuiSliderFlags_Logarithmic);
			ImGui::SliderFloat("Height Base", &sf.fogHeightBase, -500.0f, 500.0f, "%.1f");
			ImGui::SliderFloat("Height Falloff", &sf.fogHeightFalloff, 0.0f, 0.05f, "%.4f", ImGuiSliderFlags_Logarithmic);
			ImGui::SliderFloat("Height Density", &sf.fogHeightDensity, 0.0f, 0.01f, "%.5f", ImGuiSliderFlags_Logarithmic);
			ImGui::SliderFloat("Sky Height Max", &sf.fogSkyHeightMax, 0.01f, 1.0f, "%.2f");
			ImGui::TreePop();
		}

		if (ImGui::TreeNode("Volumetric Fog##Env")) {
			if (ImGui::SmallButton("Reset##VolFog")) {
				const SkyFogTuning def{};
				sf.volFogStepCount = def.volFogStepCount;
				sf.volFogStartDistance = def.volFogStartDistance;
				sf.volFogMaxDistance = def.volFogMaxDistance;
				sf.volFogDensity = def.volFogDensity;
				sf.volFogExtinctionScale = def.volFogExtinctionScale;
				sf.volFogScatterStrength = def.volFogScatterStrength;
				sf.volFogAnisotropy = def.volFogAnisotropy;
				sf.volFogIsoBlend = def.volFogIsoBlend;
				sf.volFogHeightFalloff = def.volFogHeightFalloff;
				sf.volFogMinStepLength = def.volFogMinStepLength;
			}
			int steps = static_cast<int>(sf.volFogStepCount);
			if (ImGui::SliderInt("Step Count", &steps, 1, 32)) {
				sf.volFogStepCount = static_cast<uint32_t>(steps);
			}
			ImGui::SliderFloat("Start Dist", &sf.volFogStartDistance, 0.0f, 500.0f, "%.1f");
			ImGui::SliderFloat("Max Dist", &sf.volFogMaxDistance, 100.0f, 5000.0f, "%.0f");
			ImGui::SliderFloat("Vol Density", &sf.volFogDensity, 0.0f, 0.01f, "%.5f", ImGuiSliderFlags_Logarithmic);
			ImGui::SliderFloat("Extinction Scale", &sf.volFogExtinctionScale, 0.0f, 3.0f, "%.2f");
			ImGui::SliderFloat("Scatter Strength", &sf.volFogScatterStrength, 0.0f, 30.0f, "%.2f");
			ImGui::SliderFloat("Anisotropy (g)", &sf.volFogAnisotropy, -0.95f, 0.95f, "%.2f");
			ImGui::SliderFloat("Iso Blend", &sf.volFogIsoBlend, 0.0f, 1.0f, "%.2f");
			ImGui::SliderFloat("Height Falloff##Vol", &sf.volFogHeightFalloff, 0.0f, 0.02f, "%.4f", ImGuiSliderFlags_Logarithmic);
			ImGui::SliderFloat("Min Step Length", &sf.volFogMinStepLength, 5.0f, 300.0f, "%.1f");
			ImGui::TreePop();
		}

		if (ImGui::TreeNode("Bloom")) {
			if (ImGui::SmallButton("Reset##Bloom")) {
				const PostProcessTuning def{};
				post.bloomThreshold = def.bloomThreshold;
				post.bloomKnee = def.bloomKnee;
				post.bloomSpread = def.bloomSpread;
				post.bloomIntensity = def.bloomIntensity;
			}
			ImGui::SliderFloat("Threshold", &post.bloomThreshold, 0.0f, 5.0f, "%.2f");
			ImGui::SliderFloat("Knee", &post.bloomKnee, 0.0f, 2.0f, "%.2f");
			ImGui::SliderFloat("Spread", &post.bloomSpread, 0.25f, 5.0f, "%.2f");
			ImGui::SliderFloat("Intensity", &post.bloomIntensity, 0.0f, 3.0f, "%.2f");
			ImGui::TreePop();
		}

		if (ImGui::TreeNode("Composite / Tonemap")) {
			if (ImGui::SmallButton("Reset##Composite")) {
				const PostProcessTuning def{};
				post.tonemapExposure = def.tonemapExposure;
				post.bilateralDepthSigma = def.bilateralDepthSigma;
				post.bilateralSpatialSigma = def.bilateralSpatialSigma;
			}
			ImGui::SliderFloat("Exposure", &post.tonemapExposure, 0.1f, 4.0f, "%.2f");
			ImGui::SliderFloat("Depth Sigma", &post.bilateralDepthSigma, 0.002f, 0.20f, "%.4f", ImGuiSliderFlags_Logarithmic);
			ImGui::SliderFloat("Spatial Sigma", &post.bilateralSpatialSigma, 0.25f, 4.0f, "%.2f");
			ImGui::TreePop();
		}

		ImGui::PopItemWidth();
		ImGui::PopStyleVar();
	}

}