#pragma once
#include <cstddef>

namespace Objects{
	class ModelBase;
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
	};

	class SceneControlGUI {
	public:
		void Draw(
			Objects::ModelBase * animModel,
			Objects::Lights::SpotLightController& spotCtrl,
			ReflectionBlurParams& reflBlur);

		void Toggle();
		void SetVisible(bool visible);
		bool IsVisible() const;

	private:
		void DrawAnimationSection(Objects::ModelBase* animModel);
		void DrawSpotLightSection(Objects::Lights::SpotLightController& spotCtrl);
		void DrawReflectionBlurSection(ReflectionBlurParams& reflBlur);

	private:
		static constexpr float kWindwoWidth = 340.0f;

		bool m_visible = true;
		int m_selectedLight = 0;
	};
}