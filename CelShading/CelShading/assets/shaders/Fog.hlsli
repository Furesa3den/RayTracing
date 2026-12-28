#ifndef FOG_HLSLI
#define FOG_HLSLI

#include "Common.hlsli"

// ── ボリュームフォグ（スポットライトの光芒 / レイマーチング） ────────────
static const float VOLFOG_ISO_PHASE         = 1.0f / (4.0f * PI); // 等方性位相定数(事前計算)
static const float VOLFOG_MIN_CONTRIB       = 0.010f; // これ未満の減衰率ではシャドウレイを省略
static const float VOLFOG_MIN_RADIANCE      = 0.0005f; // これ未満の推定寄与ではシャドウレイを省略
static const float VOLFOG_MIN_TRANSMITTANCE = 0.01f; // これ未満まで減衰したらマーチングを打ち切る

// ── ディザリング用定数（Interleaved Gradient Noise） ───────────────────────
static const float VOLFOG_IGN_SCALE     = 52.9829189f;
static const float2 VOLFOG_IGN_COEFF    = float2(0.06711056f, 0.00583715f);

// 距離フォグの適用率(0.0～1.0)を計算
float ComputeDistanceFogFactor(float rayDistance)
{
    float fogDist = max(rayDistance - g_SkyFog.FogStartDistance, 0.0f);
    float d = fogDist * g_SkyFog.FogDensity;
    
    return 1.0f - exp(-(d * d));
}

// 高さフォグの適用率(0.0～1.0)を計算(床付近ほど濃く、距離が伸びるほど厚くなる)
float ComputeHeightFogFactor(float rayDistance, float3 worldPos)
{
    if (g_SkyFog.FogHeightDensity <= 0.0f) { return 0.0f; }
    
    float heightAboveBase = max(worldPos.y - g_SkyFog.FogHeightBase, 0.0f);
    float heightAtten = exp(-heightAboveBase * g_SkyFog.FogHeightFalloff);
    float fogDist = max(rayDistance - g_SkyFog.FogStartDistance, 0.0f);
    
    return 1.0f - exp(-fogDist * g_SkyFog.FogHeightDensity * heightAtten);
}

// ヒット地点のフォグ適用率(0.0～FOG_MAX_OPACITY)を計算
float ComputeFogFactor(float rayDistance, float3 worldPos)
{
    float distFog = ComputeDistanceFogFactor(rayDistance);
    float heightFog = ComputeHeightFogFactor(rayDistance, worldPos);
    
    // 2つのフォグを自然に合算(1-(1-a)(1-b))し、最大濃度でクランプ
    float fogFactor = 1.0f - (1.0f - distFog) * (1.0f - heightFog);
    return min(saturate(fogFactor), g_SkyFog.FogMaxOpacity);
}

// ヒット地点の色に距離フォグ+高さフォグを適用する
float3 ApplyFog(float3 color, float rayDistance, float3 worldPos)
{
    float fogFactor = ComputeFogFactor(rayDistance, worldPos);
    return lerp(color, g_SkyFog.FogColor, fogFactor);
}

// 背景(Missシェーダー)の地平線付近をフォグ色に馴染ませる
float3 ApplySkyFog(float3 skyColor, float3 rayDirection)
{
    // レイが下向き～水平線付近ほどフォグ色を強く混ぜる
    float horizonFactor = 1.0f - smoothstep(0.0f, max(g_SkyFog.FogSkyHeightMax, EPSILON), max(rayDirection.y, 0.0f));
    float fogFactor = min(horizonFactor, g_SkyFog.FogMaxOpacity);

    return lerp(skyColor, g_SkyFog.FogColor, fogFactor);
}

// ピクセル座標から[0, 1]の疑似乱数を生成
// 少ないステップ数での縞模様を防止
float ComputeVolFogJitter(uint2 pixelPos)
{
    return frac(VOLFOG_IGN_SCALE * frac(dot(float2(pixelPos), VOLFOG_IGN_COEFF)));
}

// Henyey-Greenstein位相関数
// 視線とライト方向の角度に応じた散乱率
float ComputeHenyeyGreenstein(float cosTheta, float g)
{
    float g2 = g * g;
    float denom = max(1.0f + g2 - 2.0f * g * cosTheta, EPSILON);
    
    return (1.0f - g2) / (4.0f * PI * denom * sqrt(denom));
}

// 前方散乱(Henyey-Greenstein)と等方性散乱をブレンド下位相関数
// 順光やライトが画面外にある構図でも光の柱が見えるようにする
float ComputeVolFogPhase(float cosTheta, float g)
{
    float hgPhase = ComputeHenyeyGreenstein(cosTheta, g);

    return lerp(hgPhase, VOLFOG_ISO_PHASE, g_SkyFog.VolFogIsoBlend);
}


// 空間中の1点における霧密度
// 既存のFOG_HEIGHT_BASEを床の基準として共有
float EvaluateVolFogDensity(float3 worldPos)
{
    if (g_SkyFog.VolFogHeightFalloff <= 0.0f) { return g_SkyFog.VolFogDensity; }
    float heightAboveBase = max(worldPos.y - g_SkyFog.FogHeightBase, 0.0f);
    
    return g_SkyFog.VolFogDensity * exp(-heightAboveBase * g_SkyFog.VolFogHeightFalloff);
}

// 空間中の点からライトまでの遮蔽判定
// 法線オフセット無し版
bool TraceVolFogShadowRay(
    RaytracingAccelerationStructure scene,
    float3 origin, float3 direction, float maxDistance)
{
    RayDesc shadowRay;
    shadowRay.Origin = origin;
    shadowRay.Direction = direction;
    shadowRay.TMin = RAY_TMIN;
    shadowRay.TMax = maxDistance;
    
    ShadowPayload payload;
    payload.isShadowed = true;
                
    CountRay(RAY_STAT_VOLFOG);
    TraceRay(
        scene,
        RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH
            | RAY_FLAG_SKIP_CLOSEST_HIT_SHADER
            | RAY_FLAG_FORCE_OPAQUE,
        INSTANCE_MASK_ALL,
        RAY_CONTRIB_SHADOW,
        GEOM_STRIDE_SHADOW,
        MISS_INDEX_SHADOW,
        shadowRay,
        payload);
    
    return payload.isShadowed;
}

// レイと球(ライト到達範囲)の交差区間[tNear, tFar]を解析的に求める
bool IntersectRaySphere(
    float3 rayOrigin, float3 rayDir,
    float3 sphereCenter, float sphereRadius,
    out float tNear, out float tFar)
{
    float3 oc = rayOrigin - sphereCenter;
    float b = dot(oc, rayDir);
    float c = dot(oc, oc) - sphereRadius * sphereRadius;
    float disc = b * b - c;
    
    if (disc <= 0.0f)
    {
        tNear = 0.0f;
        tFar = 0.0f;
        return false;
    }
    
    float sqrtDisc = sqrt(disc);
    tNear = -b - sqrtDisc;
    tFar = -b + sqrtDisc;
    return true;
}

// レイの区間[tStart, tEnd]をスポットライトの正の円錐内部へクリップする
bool ClipRayToSpotCone(
    float3 rayOrigin, float3 rayDir,
    float3 apex, float3 axisDir, float cosAngle,
    inout float tStart, inout float tEnd)
{
    float3 oc = rayOrigin - apex;
    float dv = dot(rayDir, axisDir);
    float doc = dot(oc, axisDir);
    
    // 1．まずライトより前方の半空間へクリップ
    if (dv > EPSILON)       { tStart = max(tStart, -doc / dv); }
    else if (dv < -EPSILON) { tEnd = min(tEnd, -doc / dv); }
    else if (doc < 0.0f)    { return false; }
    
    if (tEnd <= tStart) return false;

    // 2．二次不等式 dot(W, D)^2 - cos^2 * dot(W, W) >= 0 を解く
    float c2 = cosAngle * cosAngle;
    float a = dv * dv - c2;
    float b = doc * dv - c2 * dot(oc, rayDir); // 2bの半分の係数
    float k = doc * doc - c2 * dot(oc, oc);
    
    if (abs(a) < EPSILON)
    {
        // レイがコーンの母線とほぼ平行なケース
        if (b > EPSILON)       { tStart = max(tStart, -k / (2.0f * b)); }
        else if (b < -EPSILON) { tEnd = min(tEnd, -k / (2.0f * b)); }
        else if (k < 0.0f)     { return false; }
        
        return (tEnd > tStart);
    }
    
    float disc = b * b - a * k;
    if (a < 0.0f)
    {
        // 放物線が上に凸: 2解の「間」がコーン内部
        if (disc <= 0.0f) return false;
        
        float sqrtDisc = sqrt(disc);
        float t0 = (-b + sqrtDisc) / a;
        float t1 = (-b - sqrtDisc) / a;
        tStart = max(tStart, min(t0, t1));
        tEnd = min(tEnd, max(t0, t1));
    }
    else if (disc > 0.0f)
    {
        // 放物線が下に凸: 前方半空間と交わるのは片側のみ
        float sqrtDisc = sqrt(disc);
        float t0 = (-b - sqrtDisc) / a;
        float t1 = (-b + sqrtDisc) / a;
        
        if (dv > 0.0f) { tStart = max(tStart, max(t0, t1)); }
        else           { tEnd = min(tEnd, min(t0, t1)); }
    }
    
    return (tEnd > tStart);
}

// スポットライト1灯分の光芒を、レイと到達球の交差区間のみマーチして計算
float3 EvaluateSingleSpotVolFog(
    SpotLight light,
    float3 rayOrigin, float3 rayDir,
    float marchEnd, float jitter,
    RaytracingAccelerationStructure scene)
{
    if (light.Intensity <= 0.0f) return 0.0f.xxx;
    
    float tNear, tFar;
    if (!IntersectRaySphere(rayOrigin, rayDir, light.Position, light.Range, tNear, tFar))
    {
        return 0.0f.xxx;
    }
    
    // マーチ区間を[VOLFOG_START_DISTANCE, marchEnd]内にクリップ
    float tStart = max(g_SkyFog.VolFogStartDistance, tNear);
    float tEnd = min(marchEnd, tFar);
    if (tEnd <= tStart) return 0.0f.xxx;
    
    // さらにスポットライトの円錐内部の区間だけへ絞り込む
    if (!ClipRayToSpotCone(
            rayOrigin, rayDir,
            light.Position, light.Direction, light.OuterCos,
            tStart, tEnd))
    {
        return 0.0f.xxx;
    }
    
    // 交差区間の長さに応じてステップ数を動的に決定
    float marchLen = tEnd - tStart;
    float minStepLength = max(g_SkyFog.VolFogMinStepLength, 1.0f);
    uint maxStep = max(g_SkyFog.VolFogStepCount, 1u);
    uint stepCount = clamp((uint) ceil(marchLen / minStepLength), 1u, maxStep);
    float stepSize = marchLen / (float) stepCount;
    
    float rangeSq = light.Range * light.Range;
    float invRange = 1.0f / max(light.Range, EPSILON);
    
    // 高さ減衰が無効なら1ステップあたりの散乱・透過率をループ外で1回だけ計算
    const bool useConstDensity = (g_SkyFog.VolFogHeightFalloff <= 0.0f);
    const float constScatter = 1.0f - exp(-g_SkyFog.VolFogDensity * stepSize);
    const float constStepTrans = exp(-g_SkyFog.VolFogDensity * g_SkyFog.VolFogExtinctionScale * stepSize);
    
    // カメラから交差開始点までの自己減衰を初期透過率として反映
    float preDist = tStart - g_SkyFog.VolFogStartDistance;
    float transmittance = exp(-g_SkyFog.VolFogDensity * g_SkyFog.VolFogExtinctionScale * preDist);
    if (transmittance < VOLFOG_MIN_TRANSMITTANCE) return 0.0f.xxx;
    
    
    // 1ステップごとに蒸散するライト固有の定数係数
    float3 baseLightColor = light.Color * (light.Intensity * g_SkyFog.VolFogScatterStrength);
    float baseLightPeak = max(baseLightColor.r, max(baseLightColor.g, baseLightColor.b));
    if (baseLightPeak <= EPSILON) return 0.0f.xxx;
    
    float3 inScattering = 0.0f.xxx;
    
    [loop]
    for (uint step = 0u; step < stepCount; step++)
    {
        float t = tStart + ((float) step + jitter) * stepSize;
        float3 samplePos = rayOrigin + rayDir * t;
        
        float scatterAmount = constScatter;
        float stepTransmittance = constStepTrans;
        
        if (!useConstDensity)
        {
            float density = EvaluateVolFogDensity(samplePos);
            if (density <= EPSILON) { continue; }
            scatterAmount = 1.0f - exp(-density * stepSize);
            stepTransmittance = exp(-density * g_SkyFog.VolFogExtinctionScale * stepSize);
        }
        
        float3 toLight = light.Position - samplePos;
        float distSq = dot(toLight, toLight);
        if (distSq <= rangeSq && distSq >= EPSILON)
        {
            float invDist = rsqrt(distSq);
            float distance = distSq * invDist;
            float3 L = toLight * invDist;
            float theta = dot(-L, light.Direction);
            
            if (theta >= light.OuterCos)
            {
                float distAtten = saturate(1.0f - (distance * invRange));
                distAtten *= distAtten;
                float spotAtten = smoothstep(light.OuterCos, light.InnerCos, theta);
                float atten = distAtten * spotAtten;

                if (atten >= VOLFOG_MIN_CONTRIB)
                {
                    // シャドウレイ発射前に寄与量を見積もり、視認限界未満なら省略
                    float cosTheta = clamp(dot(rayDir, L), -1.0f, 1.0f);
                    float phase = ComputeVolFogPhase(cosTheta, g_SkyFog.VolFogAnisotropy);
                    float contribScale = transmittance * atten * phase * scatterAmount;
                    
                    if(contribScale * baseLightPeak >= VOLFOG_MIN_RADIANCE
                            && !TraceVolFogShadowRay(scene, samplePos, L, distance))
                    {
                        inScattering += baseLightColor * contribScale;                        
                    }                                        
                }                
            }
        }

        transmittance *= stepTransmittance;
        if (transmittance < VOLFOG_MIN_TRANSMITTANCE) break;
    }

    return inScattering;
}

// カメラ～ヒット地点までのスポットライト散乱光(光芒)をレイマーチングで計算
float3 EvaluateVolumetricLight(
    float3 rayOrigin, float3 rayDir, float rayDistance, uint2 pixelPos,
    RaytracingAccelerationStructure scene)
{
    float marchEnd = min(rayDistance, g_SkyFog.VolFogMaxDistance);
    if (marchEnd <= g_SkyFog.VolFogStartDistance) { return 0.0f.xxx; }

    float jitter = ComputeVolFogJitter(pixelPos);
    float3 totalLight = 0.0f.xxx;
    
    [unroll]
    for (uint i = 0u; i < SPOT_LIGHT_COUNT; i++)
    {
        totalLight += EvaluateSingleSpotVolFog(
            g_spotLight[i], rayOrigin, rayDir, marchEnd, jitter, scene);
    }
    
    return totalLight;
}

#endif