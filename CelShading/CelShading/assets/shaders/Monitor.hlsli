#ifndef MONITOR_HLSLI
#define MONITOR_HLSLI

#include "Common.hlsli"

// LODに応じたLED表現の適用率
// 1.0=近景で有効，0.0=遠景で無効
float ComputeMonitorLedFade(float lod)
{
    return saturate(1.0f - lod / g_Monitor.LedFadeEndLod);
}

// 1粒の中を同じ色にするためのセル中心UVを求める
float2 ComputeMonitorLedCellUV(float2 uv, float2 texSize)
{
    float2 cellCount = max(texSize / max(g_Monitor.LedTexelStep, 1.0f), 1.0f.xx);
    return (floor(uv * cellCount) + 0.5f) / cellCount;
}

// 1セル分の平均色を読むためのミップレベルを求める(4テクセル幅ならMip 2)
float ComputeMonitorLedCellLod(float lod)
{
    return max(lod, log2(max(g_Monitor.LedTexelStep, 1.0f)));
}

float ComputeMonitorLedSnapBlend(float ledFade)
{
    return smoothstep(0.0f, g_Monitor.LedSnapBlendWidth, ledFade);
}

// 大型LEDビジョンの発光ドット係数(およそ0.45～1.25)を返す
float EvaluateMonitorLedMask(float2 uv, float lod, float2 texSize)
{
    float lodFade = ComputeMonitorLedFade(lod);
    if (lodFade <= 0.0f) return 1.0f;

    // テクスチャ解像度から格子数を算出し、縦長・横長スクリーン双方で正円を保つ
    float2 gridCoord = uv * (texSize / max(g_Monitor.LedTexelStep, 1.0f));
    float2 cellLocal = frac(gridCoord) - 0.5f;
    
    float dist = length(cellLocal);
    float dotMask = 1.0f - smoothstep(
        g_Monitor.LedRadius,
        g_Monitor.LedRadius + g_Monitor.LedSoftness,
        dist);

    float rawFactor = lerp(1.0f - g_Monitor.LedDarken, 1.0f + g_Monitor.LedCoreBoost, dotMask);
    return lerp(1.0f, rawFactor, lodFade);
}

// 横縞の走査線+ゆっくり流れるリフレッシュ帯の係数を返す
float EvaluateMonitorScanlineMask(float2 uv, float lod, float time)
{
    // 1．細かい水平走査線
    // 遠景ではLODで自動フェード
    float lodFade = saturate(1.0f - lod / g_Monitor.ScanlineFadeEndLod);
    float wave = 0.5f + 0.5f * sin(uv.y * g_Monitor.ScanlineCount * TWO_PI);
    float scanline = lerp(1.0f - g_Monitor.ScanlineStrength, 1.0f, wave);
    scanline = lerp(1.0f, scanline, lodFade);

    // 2．上から下へ流れる柔らかなリフレッシュ帯
    // 遠景でも視認できるようLODフェードしない
    float barPos = frac(uv.y - time * g_Monitor.ScrollSpeed);
    float distToBar = min(barPos, 1.0f - barPos);
    float scrollBand = 1.0f - smoothstep(0.0f, g_Monitor.ScrollWidth, distToBar);
    
    return scanline * (1.0f + scrollBand * g_Monitor.ScrollBoost);
}

// LEDドットと走査線を合算した最終モニターマスク
float EvaluateMonitorMask(float2 uv, float lod, float2 texSize, float time)
{
    float led = EvaluateMonitorLedMask(uv, lod, texSize);
    float scan = EvaluateMonitorScanlineMask(uv, lod, time);
    
    return led * scan;
}

#endif