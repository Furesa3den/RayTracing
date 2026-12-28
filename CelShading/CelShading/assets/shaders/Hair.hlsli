#ifndef HAIR_HLSLI
#define HAIR_HLSLI

#include "Common.hlsli"

// ── 毛流れ方向の基準ベクトル ───────────────────────────────────────────────────
static const float3 HAIR_WORLD_DOWN_DIR  = float3(0.0f, -1.0f, 0.0f); // 毛が垂れ下がる基準方向
static const float3 HAIR_POLE_FALLBACK   = float3(0.0f, 0.0f, 1.0f); // 頭頂部(法線が真上)での対比方向

// ── 毛束・繊維ディテール（ApplyHairDetail 用：つるっとした粘土感を消す） ──
static const float HAIR_STRAND_HARMONIC2 = 2.13f; // 中間の毛束の周波数比(周期感を崩す)
static const float HAIR_STRAND_PHASE2    = 1.7f; // 中間の毛束の位相ずれ
static const float HAIR_STRAND_WEIGHT1   = 0.55f; // 太い毛束の重み
static const float HAIR_STRAND_WEIGHT2   = 0.30f; // 中間の毛束の重み
static const float HAIR_STRAND_WEIGHT3   = 0.15f; // 細かい繊維の重み

// ── 毛束のギザつき（シフトマップ代用の簡易ノイズ） ─────────────────────────
static const float HAIR_JITTER_HARMONIC2 = 2.3f; // 2つ目の波の周波数比(周期感を消す)
static const float HAIR_JITTER_PHASE2    = 1.1f; // 2つ目の波の位相ズレ
static const float HAIR_JITTER_WEIGHT1   = 0.65f; // 基本波の重み
static const float HAIR_JITTER_WEIGHT2   = 0.35f; // 2つ目の波の重み

// 法線と直交する接線Tを安全に構築する共通ヘルパー
float3 BuildHairOrthoTangent(float3 normal, float3 worldTangent)
{
    float3 T = worldTangent - normal * dot(worldTangent, normal);
    float lenSq = dot(T, T);
    if (!isfinite(lenSq) || lenSq < EPSILON)
    {
        float3 up = (abs(normal.y)) < UP_AXIS_THRESHOLD ? float3(0, 1, 0) : float3(1, 0, 0);
        return normalize(cross(up, normal));
    }
    return T * rsqrt(lenSq);
}

// 毛束・繊維ディテールを法線とアルベドへ適用
void ApplyHairDetail(float2 uv, float lod, float3 worldTangent,
    inout float3 normal, inout float3 albedo)
{
    // 距離(LOD)によるフェード
    float lodFade = saturate(1.0f - lod / g_Hair.DetailFadeLod);
    
    // 頭頂部にかけてうすくするグラデーション(オブジェクトの傾きにも追従)
    float3 upDir = normalize(mul((float3x3) ObjectToWorld3x4(), -HAIR_WORLD_DOWN_DIR));
    float upDot = saturate(dot(normal, upDir));
    float crownFade = 1.0f - smoothstep(g_Hair.CrownFadeStart, g_Hair.CrownFadeEnd, upDot);
    
    float detailFade = lodFade * crownFade;
    if (detailFade <= 0.0f) { return; }
    
    // 毛流れに直交する軸を求める
    float3 T = BuildHairOrthoTangent(normal, worldTangent);
    float3 B = cross(normal, T);
    bool alongV = g_Hair.StrandAlongV != 0u;
    float3 acrossDir = alongV ? T : B;
    float u = alongV ? uv.x : uv.y;
    
    // 太い毛束+中間+細かい繊維の3周波数を合成
    float p1 = u * g_Hair.StrandFreq * TWO_PI;
    float p2 = u * (g_Hair.StrandFreq * HAIR_STRAND_HARMONIC2) * TWO_PI + HAIR_STRAND_PHASE2;
    float p3 = u * g_Hair.StrandFineFreq * TWO_PI;
    
    // 微分で法線を横方向へわずかに揺らし、毛束ごとの丸み・溝を作る
    float slope = cos(p1) * HAIR_STRAND_WEIGHT1
                + cos(p2) * HAIR_STRAND_WEIGHT2
                + cos(p3) * HAIR_STRAND_WEIGHT3;
    normal = normalize(normal - acrossDir * (slope * g_Hair.StrandBump * detailFade));
    
    // アルベドにもごく薄い縦筋の明暗を乗せて繊維感を出す
    float ridge = sin(p1) * HAIR_STRAND_WEIGHT1
                + sin(p2) * HAIR_STRAND_WEIGHT2
                + sin(p3) * HAIR_STRAND_WEIGHT3;
    albedo *= 1.0f + ridge * g_Hair.StrandAlbedoAmp * detailFade;
}

// ワールド空間の毛流れベクトルを求める
float3 ComputeHairStrandDir(float3 normal, float3 worldTangent)
{
    if (g_Hair.UseWorldDown != 0u)
    {
        // オブジェクトの回転に追従させた下方向ベクトルを法線と直交投影
        float3 downDir = normalize(mul((float3x3) ObjectToWorld3x4(), HAIR_WORLD_DOWN_DIR));
        float3 strand = downDir - normal * dot(downDir, normal);
        float lenSq = dot(strand, strand);
        
        if (!isfinite(lenSq) || lenSq < EPSILON)
        {
            float3 fallback = normalize(mul((float3x3) ObjectToWorld3x4(), HAIR_POLE_FALLBACK));
            strand = fallback - normal * dot(fallback, normal);
            lenSq = dot(strand, strand);
            if (!isfinite(lenSq) || lenSq < EPSILON)
            {
                return float3(1.0f, 0.0f, 0.0f);
            }

        }
        
        return strand * rsqrt(lenSq);
    }
    
    float3 T = BuildHairOrthoTangent(normal, worldTangent);
    return (g_Hair.StrandAlongV != 0u) ? normalize(cross(normal, T)) : T;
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
    float u = (g_Hair.StrandAlongV != 0u) ? uv.x : uv.y;
    float phase = u * g_Hair.JitterFreq * TWO_PI;
    float wave = sin(phase) * HAIR_JITTER_WEIGHT1
    + sin(phase * HAIR_JITTER_HARMONIC2 + HAIR_JITTER_PHASE2) * HAIR_JITTER_WEIGHT2;
    
    return wave * g_Hair.JitterAmp;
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
    float3 normal, float3 worldTangent, float2 uv,
    float3 viewDir, float3 lightDir,
    float3 albedo, float rawNdotL, float specularScale)
{
    if (specularScale <= 0.0f) { return 0.0f.xxx; }
    
    float3 strandDir = ComputeHairStrandDir(normal, worldTangent);
    float jitter = ComputeHairShiftJitter(uv);
    
    // 1次ハイライト（白寄りの細い帯）
    float3 t1 = ShiftHairTangent(strandDir, normal, g_Hair.Spec1Shift + jitter);
    float rawSpec1 = ComputeStrandSpecular(t1, viewDir, lightDir, g_Hair.Spec1Exponent);
    float celSpec1 = smoothstep(g_Hair.Spec1CelMin, g_Hair.Spec1CelMax, rawSpec1);    
    float spec1 = lerp(rawSpec1, celSpec1, g_Hair.Spec1CelBlend);
    
    // 2次ハイライト(髪色よりの太い帯)
    float3 t2 = ShiftHairTangent(strandDir, normal, g_Hair.Spec2Shift + jitter);
    float spec2 = ComputeStrandSpecular(t2, viewDir, lightDir, g_Hair.Spec2Exponent);
    
    // 光が正面から当たる面だけ自然に浮かび上がらせるマスク
    float lightMask = smoothstep(g_Hair.SpecWrapMin, g_Hair.SpecWrapMax, rawNdotL);
    
    // 1次ハイライトの色を髪色ベースに馴染ませる(純白による白浮き防止)
    float3 primaryColor = lerp(albedo, g_Hair.Spec1Color, g_Hair.Spec1WhiteBlend);
    float3 primary = primaryColor * (spec1 * g_Hair.Spec1Scale);
    float3 secondary = (albedo * g_Hair.Spec2AlbedoBoost) * (spec2 * g_Hair.Spec2Scale);
    
    return (primary + secondary) * specularScale * lightMask;
}

// 髪専用の輪郭光(逆光・斜め光での透け感)
float3 EvaluateHairRim(
    float3 normal, float3 viewDir, float3 lightDir,
    float3 albedo, float wrappedNdotL,
    MaterialParam mat)
{
    if (mat.sheen <= 0.0f) { return 0.0f.xxx; }
    
    float NdotV = saturate(dot(normal, viewDir));
    float rim = pow(1.0f - NdotV, g_Hair.RimPower);
    
    // 視線とライトが向かい合う(逆光～横光)ほど毛先が透けて光る
    float backLight = saturate(dot(-viewDir, lightDir) * 0.5f + 0.5f);
    float rimWeight = lerp(g_Hair.RimBacklightMin, 1.0f, backLight)
                    * lerp(g_Hair.RimWrapMin, 1.0f, wrappedNdotL);
    
    float3 rimColor = lerp(albedo * g_Hair.RimAlbedoBoost, mat.sheenColor, g_Hair.RimColorBlend);
    return rimColor * (rim * rimWeight * mat.sheen * g_Hair.RimStrength);
}

#endif