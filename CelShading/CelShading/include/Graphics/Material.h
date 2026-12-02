#pragma once

#include <DirectXMath.h>

struct MaterialParam
{
	XMFLOAT3 emissive; // 自己発光色(0指定で非発光)
	float roughness; // 粗さ(0.0=ツルツル，1.0=ザラザラ)
	float metallic; // 光沢
	float specularScale; // 反射強度
	float sheen; // 輪郭光沢の強度(0.0=なし，0.5～1.0=布)
	float wrap; // 陰影の柔らかさ(0.0=硬い，0.2～0.4=布)
	XMFLOAT3 sheenColor; // 輪郭光沢の色(白～生地色)
	float fabricFreq; // 折り目の細かさ(0.0=なし，300～600=布目)
};
