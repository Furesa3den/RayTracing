#include "Objects/Object.h"

#include <cstring>

namespace Objects
{
#pragma region Position 
	void Object::SetPos(XMFLOAT3 pos)
	{
		m_position = pos;
		UpdateTransform();
	}

	void Object::SetPos(float x, float y, float z)
	{
		m_position = {x, y, z};
		UpdateTransform();
	}

	void Object::SetPosX(float x)
	{
		m_position.x = x;
		UpdateTransform();
	}

	void Object::SetPosY(float y)
	{
		m_position.y = y;
		UpdateTransform();
	}

	void Object::SetPosZ(float z)
	{
		m_position.z = z;
		UpdateTransform();
	}

	void Object::AddPos(XMFLOAT3 pos)
	{
		m_position.x += pos.x;
		m_position.y += pos.y;
		m_position.z += pos.z;
		UpdateTransform();
	}

	void Object::AddPos(float x, float y, float z)
	{
		m_position.x += x;
		m_position.y += y;
		m_position.z += z;
		UpdateTransform();
	}

	void Object::AddPosX(float x)
	{
		m_position.x += x;
		UpdateTransform();
	}

	void Object::AddPosY(float y)
	{
		m_position.y += y;
		UpdateTransform();
	}

	void Object::AddPosZ(float z)
	{
		m_position.z += z;
		UpdateTransform();
	}

#pragma endregion

#pragma region Rotation
	void Object::SetRot(XMFLOAT3 rot)
	{
		m_rotation = rot;
		UpdateTransform();
	}

	void Object::SetRot(float x, float y, float z)
	{
		m_rotation = {x, y, z};
		UpdateTransform();
	}

	void Object::SetRotDeg(float x, float y, float z)
	{
		m_rotation = {
			XMConvertToRadians(x),
			XMConvertToRadians(y),
			XMConvertToRadians(z),
		};
		UpdateTransform();
	}

	void Object::SetRotX(float x)
	{
		m_rotation.x += x;
		UpdateTransform();
	}

	void Object::SetRotY(float y)
	{
		m_rotation.y += y;
		UpdateTransform();
	}

	void Object::SetRotZ(float z)
	{
		m_rotation.z += z;
		UpdateTransform();
	}

	void Object::AddRot(XMFLOAT3 rot)
	{
		m_rotation.x += rot.x;
		m_rotation.y += rot.y;
		m_rotation.z += rot.z;
		UpdateTransform();
	}

	void Object::AddRot(float x, float y, float z)
	{
		m_rotation.x += x;
		m_rotation.y += y;
		m_rotation.z += z;
		UpdateTransform();
	}

	void Object::AddRotDeg(float x, float y, float z)
	{
		m_rotation.x += XMConvertToRadians(x);
		m_rotation.y += XMConvertToRadians(y);
		m_rotation.z += XMConvertToRadians(z);
		UpdateTransform();
	}

	void Object::AddRotX(float x)
	{
		m_rotation.x += x;
		UpdateTransform();
	}

	void Object::AddRotY(float y)
	{
		m_rotation.y += y;
		UpdateTransform();
	}

	void Object::AddRotZ(float z)
	{
		m_rotation.z += z;
		UpdateTransform();
	}

#pragma endregion

#pragma region Scale
	void Object::SetScale(XMFLOAT3 scale)
	{
		m_scale = scale;
		UpdateTransform();
	}

	void Object::SetScale(float x, float y, float z)
	{
		m_scale = {x, y, z};
		UpdateTransform();
	}

	void Object::SetScale(float scale)
	{
		m_scale = {scale, scale, scale};
		UpdateTransform();
	}

	void Object::SetScaleX(float x)
	{
		m_scale.x = x;
		UpdateTransform();
	}

	void Object::SetScaleY(float y)
	{
		m_scale.y = y;
		UpdateTransform();
	}

	void Object::SetScaleZ(float z)
	{
		m_scale.z = z;
		UpdateTransform();
	}

#pragma endregion

	void Object::UpdateTransform()
	{
		const XMMATRIX worldTransposed = XMMatrixTranspose(WorldMatrix());

		XMFLOAT4X4 mat;
		XMStoreFloat4x4(&mat, worldTransposed);
		std::memcpy(m_transform, mat.m, sizeof(m_transform));
	}

	XMVECTOR Object::Vector() const
	{
		return XMLoadFloat3(&m_position);
	}

	XMFLOAT3 Object::Position() const
	{
		return m_position;
	}

	XMFLOAT3 Object::Rotation() const
	{
		return m_rotation;
	}

	XMFLOAT3 Object::Scale() const
	{
		return m_scale;
	}

	XMMATRIX Object::WorldMatrix() const
	{
		const XMMATRIX S = XMMatrixScaling(m_scale.x, m_scale.y, m_scale.z);
		const XMMATRIX R = XMMatrixRotationRollPitchYaw(m_rotation.x, m_rotation.y, m_rotation.z);
		const XMMATRIX T = XMMatrixTranslation(m_position.x, m_position.y, m_position.z);

		return S * R * T;
	}
}
