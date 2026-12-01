#pragma once
#include <DirectXMath.h>

#include "Object.h"

namespace Objects
{
	class Camera : public Object
	{
	public:
		Camera(
			XMFLOAT3 pos,
			XMFLOAT3 focus,
			XMFLOAT3 upward,
			float fov,
			float aspect,
			float nearZ = 3.0f,
			float farZ = 1000.0f
		);

		XMMATRIX View();
		XMMATRIX ProjectView();

	private:
		XMFLOAT3 m_focusPos;
		XMFLOAT3 m_upward;
		float m_fov;
		float m_aspect;
		float m_nearZ;
		float m_farZ;
	};
}
