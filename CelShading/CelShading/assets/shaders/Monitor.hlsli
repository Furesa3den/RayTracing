#ifndef MONITOR_HLSLI
#define MONITOR_HLSLI

#include "Common.hlsli"

// ── LED ドット設定 ───────────────────────────────────────────────────────────
static const float MONITOR_LED_TEXEL_STEP   = 8.0f; // テクスチャ何テクセルごとに1LEDを配置するか(小さいほど細かい)
static const float MONITOR_LED_RADIUS       = 0.28f; // LED発光部の半径(最大0.5)
static const float MONITOR_LED_SOFTNESS     = 0.28f; // ドット境界の柔らかさ
static const float MONITOR_LED_DARKEN       = 1.00f; // ドット間の暗い隙間の暗さ(0.0=なし，1.0=真っ黒)
static const float MONITOR_LED_CORE_BOOST   = 0.25f; // ドット中心の明るさ補正(全体の暗くなりすぎを防ぐ)
static const float MONITOR_LED_FADE_END_LOD = 3.5f; // モアレ防止のためLED粒間を消しきるLOD上限

// 大型LEDビジョンの発光ドット係数(およそ0.45～1.25)を返す
float EvaluateMonitorLedMask(float2 uv, float lod, float2 texSize)
{
    float lodFade = saturate(1.0f - lod / MONITOR_LED_FADE_END_LOD);
    if (lodFade <= 0.0f) return 1.0f;

    // テクスチャ解像度から格子数を算出し、縦長・横長スクリーン双方で正円を保つ
    float2 gridCoord = uv * (texSize / max(MONITOR_LED_TEXEL_STEP, 1.0f));
    float2 cellLocal = frac(gridCoord) - 0.5f;
    
    float dist = length(cellLocal);
    float dotMask = 1.0f - smoothstep(
        MONITOR_LED_RADIUS,
        MONITOR_LED_RADIUS + MONITOR_LED_SOFTNESS,
        dist);

    float rawFactor = lerp(1.0f - MONITOR_LED_DARKEN, 1.0f + MONITOR_LED_CORE_BOOST, dotMask);
    return lerp(1.0f, rawFactor, lodFade);
}

#endif