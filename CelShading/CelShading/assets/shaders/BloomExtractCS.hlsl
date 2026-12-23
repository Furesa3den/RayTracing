// ─────────────────────────────────────────────────────────────────────────────
//  BloomExtractCS.hlsl
//  フル解像度 HDR カラーから高輝度成分をソフトニー抽出し、1/4 解像度へ縮小する
// ─────────────────────────────────────────────────────────────────────────────
cbuffer BloomExtractCB : register(b0)
{
    float g_Threshold; // ブルームを開始する輝度しきい値
    float g_Knee; // しきい値付近を滑らかにつなぐ幅
    float2 g_Padding;
};

RWTexture2D<float4> g_Output      : register(u0); // 1/4解像度ブルーム出力
Texture2D<float4>   g_HdrColorSRV : register(t0); // フル解像度HDR入力
SamplerState        g_LinearClamp : register(s0); // Linear / Clamp サンプラー

static const float EXTRACT_EPSILON = 1e-5f;

float3 ExtractBrightColor(float3 color, float threshold, float knee)
{
    float brightness = max(color.r, max(color.g, color.b));
    float soft = clamp(brightness - threshold + knee, 0.0f, 2.0f * knee);
    soft = (soft * soft) / max(4.0f * knee, EXTRACT_EPSILON);

    float contrib = max(soft, brightness - threshold) / max(brightness, EXTRACT_EPSILON);
    return color * max(contrib, 0.0f);
}

[numthreads(8, 8, 1)]
void main(uint3 dtid : SV_DispatchThreadID )
{
    uint bloomW, bloomH;
    g_Output.GetDimensions(bloomW, bloomH);
    if (dtid.x >= bloomW || dtid.y >= bloomH) return;
    
    uint fullW, fullH;
    g_HdrColorSRV.GetDimensions(fullW, fullH);
    float2 invFull = 1.0f / float2(fullW, fullH);
    float2 scale = float2(fullW, fullH) / float2(bloomW, bloomH);
    
    // 出力テクセル中心に対応する正規化UV
    float2 centerUv = (float2(dtid.xy) + 0.5f) / float2(bloomW, bloomH);
    
    float3 avgColor;
    if (scale.x <= 1.0f && scale.y <= 1.0f)
    {
        // 等倍時はそのまま1点サンプリング
        avgColor = g_HdrColorSRV.SampleLevel(g_LinearClamp, centerUv, 0).rgb;
    }
    else
    {
        float2 offset = (scale * 0.25f) * invFull;
        float3 c0 = g_HdrColorSRV.SampleLevel(g_LinearClamp, centerUv + float2(-offset.x, -offset.y) * invFull, 0).rgb;
        float3 c1 = g_HdrColorSRV.SampleLevel(g_LinearClamp, centerUv + float2(offset.x, -offset.y) * invFull, 0).rgb;
        float3 c2 = g_HdrColorSRV.SampleLevel(g_LinearClamp, centerUv + float2(-offset.x, offset.y) * invFull, 0).rgb;
        float3 c3 = g_HdrColorSRV.SampleLevel(g_LinearClamp, centerUv + float2(offset.x, offset.y) * invFull, 0).rgb;

        avgColor = (c0 + c1 + c2 + c3) * 0.25f;
        
    }
    
    float3 bright = ExtractBrightColor(avgColor, g_Threshold, g_Knee);

    g_Output[dtid.xy] = float4(bright, 1.0f);
}