#pragma once

#include <DirectXMath.h>

struct MaterialParam
{
	DirectX::XMFLOAT3 emissive; // 自己発光色(0指定で非発光)
	float roughness; // 粗さ(0.0=ツルツル，1.0=ザラザラ)
	float metallic; // 光沢
	float specularScale; // 反射強度
};
