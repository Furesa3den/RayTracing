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
static const float BILATERAL_DEPTH_SIGMA   = 0.03f; // 深度差のエッジ保持の鋭さ
static const float BILATERAL_SPATIAL_SIGMA = 5.0f; // 空間ぼかしの広がり(大きいほど滑らか)
static const float WEIGHT_EPSILON          = 1e-5f;

[numthreads(8, 8, 1)]
void main(uint3 dtid : SV_DispatchThreadID)
{
    uint fullW, fullH;
    g_Output.GetDimensions(fullW, fullH);
    if (dtid.x >= fullW || dtid.y >= fullH) return;
    
    uint halfW, halfH;
    g_HalfVolFogSRV.GetDimensions(halfW, halfH);
    
    float fullDist = g_HitDistSRV.Load(int3(dtid.xy, 0));
    
    // 対応する半解像度空間での連続座標と最寄り中心テクセル
    float2 halfPos = float2(dtid.xy) * 0.5f;
    int2 centerIdx = int2(floor(halfPos + 0.5f));
    const int2 maxHalfCoord = int2(halfW - 1, halfH - 1);
    
    const float invTwoSigma2 = 0.5f / (BILATERAL_SPATIAL_SIGMA * BILATERAL_SPATIAL_SIGMA);
    
    float3 accumFog = 0.0f.xxx;
    float totalWeight = 0.0f;
        
    [unroll]
    for (int dy = -1; dy < 1; dy++)
    {
        [unroll]
        for (int dx = -1; dx < 1; dx++)
        {
            int2 sampleIdx = clamp(centerIdx + int2(dx, dy), int2(0, 0), maxHalfCoord);

            float4 sampleData = g_HalfVolFogSRV.Load(int3(sampleIdx, 0));
            
            // 空間ガウシアン重み(半解像度テクセル中心からの距離)
            float2 diff = float2(sampleIdx) - halfPos;
            float spatialW = exp(-dot(diff, diff) * invTwoSigma2);
            
            // 深度バイラテラル重み(輪郭のにじみを防止)
            float relDiff = abs(fullDist - sampleData.a) / max(fullDist, 1.0f);
            float depthW = exp(-relDiff / BILATERAL_DEPTH_SIGMA);
        
            float w = spatialW * depthW;
            accumFog += sampleData.rgb * w;
            totalWeight += w;            
        }
    }
    
    // 4点全てと深度が大きく離れた極端なエッジでは最寄りテクセルへフォールバック
    float3 finalFog = (totalWeight > WEIGHT_EPSILON)
        ? (accumFog / totalWeight)
        : g_HalfVolFogSRV.Load(int3(clamp(centerIdx, int2(0, 0), maxHalfCoord), 0)).rgb;
    
    float4 color = g_Output[dtid.xy];
    color.rgb += finalFog;
    g_Output[dtid.xy] = color;
}