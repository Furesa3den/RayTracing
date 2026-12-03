#include "Objects/Object.h"

namespace Objects
{
	void Object::SetPos(XMFLOAT3 pos)
	{
		m_transform[0][3] = pos.x;
		m_transform[1][3] = pos.y;
		m_transform[2][3] = pos.z;
	}

	void Object::SetPos(float x, float y, float z)
	{
		m_transform[0][3] = x;
		m_transform[1][3] = y;
		m_transform[2][3] = z;
	}

	void Object::SetPosX(float x) { m_transform[0][3] = x; }
	void Object::SetPosY(float y) { m_transform[1][3] = y; }
	void Object::SetPosZ(float z) { m_transform[2][3] = z; }

	void Object::AddPos(XMFLOAT3 pos)
	{
		m_transform[0][3] += pos.x;
		m_transform[1][3] += pos.y;
		m_transform[2][3] += pos.z;
	}

	void Object::AddPosX(float x) { m_transform[0][3] += x; }
	void Object::AddPosY(float y) { m_transform[1][3] += y; }
	void Object::AddPosZ(float z) { m_transform[2][3] += z; }

	void Object::SetScale(float x, float y, float z)
	{
		m_transform[0][0] = x;
		m_transform[1][1] = y;
		m_transform[2][2] = z;
	}

	void Object::SetScale(float scale)
	{
		m_transform[0][0] = scale;
		m_transform[1][1] = scale;
		m_transform[2][2] = scale;
	}

	void Object::SetScaleX(float x) { m_transform[0][0] = x; }
	void Object::SetScaleY(float y) { m_transform[1][1] = y; }
	void Object::SetScaleZ(float z) { m_transform[2][2] = z; }

	XMVECTOR Object::Vector()
	{
		return XMVectorSet(m_transform[0][3], m_transform[1][3], m_transform[2][3], 0.0f);
	}

	XMFLOAT3 Object::Position()
	{
		return {m_transform[0][3], m_transform[1][3], m_transform[2][3]};
	}
}
