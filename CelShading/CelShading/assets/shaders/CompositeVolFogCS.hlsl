// ─────────────────────────────────────────────────────────────────────────────
//  CompositeVolFogCS.hlsl
//  半解像度（1/2 × 1/2）で計算したボリュームフォグ（光芒）を
//  フル解像度に拡大し、主描画の結果へ加算合成する
// ─────────────────────────────────────────────────────────────────────────────

RWTexture2D<float4> g_Output        : register(u0); // 最終出力 LDR (R8G8B8A8_UNORM / 書き込み専用)
Texture2D<float4>   g_HdrColorSRV   : register(t0); // フル解像度 HDR カラー
Texture2D<float>    g_HitDistSRV    : register(t1); // フル解像度ヒット距離
Texture2D<float4>   g_VolFogSRV     : register(t2); // 低解像度ボリュームフォグ (RGB:光芒, A:基準距離)
Texture2D<float4>   g_BloomSRV      : register(t3); // 1/4 解像度ブルーム結果
SamplerState        g_LinearClamp   : register(s0); // Linear / Clamp サンプラー

cbuffer CompositeCB : register(b0)
{
    float g_BilateralDepthSigma; // 深度差のエッジ保持の鋭さ
    float g_BilateralSpatialSigma; // 空間ぼかしの広がり(大きいほど滑らか)
    float g_BloomIntensity; // ブルームの合成強度
    float g_TonemapExposure; // 露出倍率(全体の明るさ微調整用)
};

// 距離差によるエッジ保持の鋭さ(小さいほど輪郭で厳しく切り離す)
static const float WEIGHT_EPSILON = 1e-5f;

// ACES Filmic トーンマッピング近似(高輝度の芯を滑らかに白へ収束させる)
float3 ACESFilmic(float3 x)
{
    const float a = 2.51f;
    const float b = 0.03f;
    const float c = 2.43f;
    const float d = 0.59f;
    const float e = 0.14f;
    return saturate((x * (a * x + b)) / (x * (c * x + d) + e));
}

float3 LinearToSRGB(float3 lin)
{
    lin = max(lin, 0.0f);
    float3 low = lin * 12.92f;
    float3 high = 1.055f * pow(max(lin, 1e-6f), 1.0f / 2.4f) - 0.055f;
    
    return lerp(low, high, step(0.0031308f, lin));
}

[numthreads(8, 8, 1)]
void main(uint3 dtid : SV_DispatchThreadID)
{
    uint fullW, fullH;
    g_Output.GetDimensions(fullW, fullH);
    if (dtid.x >= fullW || dtid.y >= fullH) return;
    
    uint halfW, halfH;
    g_VolFogSRV.GetDimensions(halfW, halfH);
    
    float fullDist = g_HitDistSRV.Load(int3(dtid.xy, 0));
    
    // ── 1. 低解像度ボリュームフォグの 3x3 バイラテラルアップサンプリング ──
    // 対応する半解像度空間での連続座標と最寄り中心テクセル
    float2 uv = (float2(dtid.xy) + 0.5f) / float2(fullW, fullH);
    float2 fogPos = uv * float2(halfW, halfH) - 0.5f;
    int2 centerIdx = int2(floor(fogPos + 0.5f));
    const int2 maxHalfCoord = int2(halfW - 1, halfH - 1);
    const float spatialSigma = max(g_BilateralSpatialSigma, 1e-3f);
    const float depthSigma = max(g_BilateralDepthSigma, 1e-4f);
    const float invTwoSigma2 = 0.5f / (spatialSigma * spatialSigma);
    
    float3 accumFog = 0.0f.xxx;
    float totalWeight = 0.0f;
        
    [unroll]
    for (int dy = -1; dy <= 1; dy++)
    {
        [unroll]
        for (int dx = -1; dx <= 1; dx++)
        {
            int2 sampleIdx = clamp(centerIdx + int2(dx, dy), int2(0, 0), maxHalfCoord);
            float4 sampleData = g_VolFogSRV.Load(int3(sampleIdx, 0));
            
            // 空間ガウシアン重み(半解像度テクセル中心からの距離)
            float2 diff = float2(sampleIdx) - fogPos;
            float spatialW = exp(-dot(diff, diff) * invTwoSigma2);
            
            // 深度バイラテラル重み(輪郭のにじみを防止)
            float relDiff = abs(fullDist - sampleData.a) / max(fullDist, 1.0f);
            float depthW = exp(-relDiff / depthSigma);
        
            float w = spatialW * depthW;
            accumFog += sampleData.rgb * w;
            totalWeight += w;            
        }
    }
    
    // 4点全てと深度が大きく離れた極端なエッジでは最寄りテクセルへフォールバック
    float3 finalFog = (totalWeight > WEIGHT_EPSILON)
        ? (accumFog / totalWeight)
        : g_VolFogSRV.Load(int3(clamp(centerIdx, int2(0, 0), maxHalfCoord), 0)).rgb;
    
    // ── 2. ブルームのバイリニア拡大サンプリング ──────────────────────────
    float3 bloom = g_BloomSRV.SampleLevel(g_LinearClamp, uv, 0).rgb * g_BloomIntensity;
    
    // ── 3. HDR 空間で加算し、トーンマッピングして最終出力へ書き込む ──────
    float3 hdrColor = g_HdrColorSRV.Load(int3(dtid.xy, 0)).rgb;
    hdrColor += finalFog + bloom;
    
    float3 ldrLinear = ACESFilmic(hdrColor * g_TonemapExposure);
    float3 ldrSrgb = LinearToSRGB(ldrLinear);
    g_Output[dtid.xy] = float4(ldrSrgb, 1.0f);
}