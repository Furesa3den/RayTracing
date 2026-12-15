// ─────────────────────────────────────────────────────────────────────────────
//  Miss.hlsl
//  ミスシェーダー
//  レイがどのジオメトリにも当たらなかった場合に呼ばれる。
// ─────────────────────────────────────────────────────────────────────────────
#include "Common.hlsli"
#include "Fog.hlsli"

// 背景グラデーションの色定義
static const float3 SKY_HORIZON_COLOR = float3(0.214f, 0.214f, 0.214f); // 下側(地平線寄り・薄いグレー)
static const float3 SKY_ZENITH_COLOR = float3(0.073f, 0.214f, 0.604f); // 上側(天頂寄り・薄いブルー)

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
    float3 sky = lerp(SKY_HORIZON_COLOR, SKY_ZENITH_COLOR, t);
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