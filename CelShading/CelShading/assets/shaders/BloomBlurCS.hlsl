// ─────────────────────────────────────────────────────────────────────────────
//  BloomBlurCS.hlsl
//  1/4 解像度のブルームバッファに水平または垂直の 9 タップガウシアンブラーを適用する
// ─────────────────────────────────────────────────────────────────────────────
cbuffer BloomBlurCB : register(b0)
{
    float2 g_BlurDir; // (1, 0): 水平ブラー, (0, 1): 垂直ブラー
    float g_Spread; // ぼかし幅倍率
    float g_Padding;
};

RWTexture2D<float4> g_Output      : register(u0);
Texture2D<float4>   g_InputSRV    : register(t0);
SamplerState        g_LinearClamp : register(s0);

static const float GAUSS_WEIGHTS[5] =
{
    0.227027f,
    0.1945946f,
    0.1216216f,
    0.054054f,
    0.016216f
};

[numthreads(8, 8, 1)]
void main( uint3 dtid : SV_DispatchThreadID )
{
    uint w, h;
    g_Output.GetDimensions(w, h);
    if (dtid.x >= w || dtid.y >= h) return;
    
    float2 invSize = 1.0f / float2(w, h);
    float2 uv = (float2(dtid.xy) + 0.5f) * invSize;
    float2 stepUv = g_BlurDir * g_Spread * invSize;

    float3 sum = g_InputSRV.SampleLevel(g_LinearClamp, uv, 0).rgb * GAUSS_WEIGHTS[0];

    [unroll]
    for (int i = 1; i < 5; i++)
    {
        float2 offset = stepUv * (float) i;
        sum += g_InputSRV.SampleLevel(g_LinearClamp, uv + offset, 0).rgb * GAUSS_WEIGHTS[i];
        sum += g_InputSRV.SampleLevel(g_LinearClamp, uv - offset, 0).rgb * GAUSS_WEIGHTS[i];
    }
    
    g_Output[dtid.xy] = float4(sum, 1.0f);

}