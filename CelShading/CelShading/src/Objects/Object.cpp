#include "Objects/Object.h"

namespace Objects
{
	void Object::SetPos(FLOAT x, FLOAT y, FLOAT z)
	{
		m_transform[0][3] = x;
		m_transform[1][3] = y;
		m_transform[2][3] = z;
	}

	void Object::SetPosX(FLOAT x)
	{
		m_transform[0][3] = x;
	}

	void Object::SetPosY(FLOAT y)
	{
		m_transform[1][3] = y;
	}

	void Object::SetPosZ(FLOAT z)
	{
		m_transform[2][3] = z;
	}

	void Object::SetScale(FLOAT x, FLOAT y, FLOAT z)
	{
		m_transform[0][0] = x;
		m_transform[1][1] = y;
		m_transform[2][2] = z;
	}


	void Object::SetScale(FLOAT scale)
	{
		m_transform[0][0] = scale;
		m_transform[1][1] = scale;
		m_transform[2][2] = scale;
	}

	void Object::SetScaleX(FLOAT x)
	{
		m_transform[0][0] = x;
	}

	void Object::SetScaleY(FLOAT y)
	{
		m_transform[1][1] = y;
	}

	void Object::SetScaleZ(FLOAT z)
	{
		m_transform[2][2] = z;
	}
}
