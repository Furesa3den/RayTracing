#pragma once
#include <DirectXMath.h>

struct DirectionalLightCB
{
	DirectX::XMFLOAT3 direction; // ライトの方向(正規化済み)
	float intensity; // ライトの強度
	DirectX::XMFLOAT3 color;
	float padding;
};

struct SpotLightCB
{
	DirectX::XMFLOAT3 position;
	float range;
	DirectX::XMFLOAT3 direction; // ライトの方向(正規化済み)
	float innerCos;
	DirectX::XMFLOAT3 color;
	float outerCos;
	float intensity; // ライトの強度
	DirectX::XMFLOAT3 padding;
};
