#pragma once
#include <DirectXMath.h>

using namespace DirectX;

namespace Objects
{
	class Object
	{
	public:
		void SetPos(XMFLOAT3 pos);
		void SetPos(float x, float y, float z);
		void SetPosX(float x);
		void SetPosY(float y);
		void SetPosZ(float z);

		void AddPos(XMFLOAT3 pos);
		void AddPos(float x, float y, float z);
		void AddPosX(float x);
		void AddPosY(float y);
		void AddPosZ(float z);

		void SetRot(XMFLOAT3 rot);
		void SetRot(float x, float y, float z);
		void SetRotDeg(float x, float y, float z);
		void SetRotX(float x);
		void SetRotY(float y);
		void SetRotZ(float z);

		void AddRot(XMFLOAT3 rot);
		void AddRot(float x, float y, float z);
		void AddRotDeg(float x, float y, float z);
		void AddRotX(float x);
		void AddRotY(float y);
		void AddRotZ(float z);

		void SetScale(XMFLOAT3 scale);
		void SetScale(float x, float y, float z);
		void SetScale(float scale);
		void SetScaleX(float x);
		void SetScaleY(float y);
		void SetScaleZ(float z);

		XMVECTOR Vector() const;
		XMFLOAT3 Position() const;
		XMFLOAT3 Rotation() const;
		XMFLOAT3 Scale() const;
		XMMATRIX WorldMatrix() const;

	protected:
		void UpdateTransform();

	protected:
		XMFLOAT3 m_position = {0.0f, 0.0f, 0.0f};
		XMFLOAT3 m_rotation = {0.0f, 0.0f, 0.0f};
		XMFLOAT3 m_scale = {0.0f, 0.0f, 0.0f};

		float m_transform[4][4] = {
			{1.0f, 0.0f, 0.0f, 0.0f},
			{0.0f, 1.0f, 0.0f, 0.0f},
			{0.0f, 0.0f, 1.0f, 0.0f},
			{0.0f, 0.0f, 0.0f, 1.0f},
		};
	};
}
