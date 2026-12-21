#pragma once
#include <cstddef>

namespace Objects{
	class Model;
	namespace Lights { class SpotLightController; }
}

namespace Tools{
	class SceneControlGUI {
	public:
		void Draw(Objects::Model* animModel, Objects::Lights::SpotLightController& spotCtrl);

		void Toggle();
		void SetVisible(bool visible);
		bool IsVisible() const;

	private:
		void DrawAnimationSection(Objects::Model* animModel);
		void DrawSpotLightSection(Objects::Lights::SpotLightController& spotCtrl);

	private:
		static constexpr float kWindwoWidth = 340.0f;

		bool m_visible = true;
		int m_selectedLight = 0;
	};
}