#ifndef HAIR_HLSLI
#define HAIR_HLSLI

#include "Common.hlsli"

// ── 毛流れ方向の基準ベクトル ───────────────────────────────────────────────────
// true: ワールド下方向ベクトルを基準にする(UVの向きに依存せず綺麗な横帯になる)
// false： メッシュの頂点Tangentを基準にする(従来のUVベース)
static const bool HAIR_USE_WORLD_DOWN = true;
// モデルによって毛流れが UV の V 方向（縦）か U 方向（横）かが異なる。
// もし天使の輪が「縦線」になってしまった場合は 1 と 0 を入れ替える。
static const bool HAIR_STRAND_ALONG_V           = true;
static const float3 HAIR_WORLD_DOWN_DIR         = float3(0.0f, -1.0f, 0.0f); // 毛が垂れ下がる基準方向
static const float3 HAIR_POLE_FALLBACK          = float3(0.0f, 0.0f, 1.0f); // 頭頂部(法線が真上)での対比方向
static const float HAIR_SPEC_DIFFUSE_SUPPRESS   = 0.60f; // 拡散反射が明るい箇所でハイライトを抑える割合

// ── 毛束・繊維ディテール（ApplyHairDetail 用：つるっとした粘土感を消す） ──
static const float HAIR_DETAIL_FADE_LOD     = 5.0f; // 遷移ディテールが消えるLOD上限(モアレ防止)
static const float HAIR_STRAND_FREQ         = 45.0f; // 太めの毛束の細かさ
static const float HAIR_STRAND_HARMONIC2    = 2.13f; // 中間の毛束の周波数比(周期感を崩す)
static const float HAIR_STRAND_PHASE2       = 1.7f; // 中間の毛束の位相ずれ
static const float HAIR_STRAND_FINE_FREQ    = 160.0f; // 細かい髪の遷移の細かさ
static const float HAIR_STRAND_WEIGHT1      = 0.55f; // 太い毛束の重み
static const float HAIR_STRAND_WEIGHT2      = 0.30f; // 中間の毛束の重み
static const float HAIR_STRAND_WEIGHT3      = 0.15f; // 細かい繊維の重み
static const float HAIR_STRAND_BUMP         = 0.14f; // 毛束の凹凸に寄る法線揺らぎの強さ
static const float HAIR_STRAND_ALBEDO_AMP   = 0.045f; // 毛束の縦筋による明暗の幅
// 頭頂部のシーム目立ち防止(法線が上を向くほどディテールを薄くする)
// dot(normal, upDir)の値(0.0=真横，0.5=斜め30゜，1.0=真上)
static const float HAIR_CROWN_FADE_START    = 0.3f; // ディテールが薄くなり始める上向き度合い
static const float HAIR_CROWN_FADE_END      = 0.65f; // ディテールが完全に消える上向き度合い

// ── 1次ハイライト（表面反射：白っぽく細い芯の帯） ─────────────────────────
static const float HAIR_SPEC1_SHIFT         = -0.05f; // 帯の上下位置(負で上寄り/正で下寄り)
static const float HAIR_SPEC1_EXPONENT      = 90.0f; // 帯の細さ(大きいほど鋭く細い)
static const float HAIR_SPEC1_SCALE         = 0.22f; // 強さ
static const float HAIR_SPEC1_WHITE_BLEND   = 0.30f; // 髪色に混ぜる白の割合(1.0=純白)
static const float3 HAIR_SPEC1_COLOR        = float3(1.0f, 0.96f, 0.88f);

// 1次ハイライトのみセル調のくっきりエッジにする割合(0.0=滑らか，1.0=くっきり)
static const float HAIR_SPEC1_CEL_BLEND = 0.35f;
static const float HAIR_SPEC1_CEL_MIN   = 0.30f;
static const float HAIR_SPEC1_CEL_MAX   = 0.55f;

// ── 2次ハイライト（内部散乱：髪色が乗った太めの帯） ───────────────────────
static const float HAIR_SPEC2_SHIFT         = -0.18f; // 1次ハイライト寄り少しずらす
static const float HAIR_SPEC2_EXPONENT      = 20.0f; // 1次寄り太く広げる
static const float HAIR_SPEC2_SCALE         = 0.28f; // 強さ
static const float HAIR_SPEC2_ALBEDO_BOOST  = 1.05f; // 髪色を少し明るくして乗せる倍率

// ── 毛束のギザつき（シフトマップ代用の簡易ノイズ） ─────────────────────────
static const float HAIR_JITTER_FREQ         = 35.0f; // 毛束の細かさ(大きいほど細かいギザ付き)
static const float HAIR_JITTER_AMP          = 0.08f; // ギザ付きの上下揺れ幅(0.0で一直線の帯)
static const float HAIR_JITTER_HARMONIC2    = 2.3f; // 2つ目の波の周波数比(周期感を消す)
static const float HAIR_JITTER_PHASE2       = 1.1f; // 2つ目の波の位相ズレ
static const float HAIR_JITTER_WEIGHT1      = 0.65f; // 基本波の重み
static const float HAIR_JITTER_WEIGHT2      = 0.35f; // 2つ目の波の重み

// ── 光が当たる面へのフェード境界 ───────────────────────────────────────────
static const float HAIR_SPEC_WRAP_MIN = -0.15f; // 裏面側でハイライトが消える境界
static const float HAIR_SPEC_WRAP_MAX = 0.25f; // 正面側でハイライトが最大になる境界

// ── 輪郭の透過感（リムライト） ───────────────────────────────────────────────
static const float HAIR_RIM_POWER           = 3.5f; // 輪郭の細さ(大きいほどフチだけ光る)
static const float HAIR_RIM_STRENGTH        = 0.35f; // 輪郭の透け光の強さ
static const float HAIR_RIM_BACKLIGHT_MIN   = 0.25f; // 正面光でも残す最低リム割合
static const float HAIR_RIM_WRAP_MIN        = 0.35f; // 影側でも残す最低リム割合
static const float HAIR_RIM_ALBEDO_BOOST    = 1.15f; // リムに乗せる髪色の明るさ倍率
static const float HAIR_RIM_COLOR_BLEND     = 0.40f; // 髪色とsheenColorの混合比率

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
    float lodFade = saturate(1.0f - lod / HAIR_DETAIL_FADE_LOD);
    
    // 頭頂部にかけてうすくするグラデーション(オブジェクトの傾きにも追従)
    float3 upDir = normalize(mul((float3x3) ObjectToWorld3x4(), -HAIR_WORLD_DOWN_DIR));
    float upDot = saturate(dot(normal, upDir));
    float crownFade = 1.0f - smoothstep(HAIR_CROWN_FADE_START, HAIR_CROWN_FADE_END, upDot);
    
    float detailFade = lodFade * crownFade;
    if (detailFade <= 0.0f) { return; }
    
    // 毛流れに直交する軸を求める
    float3 T = BuildHairOrthoTangent(normal, worldTangent);
    float3 B = cross(normal, T);
    float3 acrossDir = HAIR_STRAND_ALONG_V ? T : B;
    float u = HAIR_STRAND_ALONG_V ? uv.x : uv.y;
    
    // 太い毛束+中間+細かい繊維の3周波数を合成
    float p1 = u * HAIR_STRAND_FREQ * TWO_PI;
    float p2 = u * (HAIR_STRAND_FREQ * HAIR_STRAND_HARMONIC2) * TWO_PI + HAIR_STRAND_PHASE2;
    float p3 = u * HAIR_STRAND_FINE_FREQ * TWO_PI;
    
    // 微分で法線を横方向へわずかに揺らし、毛束ごとの丸み・溝を作る
    float slope = cos(p1) * HAIR_STRAND_WEIGHT1
                + cos(p2) * HAIR_STRAND_WEIGHT2
                + cos(p3) * HAIR_STRAND_WEIGHT3;
    normal = normalize(normal - acrossDir * (slope * HAIR_STRAND_BUMP * detailFade));
    
    // アルベドにもごく薄い縦筋の明暗を乗せて繊維感を出す
    float ridge = sin(p1) * HAIR_STRAND_WEIGHT1
                + sin(p2) * HAIR_STRAND_WEIGHT2
                + sin(p3) * HAIR_STRAND_WEIGHT3;
    albedo *= 1.0f + ridge * HAIR_STRAND_ALBEDO_AMP * detailFade;
}

// ワールド空間の毛流れベクトルを求める
float3 ComputeHairStrandDir(float3 normal, float3 worldTangent)
{
    if (HAIR_USE_WORLD_DOWN)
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
    float3 normal, float3 worldTangent, float2 uv,
    float3 viewDir, float3 lightDir,
    float3 albedo, float rawNdotL, float specularScale)
{
    if (specularScale <= 0.0f) { return float3(0.0f, 0.0f, 0.0f); }
    
    float3 strandDir = ComputeHairStrandDir(normal, worldTangent);
    float jitter = ComputeHairShiftJitter(uv);
    
    // 1次ハイライト（白寄りの細い帯）
    float3 t1 = ShiftHairTangent(strandDir, normal, HAIR_SPEC1_SHIFT + jitter);
    float rawSpec1 = ComputeStrandSpecular(t1, viewDir, lightDir, HAIR_SPEC1_EXPONENT);
    float celSpec1 = smoothstep(HAIR_SPEC1_CEL_MIN, HAIR_SPEC1_CEL_MAX, rawSpec1);    
    float spec1 = lerp(rawSpec1, celSpec1, HAIR_SPEC1_CEL_BLEND);
    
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

// 髪専用の輪郭光(逆光・斜め光での透け感)
float3 EvaluateHairRim(
    float3 normal, float3 viewDir, float3 lightDir,
    float3 albedo, float wrappedNdotL,
    MaterialParam mat)
{
    if (mat.sheen <= 0.0f) { return float3(0.0f, 0.0f, 0.0f); }
    
    float NdotV = saturate(dot(normal, viewDir));
    float rim = pow(1.0f - NdotV, HAIR_RIM_POWER);
    
    // 視線とライトが向かい合う(逆光～横光)ほど毛先が透けて光る
    float backLight = saturate(dot(-viewDir, lightDir) * 0.5f + 0.5f);
    float rimWeight = lerp(HAIR_RIM_BACKLIGHT_MIN, 1.0f, backLight)
                    * lerp(HAIR_RIM_WRAP_MIN, 1.0f, wrappedNdotL);
    
    float3 rimColor = lerp(albedo * HAIR_RIM_ALBEDO_BOOST, mat.sheenColor, HAIR_RIM_COLOR_BLEND);
    return rimColor * (rim * rimWeight * mat.sheen * HAIR_RIM_STRENGTH);
}

#endif