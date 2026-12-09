// ─────────────────────────────────────────────────────────────────────────────
//  Miss.hlsl
//  ミスシェーダー
//  レイがどのジオメトリにも当たらなかった場合に呼ばれる。
// ─────────────────────────────────────────────────────────────────────────────
#include "Common.hlsli"
#include "Fog.hlsli"

// 背景グラデーションの色定義
static const float3 SKY_HORIZON_COLOR = float3(0.5f, 0.5f, 0.5f); // 下側(地平線寄り・薄いグレー)
static const float3 SKY_ZENITH_COLOR = float3(0.3f, 0.5f, 0.8f); // 上側(天頂寄り・薄いブルー)

// グローバルルートシグネチャのTLAS
// ボリュームフォグのシャドウ判定用
RaytracingAccelerationStructure g_Scene : register(t0);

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
    
    if (payload.Depth == 0u)
    {
        sky += EvaluateVolumetricLight(
            WorldRayOrigin(), WorldRayDirection(), VOLFOG_MAX_DISTANCE,
            DispatchRaysIndex().xy, g_Scene);
    }
    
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