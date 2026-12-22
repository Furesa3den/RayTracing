#ifndef REFLECTION_BLUR_HLSLI
#define REFLECTION_BLUR_HLSLI

cbuffer ReflBlurCB : register(b0)
{
    float g_BlurScale;       // ぼかし幅の全体倍率
    float g_MaxRadiusPx;     // フル解像度換算の最大ぼかし半径[px]
    float g_NormalThreshold; // 法線バイラテラル下限(dot(n0, n1))
    float g_DepthThreshold;  // 相対深度差の許容上限
};

Texture2D<float4> g_ReflInput : register(t0); // RGB: 反射色，A: 反射ヒット距離
Texture2D<float4> g_ReflGuide : register(t1); // XYZ: 法線，W: roughness
Texture2D<float>  g_HitDist   : register(t2); // 1次ヒット距離

static const int REFL_BLUR_TAP_RADIUS = 4;
static const float REFL_BLUR_NO_HIT_DIST = 10000.0f;
static const float REFL_BLUR_WEIGHT_EPS = 1e-5f;

// フル解像度と反射バッファ解像度空縮小率を求める
uint2 ComputeReflScale(uint2 fullDim, uint2 reflDim)
{
    return max((fullDim + reflDim - 1u) / max(reflDim, uint2(1u, 1u)), uint2(1u, 1u));
}

// roughnessに応じたフル解像度換算のぼかし半径[px]
float ComputeReflBlurRadiusPx(float roughness)
{
    float r2 = roughness * roughness;
    return clamp(r2 * g_BlurScale * g_MaxRadiusPx, 0.0f, g_MaxRadiusPx);
}

// 法線・深度・非反射マスクによるバイラテラル重み(0.0=境界を跨ぐため除外)
float ComputeReflBilateralWeight(
    float4 centerGuide, float centereDist,
    float4 sampleGuide, float sampleDist)
{
    // 非反射面からは絶対に色を拾わない
    if (sampleGuide.w < 0.0f) return 0.0f;
    
    // 法線差チェック(床と壁・段差の境界を保護)
    float nDot = dot(centerGuide.xyz, sampleGuide.xyz);
    if (nDot < g_NormalThreshold) return 0.0f;

    // 相対深度差チェック(キャラ輪郭・奥行き段差を保護)
    float relDepth = abs(centereDist - sampleDist) / max(centereDist, 1.0f);
    if (relDepth > g_DepthThreshold) return 0.0f;

    float normalW = saturate((nDot - g_NormalThreshold) / max(1.0f - g_NormalThreshold, REFL_BLUR_WEIGHT_EPS));
    float depthW = exp(-relDepth / max(g_DepthThreshold * 0.5f, REFL_BLUR_WEIGHT_EPS));
    return normalW * depthW;
}

#endif