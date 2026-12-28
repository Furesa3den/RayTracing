#pragma once
#include <cstddef>

struct ShaderTuningCB;
struct PostProcessTuning;

namespace Objects{
	class ModelBase;
	namespace Models { class VRMModel; }
	namespace Lights { class SpotLightController; }
}

namespace Tools{
	struct ReflectionBlurParams
	{
		bool enabled = true;
		float blurScale = 1.5f; // ぼかし幅の全体倍率
		float maxRadiusPx = 36.0f; // フル解像度換算の最大ぼかし半径[px]
		float normalThreshold = 0.90f; // 法線バイラテラル下限
		float depthThreshold = 0.20f; // 相対深度差の許容上限
		float roughnessScale = 4.0f; // roughness=0.5で最大係数1.0となるスケール
		float roughnessSigma = 0.12f; // roughness差のバイラテラル許容幅
	};

	struct PassScaleParams
	{
		int volFogDownScale = 4;
		int reflectionDownScale = 1;
		int bloomDownScale = 4;

		bool operator==(const PassScaleParams&) const = default;
	};

	struct SceneControlContext
	{
		Objects::ModelBase* const* models = nullptr;
		size_t modelCount = 0;
		Objects::ModelBase* animModel = nullptr;
		Objects::Lights::SpotLightController* spotCtrl = nullptr;
		ShaderTuningCB* shaderTuning = nullptr;
		PostProcessTuning* postProcess = nullptr;
		ReflectionBlurParams* reflBlur = nullptr;
		PassScaleParams* passScales = nullptr;
	};

	class SceneControlGUI {
	public:
		// 各タブの中身を描画する
		void DrawModelAnimTab(const SceneControlContext& ctx);
		void DrawShaderTab(const SceneControlContext& ctx);
		void DrawPostProcessTab(const SceneControlContext& ctx);

	private:
		void DrawAnimationSection(Objects::ModelBase* animModel);

		// モデル階層(モデル>マテリアル一覧/VRM揺れモノ>詳細)
		void DrawModelSection(Objects::ModelBase* const* models, size_t modelCount);
		void DrawModelNode(Objects::ModelBase& model, size_t modelIndex);
		void DrawModelMaterialsNode(Objects::ModelBase& model);
		void DrawMaterialDetailNode(Objects::ModelBase& model, size_t slotIndex);
		void DrawVrmSpringBoneNode(Objects::Models::VRMModel& vrmModel);

		void DrawSpotLightSection(Objects::Lights::SpotLightController& spotCtrl);
		
		// Shaderタブ: ShaderType別チューニング
		void DrawShaderTuningSection(ShaderTuningCB& tuning);
		void DrawCommonLightingTuning(ShaderTuningCB& tuning);
		void DrawSkinTuning(ShaderTuningCB& tuning);
		void DrawHairTuning(ShaderTuningCB& tuning);
		void DrawEyeTuning(ShaderTuningCB& tuning);
		void DrawClothTuning(ShaderTuningCB& tuning);
		void DrawMonitorTuning(ShaderTuningCB& tuning);

		// Post Processタブ: 環境・フォグ・ポストプロセル
		void DrawReflectionBlurSection(ReflectionBlurParams& reflBlur);
		void DrawPassScaleSection(PassScaleParams& scales);
		void DrawEnvPostSection(ShaderTuningCB& tuning, PostProcessTuning& post);

	private:
		int m_selectedLight = 0;
	};
}