#pragma once
#include "Graphics/Light.h"
#include <array>
#include <cstdint>

namespace Objects::Lights
{
	enum class SpotAimMode : uint8_t
	{
		Fixed, // 基準ターゲット固定(手動更新にも対応)
		Sweep, // 基準ターゲットを中心に左右・上下スウィング
		Orbit, // 基準ターゲット周囲を円運動
	};

	enum class SpotIntensityMode : uint8_t
	{
		Constant, // 一定
		Pulse,    // サイン波による滑らかな明滅
		Strobe,   // 矩形波によるキレのある点滅
	};

	enum class SpotColorMode : uint8_t
	{
		Constant,     // 基準色固定
		LerpTwoColor, // 2色間のフェード往復
		HueCycle,     // HSV色相の連続回転
	};

	enum class StageLightPreset : uint8_t
	{
		Static,     // 初期状態(静止)
		LiveSweep,  // 左右スウィープ+サイド明滅
		PartyColor, // 円運動+色相回転
		SoloFocus,  // 全灯でステージ中央を照射
		Count
	};

	struct SpotLightDesc
	{
		DirectX::XMFLOAT3 position = { 0.0f, 450.0f, 1000.0f };
		DirectX::XMFLOAT3 target = { 0.0f, 100.0f, 0.0f };
		DirectX::XMFLOAT3 color = { 1.0f,1.0f,1.0f };
		float range = 10000.0f;
		float innerDeg = 8.5f;
		float outerDeg = 10.0f;
		float intensity = 0.2f;
	};

	struct SpotAnimTrack
	{
		// Aim
		SpotAimMode aimMode = SpotAimMode::Fixed;
		DirectX::XMFLOAT3 aimAmp = { 0.0f, 0.0f, 0.0f }; // 振幅
		float aimSpeed = 1.0f; // rad/s
		float aimPhase = 0.0f; // 初期位相(rad)

		// Intensity
		SpotIntensityMode intensityMode = SpotIntensityMode::Constant;
		float minIntensityScale = 0.2f; // 最小倍率
		float maxIntensityScale = 1.0f; // 最大倍率
		float intensitySpeed    = 2.0f; // 周波数(Hz or rad/s)
		float intensityPhase    = 0.0f;
		float strobeDuty        = 0.35f; // Strobe点灯割合

		// Color
		SpotColorMode colorMode = SpotColorMode::Constant;
		DirectX::XMFLOAT3 altColor = { 1.0f, 1.0f, 1.0f }; // LerpTwoColor時の第2色
		float colorSpeed = 0.25f; // 変化速度
		float colorPhase = 0.0f;
	};

	class SpotLightController
	{
	public:
		static constexpr size_t kMaxLights = 5;

	public:
		void InitDefaultStageLights();
		void Update(float deltaTime);

		// 演出プリセットの一括適用
		void ApplyPreset(StageLightPreset preset);
		StageLightPreset GetCurrentPreset() const;

		// 個別ライトの設定・手動上書き(既存キー操作用)
		void SetBaseDesc(size_t index, const SpotLightDesc& desc);
		void SetAnimTrack(size_t index, const SpotAnimTrack& track);
		void SetTarget(size_t index, const DirectX::XMFLOAT3& target);
		DirectX::XMFLOAT3 GetTarget(size_t index) const;

		// 再生制御
		void SetPaused(bool paused);
		bool IsPaused() const;
		void SetTimeScale(float scale);
		void ResetTime();

		// 定数バッファへの転送用
		const std::array<SpotLightCB, kMaxLights>& GetLightsCB() const;
		void CopyTo(SpotLightCB* dst, size_t count) const;

	public: // ゲッター
		const SpotLightDesc& GetBaseDesc(size_t index) const;
		const SpotAnimTrack& GetAnimTrack(size_t index) const;
		float GetTimeScale() const;
		float GetTime() const;

	private:
		void EvaluateAll();
		static DirectX::XMFLOAT3 ComputeDirection(const DirectX::XMFLOAT3& from, const DirectX::XMFLOAT3& to);

	private:
		std::array<SpotLightDesc, kMaxLights> m_baseDescs = {};
		std::array<SpotAnimTrack, kMaxLights> m_tracks = {};
		std::array<SpotLightCB, kMaxLights> m_lightsCB = {};

		StageLightPreset m_currentPreset = StageLightPreset::Static;
		float m_time = 0.0f;
		float m_timeScale = 1.0f;
		bool m_paused = false;
	};
}
