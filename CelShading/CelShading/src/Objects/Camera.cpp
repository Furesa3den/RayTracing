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

	void Camera::Pan(float deltaX, float deltaY){
		// View行列の回転成分は列に格納されているため、行として取り出すには転地が必要
		const XMMATRIX invRot = XMMatrixTranspose(View());
		const XMVECTOR right = XMVector3Normalize(invRot.r[0]);
		const XMVECTOR up = XMVector3Normalize(invRot.r[1]);

		// 注視点との距離に比例させて移動速度を調整(近距離では細かく、遠距離では大きく動く)
		const float panSpeed = m_distance * 0.0015f;

		// 画面を掴んで動かす操作感
		const XMVECTOR move = XMVectorAdd(
			XMVectorScale(right, -deltaX * panSpeed),
			XMVectorScale(up, deltaY * panSpeed));

		XMVECTOR focus = XMLoadFloat3(&m_focusPos);
		focus = XMVectorAdd(focus, move);
		XMStoreFloat3(&m_focusPos, focus);

		// 新しいm_focusPosに合わせてカメラ位置も平行移動させる
		UpdateOrbitPosition();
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
