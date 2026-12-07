#ifndef FABRIC_HLSLI
#define FABRIC_HLSLI

#include "Common.hlsli"

// ── 織り目（Weave）ディテール ─────────────────────────────────────────────
static const float WEAVE_FADE_END_LOD = 4.0f; // 織り目が完全に消える LOD 値（モアレ防止）
static const float WEAVE_BUMP_STRENGTH = 0.10f; // 織り目による法線凹凸の強さ (目安: 0.15～0.35)
static const float WEAVE_ALBEDO_AMP = 0.01f; // 織り目によるアルベド明暗の変化幅

// ── 厚塗りテクスチャの影緩和（デライト） ──────────────────────────────────
static const float DELIGHT_GAMMA = 0.88f; // 暗部を持ち上げるガンマ値 (<1.0 で影を和らげる)
static const float DELIGHT_BLEND = 0.15f; // 元の色と影緩和後の色のブレンド率

// ── Oren-Nayar 定性近似モデルの理論係数 ────────────────────────────────────
static const float OREN_NAYAR_A_SCALE = 0.50f; // ベース拡散項Aの減衰係数
static const float OREN_NAYAR_A_OFFSET = 0.33f; // ベース拡散項Aの分母オフセット
static const float OREN_NAYAR_B_SCALE = 0.45f; // 後方散乱項Bの強度係数
static const float OREN_NAYAR_B_OFFSET = 0.09f; // 後方散乱項Bの分母オフセット

// ── 起毛の輪郭光沢（Sheen） ───────────────────────────────────────────────
static const float SHEEN_RIM_POWER = 4.0f; // 輪郭光沢の鋭さ（大きいほど縁だけに細く光る）
static const float SHEEN_DARK_BASE = 0.25f; // 影側でも残す起毛光沢の最低割合 (0.25～1.0)
static const float SHEEN_ALBEDO_LIFT = 0.05f; // 生地色を起毛光沢に混ぜる際の明るさ底上げ
static const float SHEEN_TINT_BLEND = 0.50f; // sheenColor と生地色の混合比率
static const float AMBIENT_SHEEN_POWER = 3.0f; // 環境光による輪郭光沢の鋭さ
static const float AMBIENT_SHEEN_SCALE = 0.35f; // 環境光による起毛光沢の強度係数

// 布の織り目ディテールを法線とアルベドに適用
void ApplyFabricDetail(
    float2 uv,
    float lod,
    float3 worldTangent,
    MaterialParam mat,
    inout float3 normal,
    inout float3 albedo)
{
    if (mat.fabricFreq <= 0.0f)
    {
        return;
    }

    // 1. ワールド空間の接線(T)・従接線(B)を作る
    float3 T = worldTangent - normal * dot(worldTangent, normal); // normal と直交化
    float lenSq = dot(T, T);
    if (!isfinite(lenSq) || lenSq < EPSILON)
    {
        // Tangent が未設定・不正なメッシュ用のフォールバック
        float3 up = (abs(normal.y) < UP_AXIS_THRESHOLD) ? float3(0, 1, 0) : float3(1, 0, 0);
        T = normalize(cross(up, normal));
    }
    else
    {
        T = T * rsqrt(lenSq);
    }
    float3 B = cross(normal, T);

    // 2. 距離に応じたフェードと織り目 UV を計算
    float weaveFade = saturate(1.0f - lod / WEAVE_FADE_END_LOD);
    float2 weaveUV = uv * mat.fabricFreq * TWO_PI;

    // 3. 織り目の微分から法線を揺らす
    float bumpStrength = WEAVE_BUMP_STRENGTH * weaveFade;
    float du = cos(weaveUV.x) * sin(weaveUV.y) * bumpStrength;
    float dv = sin(weaveUV.x) * cos(weaveUV.y) * bumpStrength;
    normal = normalize(normal - T * du - B * dv);

    // 4. アルベドにもうっすら織り目を乗せる
    float weave = sin(weaveUV.x) * sin(weaveUV.y);
    albedo *= 1.0f + weave * WEAVE_ALBEDO_AMP * weaveFade;

    // 5. 厚塗りテクスチャの描き込み影を少し和らげてフラット寄りにする
    float3 delightedAlbedo = pow(max(albedo, POW_MIN_EPSILON), DELIGHT_GAMMA);
    albedo = lerp(albedo, delightedAlbedo, DELIGHT_BLEND);
}

// Wrap Diffuse の寄与率 (0.0～1.0)
float ComputeWrapDiffuse(float rawNdotL, float wrap)
{
    return saturate((rawNdotL + wrap) / (1.0f + wrap));
}

// 簡易Oren-Nayar(オレン・ネイヤー)とWrapDiffuseを合成した拡散反射係数
// マットな質感の反射表現
float ComputeOrenNayarDiffuse(
	float3 normal,
	float3 lightDir,
	float3 viewDir,
	float roughness,
	float wrap)
{
    float sigma2 = roughness * roughness;
    float A = 1.0f - OREN_NAYAR_A_SCALE * (sigma2 / (sigma2 + OREN_NAYAR_A_OFFSET));
    float B = OREN_NAYAR_B_SCALE * (sigma2 / (sigma2 + OREN_NAYAR_B_OFFSET));

    float rawNdotL = dot(normal, lightDir);
    float wrappedNdotL = ComputeWrapDiffuse(rawNdotL, wrap);
    float NdotL = saturate(rawNdotL);
    float NdotV = saturate(dot(normal, viewDir));

    // 光と視線の法線に対する水平成分の内積
    float3 lProj = lightDir - normal * NdotL;
    float3 vProj = viewDir - normal * NdotV;
    float cosPhi = dot(lProj, vProj) * rsqrt(max(dot(lProj, lProj) * dot(vProj, vProj), EPSILON));

    float cosAlpha = min(NdotL, NdotV);
    float cosBeta = max(NdotL, NdotV);
    float sinAlpha = sqrt(max(0.0f, 1.0f - cosAlpha * cosAlpha));
    float sinBeta = sqrt(max(0.0f, 1.0f - cosBeta * cosBeta));

    // NdotL / max(cosBeta, 0.05f)は必ず0.0～1.0に収まるため輪郭で発散しない
    float ndotTanBeta = sinBeta * (NdotL / max(cosBeta, GRAZING_COS_MIN));
	
    return A * wrappedNdotL + B * max(0.0f, cosPhi) * sinAlpha * ndotTanBeta;
}

// 直接光による布の起毛光沢
float3 EvaluateFabricSheen(
    float3 normal,
    float3 viewDir,
    float3 albedo,
    float wrappedNdotL,
    MaterialParam mat)
{
    if (mat.sheen <= 0.0f) { return float3(0.0f, 0.0f, 0.0f); }

    float NdotV = max(dot(normal, viewDir), 0.0f);
    float lightFactor = lerp(SHEEN_DARK_BASE, 1.0f, wrappedNdotL);
    float sheenFactor = pow(1.0f - NdotV, SHEEN_RIM_POWER) * mat.sheen * lightFactor;
    float3 sheenTint = lerp(mat.sheenColor, albedo + SHEEN_ALBEDO_LIFT, SHEEN_TINT_BLEND);

    return sheenTint * sheenFactor;
}

// 環境光用のうっすらした起毛光沢
float3 EvaluateAmbientSheen(float3 normal, float3 viewDir, MaterialParam mat)
{
    if (mat.sheen <= 0.0f) { return float3(0.0f, 0.0f, 0.0f); }

    float NdotV = max(dot(normal, viewDir), 0.0f);
    return mat.sheenColor
         * pow(1.0f - NdotV, AMBIENT_SHEEN_POWER)
         * mat.sheen
         * AMBIENT_SHEEN_SCALE;
}

#endif