#pragma once
#include <algorithm>
#include <cmath>
#include <DirectXMath.h>

static constexpr float MATH_HALF_PI = 1.57079632f;
static constexpr float MATH_PI = 3.14159265f;
static constexpr float MATH_TWO_PI = 6.28318530f;

inline DirectX::XMFLOAT3 NormalizeFloat3(const DirectX::XMFLOAT3 vector)
{
	DirectX::XMFLOAT3 out;
	DirectX::XMStoreFloat3(&out, DirectX::XMVector3Normalize(DirectX::XMVectorSet(vector.x, vector.y, vector.z, 0.0f)));

	return out;
}

inline DirectX::XMFLOAT3 NormalizeFloat3(const float x, const float y, const float z)
{
	DirectX::XMFLOAT3 out;
	DirectX::XMStoreFloat3(&out, DirectX::XMVector3Normalize(DirectX::XMVectorSet(x, y, z, 0.0f)));

	return out;
}

// HSV → LinearRGB変換ヘルパー
inline DirectX::XMFLOAT3 HSVToLinearRGB(float h, float s, float v)
{
	// 色相を[0, 1]に循環させる
	h = h - std::floor(h);
	s = std::clamp(s, 0.0f, 1.0f);
	v = (std::max)(v, 0.0f);

	const float c = v * s;
	const float h6 = h * 6.0f;
	const float x = c * (1.0f - std::fabs(std::fmod(h6, 2.0f) - 1.0f));
	const float m = v - c;

	float r = 0.0f, g = 0.0f, b = 0.0f;
	if (h6 < 1.0f)
	{
		r = c;
		g = x;
		b = 0.0f;
	}
	else if (h6 < 2.0f)
	{
		r = x;
		g = c;
		b = 0.0f;
	}
	else if (h6 < 3.0f)
	{
		r = 0.0f;
		g = c;
		b = x;
	}
	else if (h6 < 4.0f)
	{
		r = 0.0f;
		g = x;
		b = c;
	}
	else if (h6 < 5.0f)
	{
		r = x;
		g = 0.0f;
		b = c;
	}
	else
	{
		r = c;
		g = 0.0f;
		b = x;
	}

	// sRGB → Linear(簡易ガンマ2.2)
	auto toLinear = [](float val)
	{
		return std::pow((std::max)(val, 0.0f), 2.2f);
	};

	return {toLinear(r + m), toLinear(g + m), toLinear(b + m)};
}
