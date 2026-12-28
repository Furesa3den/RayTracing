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

// 低解像度パス用の出力
Texture2D<float>    g_HitDistSRV : register(t1);
RWTexture2D<float4> g_VolFog     : register(u2);
RWTexture2D<float4> g_Reflection : register(u3); // RGB: 反射色，A: 反射距離
RWTexture2D<float4> g_ReflGuide  : register(u4); // XYZ: ワールド法線，W: roughuness(非反射面-1.0)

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
    
    // 反射バッファの解像度から縮小率を算出
    uint2 reflDim;
    g_Reflection.GetDimensions(reflDim.x, reflDim.y);
    uint2 reflScale = max((launchDim + reflDim - 1u) / max(reflDim, uint2(1u, 1u)), uint2(1u, 1u));
    bool isReflPixel = (launchIndex.x % reflScale.x == 0u) && (launchIndex.y % reflScale.y == 0u);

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
    payload.ReflectionColor = 0.0f.xxx;
    // 代表ピクセル以外には負値を渡してClosestHit側の反射レイ発射をスキップする
    payload.ReflectionDistance = isReflPixel ? RAY_TMAX : -1.0f;
    payload.SurfaceNormal = 0.0f.xxx;
    payload.SurfaceRoughness = -1.0f;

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

                
    CountRay(RAY_STAT_PRIMARY);
    TraceRay(
        g_TLAS,
        rayFlags,
        INSTANCE_MASK_ALL,      // InstanceMask: 全インスタンス対象
        RAY_CONTRIB_PRIMARY,    // HitGroupIndex
        GEOM_STRIDE_PRIMARY,    // HitGroupStride
        MISS_INDEX_PRIMARY,     // MissIndex
        ray,
        payload);
    
    g_Output[launchIndex] = payload.Color;
    g_HitDist[launchIndex] = payload.HitDistance;
    g_ReflGuide[launchIndex] = float4(payload.SurfaceNormal, payload.SurfaceRoughness);
    
    if (isReflPixel)
    {
        uint2 reflCoord = launchIndex / reflScale;
        if (reflCoord.x < reflDim.x && reflCoord.y < reflDim.y)
        {
            g_Reflection[reflCoord] = float4(payload.ReflectionColor, payload.ReflectionDistance);
        }
    }
}

[shader("raygeneration")]
void RayGen_VolFog()
{
    uint2 fogIndex = DispatchRaysIndex().xy;
    uint2 fogDim = DispatchRaysDimensions().xy;
    
    // 低解像度テクセル中心に対応する正規化UV
    float2 uv = (float2(fogIndex) + PIXEL_CENTER_OFFSET) / float2(fogDim);
    
    // フル解像度サイズを取得し、対応するブロックの左上座標を求める
    uint fullW, fullH;
    g_HitDistSRV.GetDimensions(fullW, fullH);
    uint2 fullCoord = min(uint2(uv * float2(fullW, fullH)), uint2(fullW - 1u, fullH - 1u));
    
    // フル解像度ピクセルの中心に対応するNDCからレイ方向を再構築
    float2 ndc = uv * 2.0f - 1.0f;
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
        rayOriginWorld, rayDirection, hitDist, fogIndex, g_TLAS);
    
    // RGB = 光芒、A = バイラテラル判定用の基準距離
    g_VolFog[fogIndex] = float4(volLight, hitDist);
}

static const float SUBCAM_RAY_TMAX = 3000.0f;

float3 ACESFilm_SubCam(float3 x)
{
    const float a = 2.51f;
    const float b = 0.03f;
    const float c = 2.43f;
    const float d = 0.59f;
    const float e = 0.14f;
    return saturate((x * (a * x + b)) / (x * (c * x + d) + e));
}

float3 LinearToSRGB_SubCam(float3 lin)
{
    lin = saturate(lin);
    float3 low = lin * 12.92f;
    float3 high = 1.055f * pow(max(lin, POW_MIN_EPSILON), 1.0f / 2.4f) - 0.055f;
    return lerp(low, high, step(0.0031308f, lin));
}

[shader("raygeneration")]
void RayGen_SubCamera()
{
    uint2 launchIndex = DispatchRaysIndex().xy;
    uint2 launchDim = DispatchRaysDimensions().xy;
    
    float2 ndc = ((float2(launchIndex) + PIXEL_CENTER_OFFSET) / float2(launchDim)) * 2.0f - 1.0f;
    ndc.y = -ndc.y;
    
    float4 rayTargetView = mul(g_ProjInv, float4(ndc, 1.0f, 1.0f));
    rayTargetView.xyz /= rayTargetView.w;
    
    float3 rayOriginWorld = mul(g_ViewInv, float4(0.0f, 0.0f, 0.0f, 1.0f)).xyz;
    float3 rayTargetWorld = mul(g_ViewInv, float4(rayTargetView.xyz, 1.0f)).xyz;
    float3 rayDirection = normalize(rayTargetWorld - rayOriginWorld);
    
    RayDesc ray;
    ray.Origin = rayOriginWorld;
    ray.Direction = rayDirection;
    ray.TMin = RAY_TMIN;
    ray.TMax = SUBCAM_RAY_TMAX;
    
    RayPayload payload;
    payload.Color = float4(0.0f, 0.0f, 0.0f, 1.0f);
    payload.Depth = 0u;
    payload.HitDistance = SUBCAM_RAY_TMAX;
    payload.ReflectionColor = 0.0f.xxx;
    payload.ReflectionDistance = -1.0f;
    payload.SurfaceNormal = 0.0f.xxx;
    payload.SurfaceRoughness = -1.0f;
    
#ifndef CULL_BACK_FACES
#define CULL_BACK_FACES 1
#endif
#if CULL_BACK_FACES
    const uint rayFlags = RAY_FLAG_CULL_BACK_FACING_TRIANGLES;
#else
    const uint rayFlags = RAY_FLAG_NONE;
#endif

    CountRay(RAY_STAT_PRIMARY);
    TraceRay(
        g_TLAS,
        rayFlags,
        INSTANCE_MASK_ALL,
        RAY_CONTRIB_PRIMARY,
        GEOM_STRIDE_PRIMARY,
        MISS_INDEX_PRIMARY,
        ray,
        payload);
    
    float3 ldr = ACESFilm_SubCam(payload.Color.rgb * g_Common.SubCamExposure);
    float3 srgb = LinearToSRGB_SubCam(ldr);
    g_Output[launchIndex] = float4(srgb, 1.0f);
}