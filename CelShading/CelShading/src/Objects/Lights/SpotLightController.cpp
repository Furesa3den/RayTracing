#include "Objects/Lights/SpotLightController.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace Objects::Lights
{
	using namespace DirectX;

	namespace
	{
		constexpr float kTwoPi = 6.28318530f;

		float SrgbChannelToLinear(float c)
		{
			c = std::clamp(c, 0.0f, 1.0f);
			return (c <= 0.04045f) ? (c / 12.92f) : std::pow((c + 0.055f) / 1.055f, 2.4f);
		}
	}

	void SpotLightControler::InitDefaultStageLights()
	{
		m_baseDescs[0] = SpotLightDesc{
			.position = {0.0f, 450.0f, 1000.0f},
			.target = {0.0f, 100.0f, 0.0f},
			.color = {1.0f, 1.0f, 1.0f},
			.range = 10000.0f,
			.innerDeg = 8.5f,
			.outerDeg = 10.0f,
			.intensity = 0.22f,
		};
		m_baseDescs[1] = SpotLightDesc{
			.position = {-750.0f, 450.0f, 1000.0f},
			.target = {-150.0f, 50.0f, 0.0f},
			.color = {1.0f, 1.0f, 1.0f},
			.range = 10000.0f,
			.innerDeg = 8.5f,
			.outerDeg = 10.0f,
			.intensity = 0.18f,
		};
		m_baseDescs[2] = SpotLightDesc{
			.position = {750.0f, 450.0f, 1000.0f},
			.target = {150.0f, 50.0f, 0.0f},
			.color = {1.0f, 1.0f, 1.0f},
			.range = 10000.0f,
			.innerDeg = 8.5f,
			.outerDeg = 10.0f,
			.intensity = 0.18f,
		};
		m_baseDescs[3] = SpotLightDesc{
			.position = {1000.0f, 500.0f, 30.0f},
			.target = {0.0f, -50.0f, -20.0f},
			.color = {1.0f, 0.0f, 0.0f},
			.range = 7500.0f,
			.innerDeg = 10.0f,
			.outerDeg = 12.0f,
			.intensity = 0.15f,
		};
		m_baseDescs[4] = SpotLightDesc{
			.position = {-1000.0f, 500.0f, 30.0f},
			.target = {0.0f, -50.0f, -20.0f},
			.color = {0.0f, 0.0f, 1.0f},
			.range = 7500.0f,
			.innerDeg = 10.0f,
			.outerDeg = 12.0f,
			.intensity = 0.15f,
		};

		m_time = 0.0f;
		ApplyPreset(StageLightPreset::Static);
	}

	void SpotLightControler::ApplyPreset(StageLightPreset preset)
	{
		m_currentPreset = preset;
		m_tracks.fill(SpotAnimTrack{});

		switch (preset)
		{
		case StageLightPreset::Static:
			break;
		case StageLightPreset::LiveSweep:
			// 0番: 中央はキャラ周辺を緩やかに追従
			m_tracks[0].aimMode = SpotAimMode::Sweep;
			m_tracks[0].aimAmp = {40.0f, 15.0f, 0.0f};
			m_tracks[0].aimSpeed = 0.8f;

			// 1・2番: 左右対象に大きくスウィープ(位相を反転)
			m_tracks[1].aimMode = SpotAimMode::Sweep;
			m_tracks[1].aimAmp = {220.0f, 60.0f, 0.0f};
			m_tracks[1].aimSpeed = 1.4f;
			m_tracks[1].aimPhase = 0.0f;

			m_tracks[2].aimMode = SpotAimMode::Sweep;
			m_tracks[2].aimAmp = {220.0f, 60.0f, 0.0f};
			m_tracks[2].aimSpeed = 1.4f;
			m_tracks[2].aimPhase = 3.14159265f;

			// 3・4番: 赤・青サイドを交互に脈動
			for (size_t i = 3; i <= 4; ++i)
			{
				m_tracks[i].aimMode = SpotAimMode::Sweep;
				m_tracks[i].aimAmp = {0.0f, 120.0f, 180.0f};
				m_tracks[i].aimSpeed = 1.8f;
				m_tracks[i].aimPhase = (i == 3) ? 0.0f : 3.14159265f;
				m_tracks[i].intensityMode = SpotIntensityMode::Pulse;
				m_tracks[i].minIntensityScale = 0.25f;
				m_tracks[i].maxIntensityScale = 1.25f;
				m_tracks[i].intensitySpeed = 2.5f;
				m_tracks[i].intensityPhase = (i == 3) ? 0.0f : 3.14159265f;
			}
			break;

		case StageLightPreset::PartyColor:
			for (size_t i = 0; i < kMaxLights; ++i)
			{
				m_tracks[i].aimMode = SpotAimMode::Orbit;
				m_tracks[i].aimAmp = {160.0f, 0.0f, 160.0f};
				m_tracks[i].aimSpeed = 1.2f + 0.15f * static_cast<float>(i);
				m_tracks[i].aimPhase = static_cast<float>(i) * (kTwoPi / kMaxLights);
				m_tracks[i].colorMode = SpotColorMode::HueCycle;
				m_tracks[i].colorSpeed = 0.15f;
				m_tracks[i].colorPhase = static_cast<float>(i) * 0.2f;
				m_tracks[i].intensityMode = SpotIntensityMode::Pulse;
				m_tracks[i].intensitySpeed = 3.0f;
				m_tracks[i].intensityPhase = static_cast<float>(i) * 1.2f;
			}
			break;

		case StageLightPreset::SoloFocus:
			// 0番だけ強く残し、他は弱めて中央のキャラへ集中
			m_tracks[0].intensityMode = SpotIntensityMode::Pulse;
			m_tracks[0].minIntensityScale = 1.1f;
			m_tracks[0].maxIntensityScale = 1.35f;
			m_tracks[0].intensitySpeed = 1.5f;
			for (size_t i = 1; i < kMaxLights; ++i)
			{
				m_tracks[i].intensityMode = SpotIntensityMode::Constant;
				m_tracks[i].maxIntensityScale = 0.35f;
			}
			break;

		default:
			break;
		}

		EvaluateAll();
	}

	void SpotLightControler::Update(float deltaTime)
	{
		if (!m_paused)
		{
			m_time += deltaTime * m_timeScale;
		}
		EvaluateAll();
	}

	// 個別ライトの設定・手動上書き(既存キー操作用)
	void SpotLightControler::SetBaseDesc(size_t index, const SpotLightDesc& desc)
	{
		if (index >= kMaxLights) return;
		m_baseDescs[index] = desc;
		EvaluateAll();
	}

	void SpotLightControler::SetAnimTrack(size_t index, const SpotAnimTrack& track)
	{
		if (index >= kMaxLights) return;
		m_tracks[index] = track;
		EvaluateAll();
	}

	void SpotLightControler::SetTarget(size_t index, const XMFLOAT3& target)
	{
		if (index >= kMaxLights) return;
		m_baseDescs[index].target = target;
	}

	XMFLOAT3 SpotLightControler::GetTarget(size_t index) const
	{
		if (index >= kMaxLights) return {0.0f, 0.0f, 0.0f};
		return m_baseDescs[index].target;
	}

	void SpotLightControler::CopyTo(SpotLightCB* dst, size_t count) const
	{
		const size_t n = (std::min)(count, kMaxLights);
		std::memcpy(dst, m_lightsCB.data(), sizeof(SpotLightCB) * n);
	}

	void SpotLightControler::EvaluateAll()
	{
		for (size_t i = 0; i < kMaxLights; ++i)
		{
			const auto& base = m_baseDescs[i];
			const auto& track = m_tracks[i];

			// 1．照射ターゲットの計算
			XMFLOAT3 target = base.target;
			const float aimT = m_time * track.aimSpeed + track.aimPhase;
			switch (track.aimMode)
			{
			case SpotAimMode::Sweep:
				target.x += std::sin(aimT) * track.aimAmp.x;
				target.y += std::sin(aimT * 0.5f) * track.aimAmp.y;
				target.z += std::cos(aimT) * track.aimAmp.z;
				break;

			case SpotAimMode::Orbit:
				target.x += std::cos(aimT) * track.aimAmp.x;
				target.y += std::sin(aimT * 2.0f) * track.aimAmp.y;
				target.z += std::sin(aimT) * track.aimAmp.z;
				break;

			case SpotAimMode::Fixed:
			default:
				break;
			}

			// 2．光量倍率の計算
			float intensityScale = track.maxIntensityScale;
			const float intT = m_time * track.intensitySpeed + track.intensityPhase;
			switch (track.intensityMode)
			{
			case SpotIntensityMode::Pulse:
				{
				const float wave = 0.5f + 0.5f * std::sin(intT);
				intensityScale = track.minIntensityScale + (track.maxIntensityScale - track.minIntensityScale) * wave;
				break;
				}
			case SpotIntensityMode::Strobe:
				{
				const float phase = std::fmod(intT, 1.0f);
				const float norm = (phase < 0.0f) ? (phase + 1.0f) : phase;
				intensityScale = (norm < track.strobeDuty)
					                 ? track.maxIntensityScale
					                 : track.minIntensityScale;
				break;
				}
			case SpotIntensityMode::Constant:
			default:
				break;
			}

			// 3．色の計算(リニア空間出力)
			XMFLOAT3 color = base.color;
			switch (track.colorMode)
			{
			case SpotColorMode::LerpTwoColor:
				{
				const float t = 0.5f + 0.5f * std::sin(m_time * track.colorSpeed * kTwoPi + track.colorPhase);
				color = {
					base.color.x + (track.altColor.x - base.color.x) * t,
					base.color.y + (track.altColor.y - base.color.y) * t,
					base.color.z + (track.altColor.z - base.color.z) * t
				};
				break;
				}
			case SpotColorMode::HueCycle:
				{
				const float h = std::fmod(m_time * track.colorSpeed + track.colorPhase, 1.0f);
				color = HsvToLinearRgb((h < 0.0f) ? (h + 1.0f) : h, 0.85f, 1.0f);
				break;
				}
			case SpotColorMode::Constant:
			default:
				break;
			}

			// 4．GPU転送用SpotLightCBへ反映
			auto& out = m_lightsCB[i];
			out.position = base.position;
			out.range = base.range;
			out.direction = ComputeDirection(base.position, target);
			out.innerCos = std::cos(XMConvertToRadians(base.innerDeg));
			out.color = color;
			out.outerCos = std::cos(XMConvertToRadians(base.outerDeg));
			out.intensity = base.intensity * intensityScale;
			out.padding = {0.0f, 0.0f, 0.0f};
		}
	}

	XMFLOAT3 SpotLightControler::ComputeDirection(const XMFLOAT3& from, const XMFLOAT3& to)
	{
		const XMVECTOR v = XMVectorSet(to.x - from.x, to.y - from.y, to.z - from.z, 0.0f);
		XMFLOAT3 out = {0.0f, -1.0f, 0.0f};
		if (XMVectorGetX(XMVector3LengthSq(v)) > 1e-8f)
		{
			XMStoreFloat3(&out, XMVector3Normalize(v));
		}
		return out;
	}

	XMFLOAT3 SpotLightControler::HsvToLinearRgb(float h, float s, float v)
	{
		const float hh = std::fmod(h, 1.0f) * 6.0f;
		const int sector = static_cast<int>(hh);
		const float f = hh - static_cast<float>(sector);
		const float p = v * (1.0f - s);
		const float q = v * (1.0f - s * f);
		const float t = v * (1.0f - s * (1.0f - f));

		float r = v, g = v, b = v;
		switch (sector % 6)
		{
		case 0: r = v;
			g = t;
			b = p;
			break;
		case 1: r = q;
			g = v;
			b = p;
			break;
		case 2: r = p;
			g = v;
			b = t;
			break;
		case 3: r = p;
			g = q;
			b = v;
			break;
		case 4: r = t;
			g = p;
			b = v;
			break;
		case 5: r = v;
			g = p;
			b = q;
			break;
		}
		// プロジェクトがリニアレンダリングのため、sRGB相当のHSV色をLinearへ変換
		return {SrgbChannelToLinear(r), SrgbChannelToLinear(g), SrgbChannelToLinear(b)};
	}

	StageLightPreset SpotLightControler::GetCurrentPreset() const { return m_currentPreset; }

	const std::array<SpotLightCB, SpotLightControler::kMaxLights>& SpotLightControler::GetLightsCB() const
	{
		return m_lightsCB;
	}

	// 再生制御
	void SpotLightControler::SetPaused(bool paused) { m_paused = paused; }
	bool SpotLightControler::IsPaused() const { return m_paused; }
	void SpotLightControler::SetTimeScale(float scale) { m_timeScale = scale; }
	void SpotLightControler::ResetTime() { m_time = 0.0f; }
}
