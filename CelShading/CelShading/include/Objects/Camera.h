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

		// 平行移動する
		void Pan(float deltaX, float deltaY);

		// 注視点の周りを回転移動する(引数はラジアン)
		void Orbit(float deltaYaw, float deltaPitch);

		// 注視点との距離を増減する(マイナスで近づく、プラスで離れる)
		void Zoom(float deltaDistance);

		float Distance() const;

	private:
		// m_distance/m_yaw/m_pitchからカメラ座標を算出して反映する
		void UpdateOrbitPosition();

	private:
		XMFLOAT3 m_focusPos;
		XMFLOAT3 m_upward;
		float m_fov;
		float m_aspect;
		float m_nearZ;
		float m_farZ;

		// オービット操作用の状態
		float m_distance = 0.0f;
		float m_yaw = 0.0f;
		float m_pitch = 0.0f;
		const float m_minDistance = 0.0001f;
		const float m_maxDistance = 100000.0f;
	};
}
