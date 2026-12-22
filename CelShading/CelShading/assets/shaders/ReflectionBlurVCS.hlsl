// ─────────────────────────────────────────────────────────────────────────────
//  ReflectionBlurVCS.hlsl
//  Pass 2.5b: 反射中間バッファBに垂直方向の可変幅バイラテラルブラーを適用し、
//             フル解像度の HDR カラーバッファへ直接加算する
// ─────────────────────────────────────────────────────────────────────────────
#include "ReflectionBlur.hlsli"

RWTexture2D<float4> g_HdrOutput : register(u0); // フル解像度HDRバッファ

[numthreads(8, 8, 1)]
void main( uint3 dtid : SV_DispatchThreadID )
{
    uint2 fullDim;
    g_HdrOutput.GetDimensions(fullDim.x, fullDim.y);
    if (dtid.x >= fullDim.x || dtid.y >= fullDim.y) return;
    
    float4 centerGuide = g_ReflGuide.Load(int3(dtid.xy, 0));
    // 非反射ピクセル(キャラ・空・壁など)は何もせず終了
    if (centerGuide.w < 0.0f) return;
    
    uint2 reflDim;
    g_ReflInput.GetDimensions(reflDim.x, reflDim.y);
    uint2 reflScale = ComputeReflScale(fullDim, reflDim);
    int2 centerReflCoord = min(int2(dtid.xy / reflScale), int2(reflDim) - 1);
    
    float4 centerRefl = g_ReflInput.Load(int3(centerReflCoord, 0));
    float centerDist = g_HitDist.Load(int3(dtid.xy, 0));
    float radiusPx = ComputeReflBlurRadiusPx(centerGuide.w, centerDist, centerRefl.a);
    float radiusTexel = radiusPx / (float) reflScale.y;
    
    // フル解像度かつほぼ完全鏡面ならそのまま加算
    if (reflScale.x == 1u && reflScale.y == 1u && radiusTexel < 0.5f)
    {
        g_HdrOutput[dtid.xy] = float4(g_HdrOutput[dtid.xy].rgb + centerRefl.rgb, 1.0f);
        return;
    }
    
    float stepTexel = max(radiusTexel / (float) REFL_BLUR_TAP_RADIUS, 1.0f);
    float sigma = max(radiusTexel * 0.5f, 0.5f);
    float invTwoSig2 = 0.5f / (sigma * sigma);
    
    float3 accumColor = 0.0f.xxx;
    float totalWeight = 0.0f;
    
    [unroll]
    for (int i = -REFL_BLUR_TAP_RADIUS; i <= REFL_BLUR_TAP_RADIUS; ++i)
    {
        int offset = (int) round((float) i * stepTexel);
        int sampleY = clamp(centerReflCoord.y + offset, 0, (int) reflDim.y - 1);
        int2 sampleReflCoord = int2(centerReflCoord.x, sampleY);
        int2 sampleFullCoord = min(sampleReflCoord * int2(reflScale), int2(fullDim) - 1);
        
        float4 sampleGuide = g_ReflGuide.Load(int3(sampleFullCoord, 0));
        float sampleDist = g_HitDist.Load(int3(sampleFullCoord, 0));
        
        float bilateralW = ComputeReflBilateralWeight(centerGuide, centerDist, sampleGuide, sampleDist);
        
        if (bilateralW <= 0.0f) continue;
        
        float d = (float) (sampleY - centerReflCoord.y);
        float spatialW = exp(-(d * d) * invTwoSig2);
        float w = spatialW * bilateralW;
        
        accumColor += g_ReflInput.Load(int3(sampleReflCoord, 0)).rgb * w;
        totalWeight += w;
    }
    
    // 低解像度反射時の輪郭際フォールバック
    if (totalWeight <= REFL_BLUR_WEIGHT_EPS && (reflScale.x > 1u || reflScale.y > 1u))
    {
        [unroll]
        for (int dy = -1; dy <= 1; ++dy)
        {
            [unroll]
            for (int dx = -1; dx <= 1; ++dx)
            {
                int2 sampleReflCoord = clamp(centerReflCoord + int2(dx, dy), int2(0, 0), int2(reflDim) - 1);
                int2 sampleFullCoord = min(sampleReflCoord * int2(reflScale), int2(fullDim) - 1);
                float4 sampleGuide = g_ReflGuide.Load(int3(sampleFullCoord, 0));
                float sampleDist = g_HitDist.Load(int3(sampleFullCoord, 0));
                
                float w = ComputeReflBilateralWeight(centerGuide, centerDist, sampleGuide, sampleDist);
                if (w > 0.0f)
                {
                    accumColor += g_ReflInput.Load(int3(sampleReflCoord, 0)).rgb * w;
                    totalWeight += w;
                }
            }
        }
    }
    
    if (totalWeight > REFL_BLUR_WEIGHT_EPS)
    {
        float3 blurredRefl = accumColor / totalWeight;
        g_HdrOutput[dtid.xy] = float4(g_HdrOutput[dtid.xy].rgb + blurredRefl, 1.0f);
    }
}