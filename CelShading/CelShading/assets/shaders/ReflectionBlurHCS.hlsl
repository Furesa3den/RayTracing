// ─────────────────────────────────────────────────────────────────────────────
//  ReflectionBlurHCS.hlsl
//  Pass 2.5a: 反射バッファAに水平方向の可変幅バイラテラルブラーを適用し、Bへ出力する
// ─────────────────────────────────────────────────────────────────────────────
#include "ReflectionBlur.hlsli"

RWTexture2D<float4> g_Output : register(u0); // 反射中間バッファB

[numthreads(8, 8, 1)]
void main( uint3 dtid : SV_DispatchThreadID )
{
    uint2 reflDim;
    g_Output.GetDimensions(reflDim.x, reflDim.y);
    if (dtid.x >= reflDim.x || dtid.y >= reflDim.y) return;
    
    uint2 fullDim;
    g_ReflGuide.GetDimensions(fullDim.x, fullDim.y);
    uint2 reflScale = ComputeReflScale(fullDim, reflDim);
    
    int2 centerFull = min(int2(dtid.xy * reflScale), int2(fullDim) - 1);
    float4 centerGuide = g_ReflGuide.Load(int3(centerFull, 0));
    
    // 非反射ピクセルはゼロクリアして即リターン(前フレーム残像を防止)
    if (centerGuide.w < 0.0f)
    {
        g_Output[dtid.xy] = float4(0.0f, 0.0f, 0.0f, REFL_BLUR_NO_HIT_DIST);
        return;
    }
    
    float4 centerRefl = g_ReflInput.Load(int3(dtid.xy, 0));
    float centerDist = g_HitDist.Load(int3(centerFull, 0));
    float radiusPx = ComputeReflBlurRadiusPx(centerGuide.w, centerDist, centerRefl.a);
    float radiusTexel = radiusPx / (float) reflScale.x;
    
    // ほぼ完全鏡面ならコピーのみ
    if (radiusTexel < 0.5f)
    {
        g_Output[dtid.xy] = centerRefl;
        return;
    }
    
    float stepTexel = max(radiusTexel / (float) REFL_BLUR_TAP_RADIUS, 1.0f);
    float sigma = max(radiusTexel * 0.5f, 0.5f);
    float invTwoSig2 = 0.5f / (sigma * sigma);
    
    float3 accumColor = centerRefl.rgb;
    float accumDist = centerRefl.a;
    float totalWeight = 1.0f;

    [unroll]
    for (int i = -REFL_BLUR_TAP_RADIUS; i <= REFL_BLUR_TAP_RADIUS; ++i)
    {
        if (i == 0) continue;
        
        int offset = (int) round((float) i * stepTexel);
        int sampleX = clamp((int) dtid.x + offset, 0, (int) reflDim.x - 1);
        int2 sampleReflCoord = int2(sampleX, (int) dtid.y);
        int2 sampleFullCoord = min(sampleReflCoord * int2(reflScale), int2(fullDim) - 1);
        
        float4 sampleGuide = g_ReflGuide.Load(int3(sampleFullCoord, 0));
        float sampleDist = g_HitDist.Load(int3(sampleFullCoord, 0));
        
        float bilateralW = ComputeReflBilateralWeight(centerGuide, centerDist, sampleGuide, sampleDist);
        if (bilateralW <= 0.0f) continue;
        
        float d = (float) (sampleX - (int) dtid.x);
        float spatialW = exp(-(d * d) * invTwoSig2);
        float w = spatialW * bilateralW;
        
        float4 sampleRefl = g_ReflInput.Load(int3(sampleReflCoord, 0));
        accumColor += sampleRefl.rgb * w;
        accumDist += sampleRefl.a * w;
        totalWeight += w;
    }

    // 近距離コンタクト部が周囲の背景距離に引っ張られてボケないよう最小側を保持
    float outDist = min(centerRefl.a, accumDist / totalWeight);
    g_Output[dtid.xy] = float4(accumColor / totalWeight,outDist);
}