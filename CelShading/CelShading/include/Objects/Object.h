#pragma once
#include <d3d12.h>

namespace Objects
{
	class Object
	{
	public:
		void SetPos(FLOAT x, FLOAT y, FLOAT z);
		void SetPosX(FLOAT x);
		void SetPosY(FLOAT y);
		void SetPosZ(FLOAT z);

		void SetScale(FLOAT x, FLOAT y, FLOAT z);
		void SetScale(FLOAT scale);
		void SetScaleX(FLOAT x);
		void SetScaleY(FLOAT y);
		void SetScaleZ(FLOAT z);

	protected:
		FLOAT m_transform[3][4] = {
			{1.0f, 0, 0, 0},
			{0, 1.0f, 0, 0},
			{0, 0, 1.0f, 0},
		};
	};
}
