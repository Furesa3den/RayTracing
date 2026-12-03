#include "Objects/Camera.h"

#include <algorithm>
#include <valarray>

namespace Objects
{
	Camera::Camera(
		XMFLOAT3 pos, XMFLOAT3 focus, XMFLOAT3 upward,
		float fov, float aspect,
		float nearZ, float farZ)
		: m_focusPos(focus), m_upward(upward),
		  m_fov(fov), m_aspect(aspect),
		  m_nearZ(nearZ), m_farZ(farZ)
	{
		SetPos(pos);

		// 初期のposとfocusから距離・角度を逆算しておく(初回操作時のワープ防止)
		const float dx = pos.x - focus.x;
		const float dy = pos.y - focus.y;
		const float dz = pos.z - focus.z;
		m_distance = std::sqrt(dx * dx + dy * dy + dz * dz);

		if (m_distance > 1e-5f)
		{
			m_pitch = std::asin(std::clamp(dy / m_distance, -1.0f, 1.0f));
			m_yaw = std::atan2(dx, dz);
		}
	}

	XMMATRIX Camera::View()
	{
		auto focusPos = XMVectorSet(m_focusPos.x, m_focusPos.y, m_focusPos.z, 0.0f);
		auto upward = XMVectorSet(m_upward.x, m_upward.y, m_upward.z, 0.0f);
		return XMMatrixLookAtRH(Vector(), focusPos, upward);
	}

	XMMATRIX Camera::ProjectView()
	{
		return XMMatrixPerspectiveFovRH(m_fov, m_aspect, m_nearZ, m_farZ);
	}

	void Camera::Orbit(float deltaYaw, float deltaPitch)
	{
		m_yaw += deltaYaw;
		m_pitch += deltaPitch;

		// 真上・真下を超えると上下反転するため制限
		constexpr float kPitchLimit = XMConvertToRadians(89.0f);
		m_pitch = std::clamp(m_pitch, -kPitchLimit, kPitchLimit);

		UpdateOrbitPosition();
	}

	void Camera::Zoom(float deltaDistance)
	{
		m_distance = std::clamp(m_distance + deltaDistance, m_minDistance, m_maxDistance);
		UpdateOrbitPosition();
	}

	void Camera::UpdateOrbitPosition()
	{
		const float cosP = std::cos(m_pitch);
		XMFLOAT3 newPos = {
			m_focusPos.x + m_distance * cosP * std::sin(m_yaw),
			m_focusPos.y + m_distance * std::sin(m_pitch),
			m_focusPos.z + m_distance * cosP * std::cos(m_yaw)
		};

		SetPos(newPos);
	}

	float Camera::Distance() const { return m_distance; }
}
