// ─────────────────────────────────────────────────────────────────────────────
//  CompositeVolFogCS.hlsl
//  半解像度（1/2 × 1/2）で計算したボリュームフォグ（光芒）を
//  フル解像度に拡大し、主描画の結果へ加算合成する
// ─────────────────────────────────────────────────────────────────────────────

RWTexture2D<float4>      g_Output : register(u0); // フル解像度カラー(上書き加算)
Texture2D<float>     g_HitDistSRV : register(t0); // フル解像度ヒット距離
Texture2D<float4> g_HalfVolFogSRV : register(t1); // 半解像度(RGB：光芒，A：基準距離)

// 距離差によるエッジ保持の鋭さ(小さいほど輪郭で厳しく切り離す)
// ※ シーンの距離スケールに合わせて調整(現状のスケール感なら0.02～0.05付近から確認)
static const float BILATERAL_DEPTH_SIGMA = 0.03f;
static const float WEIGHT_EPSILON        = 1e-5f;

[numthreads(8, 8, 1)]
void main(uint3 dtid : SV_DispatchThreadID)
{
    uint fullW, fullH;
    g_Output.GetDimensions(fullW, fullH);
    if (dtid.x >= fullW || dtid.y >= fullH) { return; }
    
    uint halfW, halfH;
    g_HalfVolFogSRV.GetDimensions(halfW, halfH);
    
    float fullDist = g_HitDistSRV.Load(int3(dtid.xy, 0));
    
    // 半解像度テクセル座標
    float2 halfPos = float2(dtid.xy) * 0.5f;
    int2 baseIdx = int2(floor(halfPos));
    float2 fracPos = frac(halfPos);
    
    // 近傍4点のバイリニア重み
    const int2 offsets[4] = { int2(0, 0), int2(1, 0), int2(0, 1), int2(1, 1) };
    const float bilinearW[4] =
    {
        (1.0f - fracPos.x) * (1.0f - fracPos.y),
        fracPos.x * (1.0f - fracPos.y),
        (1.0f - fracPos.x) * fracPos.y,
        fracPos.x * fracPos.y
    };
    
    const int2 maxHalfCoord = int2(halfW - 1, halfH - 1);
    
    float3 accumFog = 0.0f.xxx;
    float totalWeight = 0.0f;
    
    [unroll]
    for (int i = 0; i < 4; i++)
    {
        int2 sampleIdx = clamp(baseIdx + offsets[i], int2(0, 0), maxHalfCoord);

        float4 sampleData = g_HalfVolFogSRV.Load(int3(sampleIdx, 0));
        
        // 距離差の相対値で深度重みを計算(近景でも遠景でも安定させる)
        float relDiff = abs(fullDist - sampleData.a) / max(fullDist, 1.0f);
        float depthW = exp(-relDiff / BILATERAL_DEPTH_SIGMA);
        
        float w = bilinearW[i] * depthW;
        accumFog += sampleData.rgb * w;
        totalWeight += w;
    }
    
    // 4点全てと深度が大きく離れた極端なエッジでは最寄りテクセルへフォールバック
    float3 finalFog = (totalWeight > WEIGHT_EPSILON)
        ? (accumFog / totalWeight)
        : g_HalfVolFogSRV.Load(int3(clamp(baseIdx, int2(0, 0), maxHalfCoord), 0)).rgb;
    
    float4 color = g_Output[dtid.xy];
    color.rgb += finalFog;
    g_Output[dtid.xy] = color;
}