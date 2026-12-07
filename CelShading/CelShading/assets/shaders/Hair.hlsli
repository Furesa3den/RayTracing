#ifndef HAIR_HLSLI
#define HAIR_HLSLI

#include "Common.hlsli"

// ── 毛流れ方向の基準ベクトル ───────────────────────────────────────────────────
// true: ワールド下方向ベクトルを基準にする(UVの向きに依存せず綺麗な横帯になる)
// false： メッシュの頂点Tangentを基準にする(従来のUVベース)
static const bool HAIR_USE_WORLD_DOWN = true;
// モデルによって毛流れが UV の V 方向（縦）か U 方向（横）かが異なる。
// もし天使の輪が「縦線」になってしまった場合は 1 と 0 を入れ替える。
static const bool HAIR_STRAND_ALONG_V = true;
static const float3 HAIR_WORLD_DOWN_DIR = float3(0.0f, -1.0f, 0.0f); // 毛が垂れ下がる基準方向
static const float3 HAIR_POLE_FALLBACK = float3(0.0f, 0.0f, 1.0f); // 頭頂部(法線が真上)での対比方向
static const float HAIR_SPEC_DIFFUSE_SUPPRESS = 0.65f; // 拡散反射が明るい箇所でハイライトを抑える割合

// ── 1次ハイライト（表面反射：白っぽく細い芯の帯） ─────────────────────────
static const float HAIR_SPEC1_SHIFT = -0.05f; // 帯の上下位置(負で上寄り/正で下寄り)
static const float HAIR_SPEC1_EXPONENT = 100.0f; // 帯の細さ(大きいほど鋭く細い)
static const float HAIR_SPEC1_SCALE = 0.16f; // 強さ
static const float HAIR_SPEC1_WHITE_BLEND = 0.50f; // 髪色に混ぜる白の割合(1.0=純白)
static const float3 HAIR_SPEC1_COLOR = float3(1.0f, 0.98f, 0.95f);

// ── 2次ハイライト（内部散乱：髪色が乗った太めの帯） ───────────────────────
static const float HAIR_SPEC2_SHIFT = -0.18f; // 1次ハイライト寄り少しずらす
static const float HAIR_SPEC2_EXPONENT = 24.0f; // 1次寄り太く広げる
static const float HAIR_SPEC2_SCALE = 0.20f; // 強さ
static const float HAIR_SPEC2_ALBEDO_BOOST = 1.00f; // 髪色を少し明るくして乗せる倍率

// ── 毛束のギザつき（シフトマップ代用の簡易ノイズ） ─────────────────────────
static const float HAIR_JITTER_FREQ = 35.0f; // 毛束の細かさ(大きいほど細かいギザ付き)
static const float HAIR_JITTER_AMP = 0.08f; // ギザ付きの上下揺れ幅(0.0で一直線の帯)
static const float HAIR_JITTER_HARMONIC2 = 2.3f; // 2つ目の波の周波数比(周期感を消す)
static const float HAIR_JITTER_PHASE2 = 1.1f; // 2つ目の波の位相ズレ
static const float HAIR_JITTER_WEIGHT1 = 0.65f; // 基本波の重み
static const float HAIR_JITTER_WEIGHT2 = 0.35f; // 2つ目の波の重み

// ── 光が当たる面へのフェード境界 ───────────────────────────────────────────
static const float HAIR_SPEC_WRAP_MIN = -0.15f; // 裏面側でハイライトが消える境界
static const float HAIR_SPEC_WRAP_MAX = 0.25f; // 正面側でハイライトが最大になる境界

// ワールド空間の毛流れベクトルを求める
float3 ComputeHairStrandDir(float3 normal, float3 worldTangent)
{
    if (HAIR_USE_WORLD_DOWN)
    {
        // 1．下方向ベクトルから法線成分を差し引き、面に沿った「上から下への流れ」を作る
        float3 downDir = normalize(mul((float3x3) ObjectToWorld3x4(), HAIR_WORLD_DOWN_DIR));
        float3 strand = HAIR_WORLD_DOWN_DIR - normal * dot(HAIR_WORLD_DOWN_DIR, normal);
        float lenSq = dot(strand, strand);
        
        // 2．頭頂部など法線がほぼ真上(または真下)の特異点では対比軸へフォールバックする
        if (!isfinite(lenSq) || lenSq < EPSILON)
        {
            strand = HAIR_POLE_FALLBACK - normal * dot(HAIR_POLE_FALLBACK, normal);
            lenSq = dot(strand, strand);
            if (!isfinite(lenSq) || lenSq < EPSILON)
            {
                return float3(1.0f, 0.0f, 0.0f);
            }
        }
        
        return strand * rsqrt(lenSq);
    }
    
    // 法線と直交する接線Tを構築(Tangent未設定時のフォールバック付き)
    float3 T = worldTangent - normal * dot(worldTangent, normal);
    float lenSq = dot(T, T);
    if (!isfinite(lenSq) || lenSq < EPSILON)
    {
        float3 up = (abs(normal.y) < UP_AXIS_THRESHOLD) ? float3(0, 1, 0) : float3(1, 0, 0);
        T = normalize(cross(up, normal));
    }
    else
    {
        T = T * rsqrt(lenSq);
    }
    
    // UVのV方向が毛流れなら従接線B、U方向なら接線Tを返す
    return HAIR_STRAND_ALONG_V ? normalize(cross(normal, T)) : T;
}

// 毛流れベクトルを法線方向にずらす(キューティクルの傾き・帯の位置調整)
float3 ShiftHairTangent(float3 strandDir, float3 normal, float shift)
{
    return normalize(strandDir + normal * shift);
}

// UVから毛束毎のギザ付きシフト量(-HAIR_JITTER_AMP～+HAIR_JITTER_AMP)を生成
float ComputeHairShiftJitter(float2 uv)
{
    // 毛流れに直交する方向のUV座標を使う
    float u = HAIR_STRAND_ALONG_V ? uv.x : uv.y;
    float phase = u * HAIR_JITTER_FREQ * TWO_PI;
    float wave = sin(phase) * HAIR_JITTER_WEIGHT1
    + sin(phase * HAIR_JITTER_HARMONIC2 + HAIR_JITTER_PHASE2) * HAIR_JITTER_WEIGHT2;
    
    return wave * HAIR_JITTER_AMP;
}

// Kajiya-Kay単層ハイライト強度(0.0～1.0)
float ComputeStrandSpecular(float3 shiftedT, float3 viewDir, float3 lightDir, float exponent)
{
    float3 H = normalize(lightDir + viewDir);
    float dotTH = dot(shiftedT, H);
    float sinTH = sqrt(max(0.0f, 1.0f - dotTH * dotTH));
    
    float spec = pow(max(sinTH, POW_MIN_EPSILON), exponent);
    
    return smoothstep(0.35f, 0.55f, spec);
}

float3 EvaluateHairSpecular(
    float3 normal,
    float3 worldTangent,
    float2 uv,
    float3 viewDir,
    float3 lightDir,
    float3 albedo,
    float rawNdotL,
    float specularScale)
{
    if (specularScale <= 0.0f) { return float3(0.0f, 0.0f, 0.0f); }
    
    float3 strandDir = ComputeHairStrandDir(normal, worldTangent);
    float jitter = ComputeHairShiftJitter(uv);
    
    // 1次ハイライト（白寄りの細い帯）
    float3 t1 = ShiftHairTangent(strandDir, normal, HAIR_SPEC1_SHIFT + jitter);
    float spec1 = ComputeStrandSpecular(t1, viewDir, lightDir, HAIR_SPEC1_EXPONENT);
    
    // 2次ハイライト(髪色よりの太い帯)
    float3 t2 = ShiftHairTangent(strandDir, normal, HAIR_SPEC2_SHIFT + jitter);
    float spec2 = ComputeStrandSpecular(t2, viewDir, lightDir, HAIR_SPEC2_EXPONENT);
    
    // 光が正面から当たる面だけ自然に浮かび上がらせるマスク
    float lightMask = smoothstep(HAIR_SPEC_WRAP_MIN, HAIR_SPEC_WRAP_MAX, rawNdotL);
    
    // 1次ハイライトの色を髪色ベースに馴染ませる(純白による白浮き防止)
    float3 primaryColor = lerp(albedo, HAIR_SPEC1_COLOR, HAIR_SPEC1_WHITE_BLEND);
    float3 primary = primaryColor * (spec1 * HAIR_SPEC1_SCALE);
    float3 secondary = (albedo * HAIR_SPEC2_ALBEDO_BOOST) * (spec2 * HAIR_SPEC2_SCALE);
    
    return (primary + secondary) * specularScale * lightMask;
}

#endif