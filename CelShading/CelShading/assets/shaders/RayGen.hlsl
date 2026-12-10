// ─────────────────────────────────────────────────────────────────────────────
//  RayGen.hlsl
//  レイ生成シェーダー
//  各ピクセルに対してプライマリレイを生成し、TLASに向けて発射する。
// ─────────────────────────────────────────────────────────────────────────────

#include "Common.hlsli"
#include "Fog.hlsli"

static const float PIXEL_CENTER_OFFSET = 0.5f; // ピクセルの中央座標へ合わせるオフセット

// グローバルルートシグネチャと対応するバインディング
RWTexture2D<float4>           g_Output : register(u0); // 出力画像
RWTexture2D<float>           g_HitDist : register(u1); // ヒット距離出力
RaytracingAccelerationStructure g_TLAS : register(t0); // TLAS

// 半解像度パス用の出力
Texture2D<float>    g_HitDistSRV : register(t1);
RWTexture2D<float4> g_HalfVolFog : register(u2);

[shader("raygeneration")]
void RayGen()
{
    uint2  launchIndex = DispatchRaysIndex().xy;
    uint2  launchDim   = DispatchRaysDimensions().xy;

    // NDC 座標 [-1, 1] に変換（Y 軸は反転）
    float2 ndc = ((float2(launchIndex) + PIXEL_CENTER_OFFSET) / float2(launchDim)) * 2.0f - 1.0f;
    ndc.y = -ndc.y;

    // レイの始点・方向をビュー空間 → ワールド空間に変換
    float4 rayOriginView    = float4(0.0f, 0.0f, 0.0f, 1.0f);
    float4 rayTargetView    = mul(g_ProjInv, float4(ndc, 1.0f, 1.0f));
    rayTargetView.xyz      /= rayTargetView.w;

    float3 rayOriginWorld   = mul(g_ViewInv, rayOriginView).xyz;
    float3 rayTargetWorld   = mul(g_ViewInv, float4(rayTargetView.xyz, 1.0f)).xyz;
    float3 rayDirection     = normalize(rayTargetWorld - rayOriginWorld);

    // レイ構造体の設定
    RayDesc ray;
    ray.Origin    = rayOriginWorld;
    ray.Direction = rayDirection;
    ray.TMin      = RAY_TMIN;
    ray.TMax      = RAY_TMAX;

    RayPayload payload;
    payload.Color = float4(0.0f, 0.0f, 0.0f, 1.0f);
    payload.Depth = 0u;
    payload.HitDistance = RAY_TMAX;

    // 背面カリング: レイに対して裏向きの三角形を無視する。
    // このモデルには、外側の面とは別に、裏返した内張りの面（スカートのチェック柄など）がある。
    // 裏向きの面は、背面カリングが既定のUnityでは描かれない。
    // カリングしないと、内張りが手前に出たり、外側の面と競合してノイズになる。
    // 表面（外側）が欠けて見えるなど、副作用が出る場合は 0 にする。
#ifndef CULL_BACK_FACES
#define CULL_BACK_FACES 1
#endif
#if CULL_BACK_FACES
    const uint rayFlags = RAY_FLAG_CULL_BACK_FACING_TRIANGLES;
#else
    const uint rayFlags = RAY_FLAG_NONE;
#endif

    TraceRay(
        g_TLAS,
        rayFlags,
        INSTANCE_MASK_ALL,      // InstanceMask: 全インスタンス対象
        RAY_CONTRIB_PRIMARY,    // HitGroupIndex
        GEOM_STRIDE_PRIMARY,    // HitGroupStride
        MISS_INDEX_PRIMARY,     // MissIndex
        ray,
        payload);
    
    payload.Color.rgb += EvaluateVolumetricLight(
        rayOriginWorld,
        rayDirection,
        payload.HitDistance,
        launchIndex,
        g_TLAS);

    g_Output[launchIndex] = payload.Color;
    g_HitDist[launchIndex] = payload.HitDistance;
}

[shader("raygeneration")]
void RayGen_VolFog()
{
    uint2 halfIndex = DispatchRaysIndex().xy;
    uint2 halfDim = DispatchRaysDimensions().xy;
    
    // フル解像度サイズを取得し、対応する2x2ブロックの左上座標を求める
    uint fullW, fullH;
    g_HitDistSRV.GetDimensions(fullW, fullH);
    uint2 fullCoord = min(halfIndex * 2u, uint2(fullW - 1u, fullH - 1u));
    
    // フル解像度ピクセルの中心に対応するNDCからレイ方向を再構築
    float2 ndc = ((float2(fullCoord) + PIXEL_CENTER_OFFSET) / float2(fullW, fullH)) * 2.0f - 1.0f;
    ndc.y = -ndc.y;
    
    float4 rayTargetView = mul(g_ProjInv, float4(ndc, 1.0f, 1.0f));
    rayTargetView.xyz /= rayTargetView.w;
    float3 rayOriginWorld = mul(g_ViewInv, float4(0.0f, 0.0f, 0.0f, 1.0f)).xyz;
    float3 rayTargetWorld = mul(g_ViewInv, float4(rayTargetView.xyz, 1.0f)).xyz;
    float3 rayDirection = normalize(rayTargetWorld - rayOriginWorld);
    
    // 対応するフル解像度ピクセルのヒット距離を取得
    float hitDist = g_HitDistSRV.Load(int3(fullCoord, 0));
    
    // ボリュームフォグを計算(ピクセル数は1/4)
    float3 volLight = EvaluateVolumetricLight(
        rayOriginWorld, rayDirection, hitDist, halfIndex, g_TLAS);
    
    // RGB = 光芒、A = バイラテラル判定用の基準距離
    g_HalfVolFog[halfIndex] = float4(volLight, hitDist);
}
