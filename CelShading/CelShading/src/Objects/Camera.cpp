#include "Objects/Camera.h"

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
}
