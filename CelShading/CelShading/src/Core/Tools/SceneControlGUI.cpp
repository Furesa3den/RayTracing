#include "Core/Tools/SceneControlGUI.h"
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


	void SceneControlGUI::Draw(const SceneControlContext& ctx)
	{
		if (!m_visible) return;

		ImGui::SetNextWindowPos(ImVec2(10.0f, 10.0f), ImGuiCond_FirstUseEver);
		ImGui::SetNextWindowSizeConstraints(
			ImVec2(kWindwoWidth, 0.0f),
			ImVec2(kWindwoWidth, FLT_MAX));
		ImGui::SetNextWindowBgAlpha(0.65f);

		constexpr ImGuiWindowFlags flags =
			ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings;

		if(ImGui::Begin("Scene Control [F3: Toggle]", nullptr, flags)){
			DrawAnimationSection(ctx.animModel);

			if (ctx.models && ctx.modelCount > 0) {
				ImGui::Separator();
				DrawModelSection(ctx.models, ctx.modelCount);
			}

			if (ctx.spotCtrl) {
				ImGui::Separator();
				DrawSpotLightSection(*ctx.spotCtrl);
			}

			if (ctx.reflBlur) {
				ImGui::Separator();
				DrawReflectionBlurSection(*ctx.reflBlur);
			}

			if(ctx.passScales){
				ImGui::Separator();
				DrawPassScaleSection(*ctx.passScales);
			}
		}
		ImGui::End();
	}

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
			ImGui::TextDisabled("uses dedicated eye lighting constants.");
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

		ImGui::EndDisabled();
	}

	void SceneControlGUI::DrawPassScaleSection(PassScaleParams& scales){
		if (!ImGui::CollapsingHeader("Pass Resolution Scale")) return;

		if(ImGui::Button("Reset##PassScales", ImVec2(70.0f, 0.0f))){
			scales = PassScaleParams{};
		}

		DrawScaleCombo("Volumetric Fog", scales.volFogDownScale, 4);
		DrawScaleCombo("Reflection", scales.reflectionDownScale, 4);
		DrawScaleCombo("Bloom", scales.bloomDownScale, 4);
	}

	void SceneControlGUI::Toggle() { m_visible = !m_visible; }
	void SceneControlGUI::SetVisible(bool visible) { m_visible = visible; }
	bool SceneControlGUI::IsVisible() const { return m_visible; }
}