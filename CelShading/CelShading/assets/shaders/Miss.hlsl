// ─────────────────────────────────────────────────────────────────────────────
//  Miss.hlsl
//  ミスシェーダー
//  レイがどのジオメトリにも当たらなかった場合に呼ばれる。
// ─────────────────────────────────────────────────────────────────────────────
#include "Common.hlsli"
#include "Fog.hlsli"

// ─────────────────────────────────────────────────────────────────────────────
//  ミスシェーダー (MissShaderIndex = 0)
//  レイがどのジオメトリにも当たらなかった場合に呼ばれる。
//  空の色（グラデーション）をペイロードに書き込む。
// ─────────────────────────────────────────────────────────────────────────────
[shader("miss")]
void Miss(inout RayPayload payload)
{
    // 下から上へ薄いグレー → 薄いブルーのグラデーション
    float t = WorldRayDirection().y * 0.5f + 0.5f;
    float3 sky = lerp(g_SkyFog.SkyHorizonColor, g_SkyFog.SkyZenithColor, t);
    sky = ApplySkyFog(sky, WorldRayDirection());
    
    payload.Color = float4(sky, 1.0f);
    payload.HitDistance = RAY_TMAX;
}


// ─────────────────────────────────────────────────────────────────────────────
//  シャドウレイ専用ミスシェーダー(MissShaderIndex = 1)
//  ライトまでの間に遮蔽物がなければここが呼ばれ、影フラグを解除する
// ─────────────────────────────────────────────────────────────────────────────
[shader("miss")]
void ShadowMiss(inout ShadowPayload payload)
{
    payload.isShadowed = false;
}