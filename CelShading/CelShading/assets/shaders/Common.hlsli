#ifndef COMMON_HLSLI
#define COMMON_HLSLI

#include "Lighting.hlsli"

// ── グローバルルートシグネチャ ─────────────────────────────────────────────
cbuffer RayTracingCB : register(b0)
{
    float4x4 g_ViewInv;
    float4x4 g_ProjInv;
    DirectionalLight g_DirLight;
    SpotLight g_spotLight[3];
    float3 g_AmbientColor;
    float g_Padding;
};

// ペイロード: ClosestHit / Miss が書き込む色
struct RayPayload
{
    float4 Color;
};


// シャドウレイ用ペイロード
struct ShadowPayload
{
    bool isShadowed;
};

#endif
