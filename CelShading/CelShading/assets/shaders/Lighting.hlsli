#ifndef LIGHTING_HLSLI
#define LIGHTING_HLSLI

#include "Fabric.hlsli"
#include "Hair.hlsli"

// ── ライティング用定数 ─────────────────────────────────────────────────────
static const float SHADOW_NORMAL_BIAS    = 0.050f; // シャドウアクネ防止の法線方向オフセット
static const float SPEC_SHININESS_MIN    = 4.0f; // 最も粗い面の光沢指数
static const float SPEC_SHININES_MAX     = 128.0f; // 最も滑らかな面の光沢指数
static const float BLINN_NORM_FACTOR     = 8.0f; // Blinn-Phongエネルギー正規化係数(n+8/(8π))
static const float LIGHT_MIN_ATTEN       = 0.005f; // これ未満の減衰率ではシャドウレイとシェーディングを省略

// ── 肌ライティング用定数（Linear 空間前提） ────────────────────────────────
static const float3 SKIN_SHADOW_TINT = float3(0.24f, 0.13f, 0.10f); // 影側に残す暖色透過光
static const float3 SKIN_SSS_COLOR = float3(1.00f, 0.36f, 0.22f); // 明暗境界の皮下散乱色
static const float SKIN_SSS_STRENGTH = 0.85f; // 皮下散乱の強さ
static const float SKIN_SSS_SHADOW_KEEP = 0.35f; // 遮蔽影側での皮下散乱残存率
static const float SKIN_LIGHT_COLOR_BLEND = 0.65f; // ライト色の反映率(1.0で物理そのまま)

// ── 目ライティング用定数 ─────────────────────────────────────────────────────
static const float EYE_LIGHT_COLOR_BLEND = 0.15f; // ライトカラーのブレンド率
static const float EYE_DIFFUSE_WRAP      = 0.50f; // 顔の向きによる減衰の柔らかさ
static const float EYE_LIGHT_SCALE       = 0.75f; // 周囲の歯だと馴染ませるための明るさ倍率
// 上まぶたのグラデーション影
static const float EYE_LID_SHADOW_START  = 0.05f; // 影が始まる上向き度合い
static const float EYE_LID_SHADOW_END    = 0.55f; // 影が最も濃くなる上向き度合い
static const float3 EYE_LID_SHADOW_TINT  = float3(0.231f, 0.266f, 0.468f); // 最暗部の乗算色
// スポットライト連動キャッチライト
static const float EYE_CATCHLIGHT_EXPONENT  = 140.0f; // 光点の鋭さ(大きいほど小さく丸い点になる)
static const float EYE_CATCHLIGHT_EDGE_MIN  = 0.35f; // セル調エッジの開始しきい値
static const float EYE_CATCHLIGHT_EDGE_MAX  = 0.65f; // セル調エッジの終了しきい値
static const float EYE_CATCHLIGHT_STRENGTH  = 0.70f; // キャッチライトの強さ
static const float EYE_CATCHLIGHT_COLOR_MIX = 0.25f; // ライト色を混ぜる割合(0.0: 純白)
static const float EYE_CATCHLIGHT_LID_ATTEN = 0.50f; // 上まぶたの影領域でキャッチライトを抑える最低割合
static const float EYE_CATCHLIGHT_MAX_LUM   = 0.90f; // ブルーム暴走を防ぐキャッチライト輝度上限

// ── 服ライティング用定数（Linear 空間前提） ────────────────────────────────
static const float CLOTH_SHADOW_BOUNCE = 0.12f; // 遮蔽影側に残すわずかな間接・透過光

// シェーディングに必要なヒット地点の表面情報
struct SurfaceInfo
{
    float3 WorldPos;     // ヒットしたワールド座標(スポットライトやシャドウレイで使用)
    float3 Normal;       // ワールド法線(正規化済み)
    float3 GeoNormal;    // 三角形の幾何法線(シャドウオフセット用)
    float3 WorldTangent; // 髪の毛流れ方向用
    float2 UV;           // 毛束のギザ付きノイズ用
    float3 ViewDir;      // カメラへ向かう視線ベクトル(鏡面反射用)
    float3 Albedo;       // テクスチャから取得したベースカラー
    MaterialParam Material;    // マテリアルデータ
};

// スポットライトの情報
struct SpotLightSample
{
    float3 L; // 表面からライトへ向かう正規化ベクトル
    float Distance; // ライトまでの距離(シャドウレイのTMax用)
    float Atten; // 距離減衰 x 角度減衰
};

//――――――――――――――――――――――――――――――――――
// 共通のシャドウレイ発射関数
//――――――――――――――――――――――――――――――――――
bool TraceShadowRay(
	RaytracingAccelerationStructure scene,
	float3 origin,
	float3 normal,
	float3 direction,
	float maxDistance)
{
    float NdotL = saturate(dot(normal, direction));
    float bias = lerp(SHADOW_NORMAL_BIAS * 2.5f, SHADOW_NORMAL_BIAS, NdotL);
    
    RayDesc shadowRay;
    // 自己交差(シャドウアクネ)を防ぐため法線方向にわずかにずらす
    shadowRay.Origin = origin + normal * bias;
    shadowRay.Direction = direction;
    shadowRay.TMin = RAY_TMIN;
    shadowRay.TMax = maxDistance;

    ShadowPayload payload;
    payload.isShadowed = true; // ヒットした場合は遮蔽ありとみなす
                    
    CountRay(RAY_STAT_SHADOW);
    // RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH：1つでも遮蔽物に当たれば即探索終了
    // RAY_FLAG_SKIP_CLOSEST_HIT_SHADER：影判定だけなのでClosestHitは実行しない
    TraceRay(
    	scene,
    	RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH
            | RAY_FLAG_SKIP_CLOSEST_HIT_SHADER
            | RAY_FLAG_FORCE_OPAQUE,
    	INSTANCE_MASK_ALL,
    	RAY_CONTRIB_SHADOW, // RayContributionToHitGroupIndex
    	GEOM_STRIDE_SHADOW, // MultiplierForGeometryContributionToHitGroupIndex
    	MISS_INDEX_SHADOW, // MissShaderIndex(1番にシャドウ用Missシェーダーを割り当てる)
    	shadowRay,
    	payload
    	);
    return payload.isShadowed;
}

//――――――――――――――――――――――――――――――――――
// 柔らかい拡散カーブ
// rawNdotL == 0で確実に0にする
//――――――――――――――――――――――――――――――――――
float ComputeSoftDiffuse(float rawNdotL, float softness)
{
    float n = saturate(rawNdotL);
    return (softness > 0.0f) ? (n * (1.0f + softness) / (n + softness)) : n;
}

//――――――――――――――――――――――――――――――――――
// スポットライトの情報確認
//――――――――――――――――――――――――――――――――――
bool TrySampleSpotLight(float3 worldPos, SpotLight light, out SpotLightSample sample)
{
    sample = (SpotLightSample) 0;
    
    if (light.Intensity <= 0.0f)
        return false;
    
    float3 toLight = light.Position - worldPos;
    float distSq = dot(toLight, toLight);
    if (distSq > light.Range * light.Range || distSq < EPSILON)
        return false;
    
    float distance = sqrt(distSq);
    float3 L = toLight / distance;
    
    float theta = dot(-L, light.Direction);
    if (theta < light.OuterCos)
        return false;
    
    float distAtten = saturate(1.0f - (distance / light.Range));
    distAtten *= distAtten;
    float spotAtten = smoothstep(light.OuterCos, light.InnerCos, theta);
    
    float atten = distAtten * spotAtten;
    if (atten < LIGHT_MIN_ATTEN)
        return false;
    
    sample.L = L;
    sample.Distance = distance;
    sample.Atten = atten;
    
    return true;
}

//――――――――――――――――――――――――――――――――――
// 2次(反射)レイ用の軽量ライティング（シャドウレイなし）
//――――――――――――――――――――――――――――――――――
float3 EvaluateReflectionDirectionalLight(SurfaceInfo surface, DirectionalLight light)
{
    if (light.Intensity <= 0.0f) return 0.0f.xxx;
    
    float wrap = max(surface.Material.wrap, 0.0f);
    float rawNdotL = dot(surface.Normal, -light.Direction);
    if (rawNdotL <= -wrap) return 0.0f.xxx;

    float ndotl = ComputeWrapDiffuse(rawNdotL, wrap);
    return surface.Albedo * (1.0f - surface.Material.metallic) * light.Color * (light.Intensity * ndotl);
}

float3 EvaluateReflectionSpotLight(SurfaceInfo surface, SpotLight light)
{
    SpotLightSample s;
    if (!TrySampleSpotLight(surface.WorldPos, light, s)) return 0.0f.xxx;
    
    float wrap = max(surface.Material.wrap, 0.0f);
    float rawNdotL = dot(surface.Normal, s.L);
    if (rawNdotL <= -wrap) return 0.0f.xxx;
    
    // 肌・服はwrapにより柔らかい拡散光、ステージ面(wrap=0)は通常のLambertになる
    float ndotl = ComputeWrapDiffuse(rawNdotL, wrap);
    float3 diffuse = surface.Albedo * (1.0f - surface.Material.metallic) * ndotl;
    
    // 簡易鏡面ハイライト(髪や金属の艶を反射内にも残す)
    float3 specular = 0.0f.xxx;
    if (rawNdotL > 0.0f && surface.Material.specularScale > 0.0f)
    {
        float3 H = normalize(s.L + surface.ViewDir);
        float NdotH = max(dot(surface.Normal, H), 0.0f);
        float smoothness = 1.0f - surface.Material.roughness;
        float shininess = lerp(SPEC_SHININESS_MIN, SPEC_SHININES_MAX, smoothness * smoothness);
        float3 specColor = lerp(1.0f.xxx, surface.Albedo, surface.Material.metallic);
        float specNorm = (shininess + BLINN_NORM_FACTOR) / (BLINN_NORM_FACTOR * PI);
        specular = specColor * pow(max(NdotH, POW_MIN_EPSILON), shininess)
                * specNorm * smoothness * surface.Material.specularScale * rawNdotL;
    }
    return (diffuse + specular) * light.Color * (light.Intensity * s.Atten);

}

//――――――――――――――――――――――――――――――――――
// アンビエントライト(平行光源)の計算
//――――――――――――――――――――――――――――――――――
float3 EvaluateDirectionalLight(
	SurfaceInfo surface,
	DirectionalLight light,
	RaytracingAccelerationStructure scene)
{
    if (light.Intensity <= 0.0f) return 0.0f.xxx;

    float3 toLight = -light.Direction;
    float NdotL = dot(surface.Normal, toLight);

    // 面の裏側なら早期リターン
	if (NdotL <= 0.0f) return 0.0f.xxx;

    // 平行光源は無限遠にあるが目、Tmaxに十分大きな値を指定する
    if (TraceShadowRay(scene, surface.WorldPos, surface.Normal, toLight, RAY_TMAX)) return 0.0f.xxx;
    
    return surface.Albedo * light.Color * light.Intensity * NdotL;
}

//――――――――――――――――――――――――――――――――――
// 汎用スポットライトの計算
//――――――――――――――――――――――――――――――――――
float3 EvaluateSpotLight(
	SurfaceInfo surface,
	SpotLight light,
	RaytracingAccelerationStructure scene)
{
    SpotLightSample s;
    if (!TrySampleSpotLight(surface.WorldPos, light, s)) return 0.0f.xxx;
    
    // (大きい範囲まで光を回り込ませる)
    float rawNdotL = dot(surface.Normal, s.L);
    if (rawNdotL <= 0.0f) return 0.0f.xxx;
        
    // 2．シャドウ判定
    // 全ての条件を通過した場合のみシャドウレイを発射
    // ライトより億の物体に遮られないよう、Tmaxにはライトまでの距離を指定する
    if (TraceShadowRay(scene, surface.WorldPos, surface.GeoNormal, s.L, s.Distance))
        return 0.0f.xxx;
    
    // 3．Wrap Diffuse + Oren-Nayar
    // 陰影の境界を柔らかくする，輪郭で発散しない
    float diffuseTerm = ComputeOrenNayarDiffuse(surface.Normal, s.L, surface.ViewDir, surface.Material.roughness, 0.0f);
    float3 diffuse = surface.Albedo * (1.0f - surface.Material.metallic) * diffuseTerm;

    // 4．鏡面ハイライト(Blinn-Phong)
    float3 specular = 0.0f.xxx;
    if (surface.Material.specularScale > 0.0f)
    {
        float3 H = normalize(s.L + surface.ViewDir);
        float NdotH = max(dot(surface.Normal, H), 0.0f);
        float smoothness = 1.0f - surface.Material.roughness;
        float shininess = lerp(SPEC_SHININESS_MIN, SPEC_SHININES_MAX, smoothness * smoothness);
        float3 specColor = lerp(1.0f.xxx, surface.Albedo, surface.Material.metallic);
        float specNorm = (shininess + BLINN_NORM_FACTOR) / (BLINN_NORM_FACTOR * PI);
        specular = specColor * pow(NdotH, shininess) * specNorm * smoothness * surface.Material.specularScale * rawNdotL;
    }
    
    return (diffuse + specular) * light.Color * (light.Intensity * s.Atten);
}

//――――――――――――――――――――――――――――――――――
// 肌専用スポットライトの計算
//――――――――――――――――――――――――――――――――――
float3 EvaluateSpotLight_Skin(
	SurfaceInfo surface,
	SpotLight light,
	RaytracingAccelerationStructure scene)
{
    SpotLightSample s;
    if (!TrySampleSpotLight(surface.WorldPos, light, s))
        return 0.0f.xxx;
    
    float wrap = max(surface.Material.wrap, 0.0f);
    float rawNdotL = dot(surface.Normal, s.L);
    if (rawNdotL <= -wrap) return 0.0f.xxx;
    
    // 光が正面側から当たる箇所のみシャドウレイを発射
    // 裏側での自己交差・無駄なレイを回避
    bool occluded = (rawNdotL > 0.0f)
        && TraceShadowRay(scene, surface.WorldPos, surface.GeoNormal, s.L, s.Distance);
    
    // 影側は赤みを残した暖色ティントにして青紫・土気色へ沈みを防ぐ
    float3 shadowTint = occluded ? SKIN_SHADOW_TINT : 1.0f.xxx;
        
    // 柔らかい拡散 + 明暗境界(ターミネーター)の簡易皮下散乱(SSS)
    float directNdotL = ComputeSoftDiffuse(rawNdotL, wrap * 0.5f);
    float wrappedNdotL = ComputeWrapDiffuse(rawNdotL, wrap);
    float sssBand = saturate(wrappedNdotL - saturate(rawNdotL));
    float sssShadow = occluded ? SKIN_SSS_SHADOW_KEEP : 1.0f;
    
    float3 diffuse = surface.Albedo * (
        directNdotL * shadowTint + SKIN_SSS_COLOR * (sssBand * SKIN_SSS_STRENGTH * sssShadow)
    );
    
    // 控え目な鏡面ハイライト(遮蔽されていない日向側のみ)
    float3 specular = 0.0f.xxx;
    if (!occluded && rawNdotL > 0.0f && surface.Material.specularScale > 0.0f)
    {
        float3 H = normalize(s.L + surface.ViewDir);
        float NdotH = max(dot(surface.Normal, H), 0.0f);
        float smoothness = 1.0f - surface.Material.roughness;
        float shininess = lerp(SPEC_SHININESS_MIN, SPEC_SHININES_MAX, smoothness * smoothness);
        float specNorm = (shininess + BLINN_NORM_FACTOR) / (BLINN_NORM_FACTOR * PI);
        specular = (pow(max(NdotH, POW_MIN_EPSILON), shininess)
            * specNorm * smoothness * surface.Material.specularScale * rawNdotL).xxx;

    }
    
    // 強いカラーライト下でも肌の血色が極端に崩れないよう再度をやや馴染ませる
    float lightLuma = ComputeLuminance(light.Color);
    float3 skinLightColor = lerp(lightLuma.xxx, light.Color, SKIN_LIGHT_COLOR_BLEND);
    
    return (diffuse + specular) * skinLightColor * (light.Intensity * s.Atten);
}

//――――――――――――――――――――――――――――――――――
// 髪専用スポットライトの計算
//――――――――――――――――――――――――――――――――――
float3 EvaluateSpotLight_Hair(
	SurfaceInfo surface,
	SpotLight light,
	RaytracingAccelerationStructure scene)
{    
    SpotLightSample s;
    if (!TrySampleSpotLight(surface.WorldPos, light, s))
        return 0.0f.xxx;
    
    // 1．Wrapを考慮した裏面判定
    // (rawNdotLが-wrapより大きい範囲まで光を回り込ませる)
    float rawNdotL = dot(surface.Normal, s.L);
    if (rawNdotL <= 0.0f) return 0.0f.xxx;
        
    // 2．シャドウ判定
    // 全ての条件を通過した場合のみシャドウレイを発射
    // ライトより億の物体に遮られないよう、Tmaxにはライトまでの距離を指定する
    if (TraceShadowRay(scene, surface.WorldPos, surface.GeoNormal, s.L, s.Distance))
        return 0.0f.xxx;

    // 3．Wrap Diffuse + Oren-Nayar
    // 陰影の境界を柔らかくする，輪郭で発散しない
    float softNdotL = ComputeSoftDiffuse(rawNdotL, surface.Material.wrap);
    float3 diffuse = surface.Albedo * (1.0f - surface.Material.metallic) * softNdotL;
    
    // 4．鏡面ハイライト(Blinn-Phong)
    float3 specular = EvaluateHairSpecular(
        surface.Normal,
        surface.WorldTangent,
        surface.UV,
        surface.ViewDir,
        s.L,
        surface.Albedo,
        rawNdotL,
        surface.Material.specularScale);
    
    // 5．髪専用の輪郭光(透け感)
    float3 rim = EvaluateHairRim(
        surface.Normal, surface.ViewDir, s.L, surface.Albedo, softNdotL, surface.Material);
    
    // 拡散反射がすでに明るい部分ではハイライトを控えめにして白飛びを防ぐ
    float3 specHeadroom = 1.0f - saturate(diffuse) * HAIR_SPEC_DIFFUSE_SUPPRESS;
        
    return (diffuse + specular * specHeadroom + rim) * light.Color * (light.Intensity * s.Atten);
}

// 上まぶた方向の柔らかいグラデーション影(乗算用ティントと影係数0..1を返す)
float3 ComputeEyeLidShadow(float3 normal, float3 upDir, out float outLidMask)
{
    // 法線が上を向くほど(目の上部ほど)値が大きくなる
    float upDot = -dot(normal, upDir);
    outLidMask = smoothstep(EYE_LID_SHADOW_START, EYE_LID_SHADOW_END, upDot);
    
    // 影が濃い部分ほど EYE_LID_SHADOW_TINT へ滑らかに寄せる
    return lerp(1.0f.xxx, EYE_LID_SHADOW_TINT, outLidMask);

}

//――――――――――――――――――――――――――――――――――
// 目専用スポットライトの計算
//――――――――――――――――――――――――――――――――――
float3 EvaluateSpotLight_Eye(
	SurfaceInfo surface,
	SpotLight light,
    float3 lidTint,
    float lidMask)
{
    SpotLightSample s;
    if (!TrySampleSpotLight(surface.WorldPos, light, s))
        return 0.0f.xxx;
    
    float lightLuma = ComputeLuminance(light.Color);
    float3 eyeLightColor = lerp(lightLuma.xxx, light.Color, EYE_LIGHT_COLOR_BLEND);
    
    float rawNdotL = dot(surface.Normal, s.L);
    float wrapNdotL = ComputeWrapDiffuse(rawNdotL, EYE_DIFFUSE_WRAP);
    float3 diffuse = surface.Albedo * eyeLightColor * lidTint
                   * (light.Intensity * s.Atten * wrapNdotL * EYE_LIGHT_SCALE);
    
    // スポットライト連動キャッチライト
    float3 catchlight = 0.0f.xxx;
    if (rawNdotL > 0.0f)
    {
        float3 H = normalize(s.L + surface.ViewDir);
        float NdotH = max(dot(surface.Normal, H), 0.0f);
        
        float spec = pow(max(NdotH, POW_MIN_EPSILON), EYE_CATCHLIGHT_EXPONENT);
        spec = smoothstep(EYE_CATCHLIGHT_EDGE_MIN, EYE_CATCHLIGHT_EDGE_MAX, spec);
        
        // 上まぶたの奥では少しだけ弱めつつ、瞳の上でもキラッと残す
        float lidKeep = lerp(1.0f, EYE_CATCHLIGHT_LID_ATTEN, lidMask);
        
        // 複数ライトが重なっても白飛び・過剰ブルームしないよう強度を制御
        float catchWeight = min(light.Intensity * s.Atten * EYE_CATCHLIGHT_STRENGTH * lidKeep, EYE_CATCHLIGHT_MAX_LUM);
        float3 catchColor = lerp(1.0f.xxx, light.Color, EYE_CATCHLIGHT_COLOR_MIX);
        catchlight = catchColor * (spec * catchWeight);
    }
    
    return diffuse + catchlight;
}

//――――――――――――――――――――――――――――――――――
// 服専用スポットライトの計算
//――――――――――――――――――――――――――――――――――
float3 EvaluateSpotLight_Cloth(
	SurfaceInfo surface,
	SpotLight light,
	RaytracingAccelerationStructure scene)
{
    SpotLightSample s;
    if (!TrySampleSpotLight(surface.WorldPos, light, s))
        return 0.0f.xxx;
    
    float rawNdotL = dot(surface.Normal, s.L);
    if (rawNdotL <= 0.0f) return 0.0f.xxx;
    
    float clothLift = saturate(surface.Material.wrap);
    bool occluded = TraceShadowRay(scene, surface.WorldPos, surface.GeoNormal, s.L, s.Distance);
    
    // wrap == 0は遮蔽時に即リターン
    if (occluded && clothLift <= 0.0f) return 0.0f.xxx;
    
    // 影側にも布の透過・バウンス光をわずかに残す(wrap == 0なら0)
    float shadowFactor = occluded ? (CLOTH_SHADOW_BOUNCE * clothLift) : 1.0f;
    
    // Oren-Nayarのマットな陰影をベースにwrapに応じてSoftDiffuseへ寄せて明るさを補う
    float softNdotL = ComputeSoftDiffuse(rawNdotL, surface.Material.wrap);
    float orenNayar = ComputeOrenNayarDiffuse(
        surface.Normal, s.L, surface.ViewDir, surface.Material.roughness, 0.0f);
    float diffuseTerm = lerp(orenNayar, softNdotL, clothLift);
    float3 diffuse = surface.Albedo * (diffuseTerm * shadowFactor);
    
    // 控え目な鏡面ハイライト(サテン・合皮・折り目の光沢用)
    float3 specular = 0.0f.xxx;
    if (!occluded && surface.Material.specularScale > 0.0f)
    {
        float3 H = normalize(s.L + surface.ViewDir);
        float NdotH = max(dot(surface.Normal, H), 0.0f);
        float smoothness = 1.0f - surface.Material.roughness;
        float shininess = lerp(SPEC_SHININESS_MIN, SPEC_SHININES_MAX, smoothness * smoothness);
        float specNorm = (shininess + BLINN_NORM_FACTOR) / (BLINN_NORM_FACTOR * PI);
        specular = (pow(max(NdotH, POW_MIN_EPSILON), shininess)
            * specNorm * smoothness * surface.Material.specularScale * rawNdotL).xxx;
    }
    
    // 布の起毛光沢(Sheen)
    float3 sheen = occluded 
        ? 0.0f.xxx 
        : EvaluateFabricSheen(
            surface.Normal, surface.ViewDir, surface.Albedo, softNdotL, surface.Material);
    
    return (diffuse + specular + sheen) * light.Color * (light.Intensity * s.Atten);
}

#endif