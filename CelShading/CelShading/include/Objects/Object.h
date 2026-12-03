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
		void AddPosX(float x);
		void AddPosY(float y);
		void AddPosZ(float z);

		void SetScale(float x, float y, float z);
		void SetScale(float scale);
		void SetScaleX(float x);
		void SetScaleY(float y);
		void SetScaleZ(float z);

		XMVECTOR Vector();

		XMFLOAT3 Position();

	protected:
		float m_transform[4][4] = {
			{1.0f, 0, 0, 0},
			{0, 1.0f, 0, 0},
			{0, 0, 1.0f, 0},
			{0, 0, 0, 1.0f},
		};
	};
}
