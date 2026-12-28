// ─────────────────────────────────────────────────────────────────────────────
//  SubCamBilateralCS.hlsl
//  2カメ描画結果 (Raw) に 3x3 バイラテラルフィルタを適用しつつ
//  2倍解像度へアップサンプリングして表示用バッファ (Filtered) へ出力する
// ─────────────────────────────────────────────────────────────────────────────

RWTexture2D<float4> g_Output : register(u0); // 2倍解像度 Filtered 出力(R8G8B8A8_UNORM) 
Texture2D<float4>   g_Input  : register(t0); // 等倍解像度 Raw 入力(R8G8B8A8_UNORM)

cbuffer SubCamUpScaleCB : register(b0)
{
    float g_sptialSigma; // 空間ガウシアン標準偏差(Rawテクセル単位)
    float g_RangeSigma; // 色差バイラテラル標準偏差(sRGB 0..1空間)
    float2 g_Padding;
};

static const float WEIGHT_EPSILON = 1e-5f;

[numthreads(8, 8, 1)]
void main( uint3 dtid : SV_DispatchThreadID )
{
    uint outW, outH;
    g_Output.GetDimensions(outW, outH);
    if (dtid.x >= outW || dtid.y >= outH) return;

    uint rawW, rawH;
    g_Input.GetDimensions(rawW, rawH);
    
    // 出力ピクセル中心に対応する入力(Raw)側の連続座標と最寄り中心テクセル
    float2 uv = (float2(dtid.xy) + 0.5f) / float2(outW, outH);
    float2 rawPos = uv * float2(rawW, rawH) - 0.5f;
    int2 centerIdx = int2(floor(rawPos + 0.5f));
    const int2 maxRawCoord = int2(rawW - 1, rawH - 1);
    
    const float spatialSigma = max(g_sptialSigma, 1e-3f);
    const float rangeSigma = max(g_RangeSigma, 1e-3f);
    const float invTwoSpatial2 = 0.5f / (spatialSigma * spatialSigma);
    const float invTwoRange2 = 0.5f / (rangeSigma * rangeSigma);
    
    int2 clampedCenter = clamp(centerIdx, int2(0, 0), maxRawCoord);
    float3 centerColor = g_Input.Load(int3(clampedCenter, 0)).rgb;
    
    float3 accumColor = 0.0f.xxx;
    float totalWeight = 0.0f;
    
    [unroll]
    for (int dy = -1; dy <= 1; ++dy)
    {
        [unroll]
        for (int dx = -1; dx <= 1; ++dx)
        {
            int2 sampleIdx = clamp(centerIdx + int2(dx, dy), int2(0, 0), maxRawCoord);
            float3 sampleColor = g_Input.Load(int3(sampleIdx, 0)).rgb;
            
            // 空間重み(サブピクセル位置に応じたガウシアン)
            float2 diff = float2(sampleIdx) - rawPos;
            float spatialW = exp(-dot(diff, diff) * invTwoSpatial2);
            
            // レンジ重み(色差に寄るエッジ保持)
            float3 colorDiff = sampleColor - centerColor;
            float rangeW = exp(-dot(colorDiff, colorDiff) * invTwoRange2);
            
            float w = spatialW * rangeW;
            accumColor += sampleColor * w;
            totalWeight += w;
        }

    }
    
    float3 result = (totalWeight > WEIGHT_EPSILON)
        ? (accumColor / totalWeight)
        : centerColor;
    
    g_Output[dtid.xy] = float4(saturate(result), 1.0f);

}