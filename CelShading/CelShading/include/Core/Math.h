#pragma once
#include <DirectXMath.h>

inline DirectX::XMFLOAT3 NormalizeFloat3(const DirectX::XMFLOAT3 vector)
{
	DirectX::XMFLOAT3 out;
	XMStoreFloat3(&out, XMVector3Normalize(XMVectorSet(vector.x, vector.y, vector.z, 0.0f)));

	return out;
}

inline DirectX::XMFLOAT3 NormalizeFloat3(const float x, const float y, const float z)
{
	DirectX::XMFLOAT3 out;
	XMStoreFloat3(&out, XMVector3Normalize(XMVectorSet(x, y, z, 0.0f)));

	return out;
}
