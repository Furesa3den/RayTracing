#ifndef MONITOR_HLSLI
#define MONITOR_HLSLI

#include "Common.hlsli"

// ── LED ドット設定 ───────────────────────────────────────────────────────────
static const float MONITOR_LED_TEXEL_STEP        = 8.0f; // テクスチャ何テクセルごとに1LEDを配置するか(小さいほど細かい)
static const float MONITOR_LED_RADIUS            = 0.34f; // LED発光部の半径(最大0.5)
static const float MONITOR_LED_SOFTNESS          = 0.05f; // ドット境界の柔らかさ
static const float MONITOR_LED_DARKEN            = 1.00f; // ドット間の暗い隙間の暗さ(0.0=なし，1.0=真っ黒)
static const float MONITOR_LED_CORE_BOOST        = 0.25f; // ドット中心の明るさ補正(全体の暗くなりすぎを防ぐ)
static const float MONITOR_LED_FADE_END_LOD      = 2.0f; // モアレ防止のためLED粒間を消しきるLOD上限
static const float MONITOR_LED_SNAP_BLEND_WIDTH  = 0.25f; // この値以下になったら元テクスチャへ戻し始める

// ── 走査線（スキャンライン）設定 ─────────────────────────────────────────────
static const float MONITOR_SCANLINE_COUNT        = 180.0f; // 画面縦方向の横縞本数
static const float MONITOR_SCANLINE_STRENGTH     = 0.18f; // 横縞の暗さ(0.0=なし)
static const float MONITOR_SCANLINE_FADE_END_LOD = 3.0f; // 遠景モアレ防止のフェード上限LOD

// ── ゆっくり流れるリフレッシュ帯（通電感） ────────────────────────────────────
static const float MONITOR_SCROLL_SPEED          = 0.18f; // 1秒間に画面の何割を流れるか
static const float MONITOR_SCROLL_WIDTH          = 0.12f; // 明るい帯の太さ(UV比率)
static const float MONITOR_SCROLL_BOOST          = 0.15f; // 帯が通過する瞬間の明るさ加算倍率

// LODに応じたLED表現の適用率
// 1.0=近景で有効，0.0=遠景で無効
float ComputeMonitorLedFade(float lod)
{
    return saturate(1.0f - lod / MONITOR_LED_FADE_END_LOD);
}

// 1粒の中を同じ色にするためのセル中心UVを求める
float2 ComputeMonitorLedCellUV(float2 uv, float2 texSize)
{
    float2 cellCount = max(texSize / max(MONITOR_LED_TEXEL_STEP, 1.0f), 1.0f.xx);
    return (floor(uv * cellCount) + 0.5f) / cellCount;
}

// 1セル分の平均色を読むためのミップレベルを求める(4テクセル幅ならMip 2)
float ComputeMonitorLedCellLod(float lod)
{
    return max(lod, log2(max(MONITOR_LED_TEXEL_STEP, 1.0f)));
}

float ComputeMonitorLedSnapBlend(float ledFade)
{
    return smoothstep(0.0f, MONITOR_LED_SNAP_BLEND_WIDTH, ledFade);
}

// 大型LEDビジョンの発光ドット係数(およそ0.45～1.25)を返す
float EvaluateMonitorLedMask(float2 uv, float lod, float2 texSize)
{
    float lodFade = ComputeMonitorLedFade(lod);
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

// 横縞の走査線+ゆっくり流れるリフレッシュ帯の係数を返す
float EvaluateMonitorScanlineMask(float2 uv, float lod, float time)
{
    // 1．細かい水平走査線
    // 遠景ではLODで自動フェード
    float lodFade = saturate(1.0f - lod / MONITOR_SCANLINE_FADE_END_LOD);
    float wave = 0.5f + 0.5f * sin(uv.y * MONITOR_SCANLINE_COUNT * TWO_PI);
    float scanline = lerp(1.0f - MONITOR_SCANLINE_STRENGTH, 1.0f, wave);
    scanline = lerp(1.0f, scanline, lodFade);

    // 2．上から下へ流れる柔らかなリフレッシュ帯
    // 遠景でも視認できるようLODフェードしない
    float barPos = frac(uv.y - time * MONITOR_SCROLL_SPEED);
    float distToBar = min(barPos, 1.0f - barPos);
    float scrollBand = 1.0f - smoothstep(0.0f, MONITOR_SCROLL_WIDTH, distToBar);
    
    return scanline * (1.0f + scrollBand * MONITOR_SCROLL_BOOST);
}

// LEDドットと走査線を合算した最終モニターマスク
float EvaluateMonitorMask(float2 uv, float lod, float2 texSize, float time)
{
    float led = EvaluateMonitorLedMask(uv, lod, texSize);
    float scan = EvaluateMonitorScanlineMask(uv, lod, time);
    
    return led * scan;
}

#endif