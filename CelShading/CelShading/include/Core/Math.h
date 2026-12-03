#pragma once
#include <DirectXMath.h>

static constexpr float MATH_HALF_PI = 1.57079632f;
static constexpr float MATH_PI = 3.14159265f;
static constexpr float MATH_TWO_PI = 6.28318530f;

inline XMFLOAT3 NormalizeFloat3(const XMFLOAT3 vector)
{
	XMFLOAT3 out;
	XMStoreFloat3(&out, XMVector3Normalize(XMVectorSet(vector.x, vector.y, vector.z, 0.0f)));

	return out;
}

inline XMFLOAT3 NormalizeFloat3(const float x, const float y, const float z)
{
	XMFLOAT3 out;
	XMStoreFloat3(&out, XMVector3Normalize(XMVectorSet(x, y, z, 0.0f)));

	return out;
}
