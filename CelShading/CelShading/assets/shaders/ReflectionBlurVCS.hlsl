// ─────────────────────────────────────────────────────────────────────────────
//  ReflectionBlurVCS.hlsl
//  Pass 2.5b: 反射中間バッファBに垂直方向の可変幅バイラテラルブラーを適用し、
//             フル解像度の HDR カラーバッファへ直接加算する
// ─────────────────────────────────────────────────────────────────────────────
#include "ReflectionBlur.hlsli"

RWTexture2D<float4> g_HdrOutput : register(u0); // フル解像度HDRバッファ

void AccumulateReflSample(
    int2 sampleReflCoord,
    uint2 reflScale,
    uint2 fullDim,
    float4 centerGuide,
    float centerDist,
    float spatialWeight,
    inout float3 accumColor,
    inout float totalWeight)
{
    int2 sampleFullCoord = min(sampleReflCoord * int2(reflScale), int2(fullDim) - 1);
    float4 sampleGuide = g_ReflGuide.Load(int3(sampleFullCoord, 0));
    float sampleDist = g_HitDist.Load(int3(sampleFullCoord, 0));
    
    float bilateralW = ComputeReflBilateralWeight(centerGuide, centerDist, sampleGuide, sampleDist);
    if (bilateralW <= 0.0f) return;
    
    float w = spatialWeight * bilateralW;
    accumColor += g_ReflInput.Load(int3(sampleReflCoord, 0)).rgb * w;
    totalWeight += w;
}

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
    const bool isDownscaled = reflScale.x > 1u || reflScale.y > 1u;
    
    float centerDist = g_HitDist.Load(int3(dtid.xy, 0));
    
    // RayGenの代表点がlaunchIndex%reflScale == 0にあるため、連続座標は単純な除算で一致
    float2 reflPosF = float2(dtid.xy) / float2(reflScale);
    int x0 = min((int) floor(reflPosF.x), (int) reflDim.x - 1);
    int x1 = min(x0 + 1, (int) reflDim.x - 1);
    int y0 = min((int) floor(reflPosF.y), (int) reflDim.y - 1);
    int y1 = min(y0 + 1, (int) reflDim.y - 1);
    float fx = saturate(reflPosF.x - (float) x0);
    float fy = saturate(reflPosF.y - (float) y0);
    
    // 接触ハードニング用の反射距離
    // 低解像度時は2x2バイラテラル補間でブロック段差を防ぐ
    float centerReflDist = REFL_BLUR_NO_HIT_DIST;
    float3 upsampledColor = 0.0f.xxx;
    float upsampledWeight = 0.0f;
    
    if (!isDownscaled)
    {
        float4 centerRefl = g_ReflInput.Load(int3(dtid.xy, 0));
        centerReflDist = centerRefl.a;
        upsampledColor = centerRefl.rgb;
        upsampledWeight = 1.0f;
    }
    else
    {
        float accumDist = 0.0f;
        float minValidDist = REFL_BLUR_NO_HIT_DIST;
        
        const int2 coords[4] =
        {
            int2(x0, y0), int2(x1, y0),
            int2(x0, y1), int2(x1, y1)
        };
        const float weights[4] =
        {
            (1.0f - fx) * (1.0f - fy), fx * (1.0f - fy),
            (1.0f - fx) * fy, fx * fy
        };
        
        [unroll]
        for (int k = 0; k < 4; ++k)
        {
            if (weights[k] <= 0.0f) continue;
            
            int2 sampleFullCoord = min(coords[k] * int2(reflScale), int2(fullDim) - 1);
            float4 sampleGuide = g_ReflGuide.Load(int3(sampleFullCoord, 0));
            float sampleDist = g_HitDist.Load(int3(sampleFullCoord, 0));
            
            float bilateralW = ComputeReflBilateralWeight(centerGuide, centerDist, sampleGuide, sampleDist);
            if (bilateralW <= 0.0f) continue;
            
            float w = weights[k] * bilateralW;
            float4 sampleRefl = g_ReflInput.Load(int3(coords[k], 0));
            upsampledColor += sampleRefl.rgb * w;
            accumDist += sampleRefl.a * w;
            minValidDist = min(minValidDist, sampleRefl.a);
            upsampledWeight += w;
        }
        
        if (upsampledWeight > REFL_BLUR_WEIGHT_EPS)
        {
            // 接触部が背景距離に引っ張られないよう最小側寄りに補間
            centerReflDist = min(accumDist / upsampledWeight, minValidDist * 1.5f);
        }
    }
    
    float radiusPx = ComputeReflBlurRadiusPx(centerGuide.w, centerDist, centerReflDist);
    float radiusTexel = radiusPx / (float) reflScale.y;
    
    // ほぼ完全鏡面・接触直近・ブラーOFF時は、計算済みの2x2バイラテラルほかんけっかをそのまま加算
    if (radiusTexel < 0.5f)
    {
        if (upsampledWeight > REFL_BLUR_WEIGHT_EPS)
        {
            float3 sharpRefl = upsampledColor / upsampledWeight;
            g_HdrOutput[dtid.xy] = float4(g_HdrOutput[dtid.xy].rgb + sharpRefl, 1.0f);
            return;
        }
        // 4近傍がすべて非反射面(輪郭の極端な際)の場合は下の3x3フォールバックへ流す
    }
    
    // 垂直ブラー + X方向バイラテラル補間
    float3 accumColor = 0.0f.xxx;
    float totalWeight = 0.0f;
    
    if (radiusTexel >= 0.5f)
    {
        float stepTexel = max(radiusTexel / (float) REFL_BLUR_TAP_RADIUS, 1.0f);
        float sigma = max(radiusTexel * 0.5f, 0.5f);
        float invTwoSig2 = 0.5f / (sigma * sigma);
        
        const bool interpX = (x1 != x0) && (fx > 0.0f);
        const float wx0 = 1.0f - fx;
        const float wx1 = fx;
        
        [unroll]
        for (int i = -REFL_BLUR_TAP_RADIUS; i <= REFL_BLUR_TAP_RADIUS; ++i)
        {
            int sampleY = (int) round(reflPosF.y + (float) i * stepTexel);
            if (sampleY < 0 || sampleY >= (int) reflDim.y) continue;
            
            float dy = (float) sampleY - reflPosF.y;
            float spatialY = exp(-(dy * dy) * invTwoSig2);
            
            AccumulateReflSample(
                int2(x0, sampleY), reflScale, fullDim,
                centerGuide, centerDist, spatialY * wx0,
                accumColor, totalWeight);
            
            if (interpX)
            {
                AccumulateReflSample(
                    int2(x1, sampleY), reflScale, fullDim,
                    centerGuide, centerDist, spatialY * wx1,
                    accumColor, totalWeight);
            }
        }
    }
    
    // 低解像度反射時の輪郭際フォールバック
    if (totalWeight <= REFL_BLUR_WEIGHT_EPS && isDownscaled)
    {
        int2 centerReflCoord = int2(x0, y0);
        [unroll]
        for (int dy = -1; dy <= 1; ++dy)
        {
            [unroll]
            for (int dx = -1; dx <= 1; ++dx)
            {
                int2 sampleReflCoord = clamp(centerReflCoord + int2(dx, dy), int2(0, 0), int2(reflDim) - 1);
                float2 diff = float2(sampleReflCoord) - reflPosF;
                float spatialW = exp(-dot(diff, diff) * 0.5f);
                
                AccumulateReflSample(
                    sampleReflCoord, reflScale, fullDim,
                    centerGuide, centerDist, spatialW,
                    accumColor, totalWeight);
            }
        }
    }
    
    if (totalWeight > REFL_BLUR_WEIGHT_EPS)
    {
        float3 blurredRefl = accumColor / totalWeight;
        g_HdrOutput[dtid.xy] = float4(g_HdrOutput[dtid.xy].rgb + blurredRefl, 1.0f);
    }
}