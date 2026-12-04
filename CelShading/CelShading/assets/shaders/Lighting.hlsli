#ifndef LIGHTING_HLSLI
#define LIGHTING_HLSLI

#include "Fabric.hlsli"

// シェーディングに必要なヒット地点の表面情報
struct SurfaceInfo
{
    float3 WorldPos;    // ヒットしたワールド座標(スポットライトやシャドウレイで使用)
    float3 Normal;      // ワールド法線(正規化済み)
    float3 ViewDir;     // カメラへ向かう視線ベクトル(鏡面反射用)
    float3 Albedo;      // テクスチャから取得したベースカラー
    MaterialParam Material;    // マテリアルデータ
};

// 共通のシャドウレイ発射関数
bool TraceShadowRay(
	RaytracingAccelerationStructure scene,
	float3 origin,
	float3 normal,
	float3 direction,
	float maxDistance)
{

    RayDesc shadowRay;
    // 自己交差(シャドウアクネ)を防ぐため法線方向にわずかにずらす
    shadowRay.Origin = origin + normal * 0.001f;
    shadowRay.Direction = direction;
    shadowRay.TMin = 0.001f;
    shadowRay.TMax = maxDistance;

    ShadowPayload payload;
    payload.isShadowed = true; // ヒットした場合は遮蔽ありとみなす

    // RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH：1つでも遮蔽物に当たれば即探索終了
    // RAY_FLAG_SKIP_CLOSEST_HIT_SHADER：影判定だけなのでClosestHitは実行しない
    TraceRay(
    	scene,
    	RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_CLOSEST_HIT_SHADER,
    	0xFF,
    	0, // RayContributionToHitGroupIndex
    	0, // MultiplierForGeometryContributionToHitGroupIndex
    	1, // MissShaderIndex(1番にシャドウ用Missシェーダーを割り当てる)
    	shadowRay,
    	payload
    	);
    return payload.isShadowed;
}

// 平行光源(ランバート拡散＋アンビエント)の計算
float3 EvaluateDirectionalLight(
	SurfaceInfo surface,
	DirectionalLight light,
	RaytracingAccelerationStructure scene)
{
    if (light.Intensity <= 0.0f) { return float3(0.0f, 0.0f, 0.0f); }

    float3 toLight = -light.Direction;
    float NdotL = max(dot(surface.Normal, toLight), 0.0f);

    // 面の裏側なら早期リターン
	//if (NdotL <= 0.0f) { return float3(0.0f, 0.0f, 0.0f); }

    // 平行光源は無限遠にあるが目、Tmaxに十分大きな値を指定する
    if (TraceShadowRay(scene, surface.WorldPos, surface.Normal, toLight, 10000.0f))
    {
        return float3(0.0f, 0.0f, 0.0f);
    }
    
    return surface.Albedo * light.Color * light.Intensity * NdotL;
}

// スポットライトの計算
float3 EvaluateSpotLight(
	SurfaceInfo surface,
	SpotLight light,
	RaytracingAccelerationStructure scene)
{
    if (light.Intensity <=0.0f) { return float3(0.0f, 0.0f, 0.0f); }

    float3 toLight = light.Position - surface.WorldPos;
    float distance = length(toLight);

    // 距離外なら早期リターン
    if (distance > light.Range) { return float3(0.0f, 0.0f, 0.0f); }

    float3 L = toLight / distance;
    
    // 1．Wrapを考慮した裏面判定
    // (rawNdotLが-wrapより大きい範囲まで光を回り込ませる)
    float rawNdotL = dot(surface.Normal, L);
    float wrap = surface.Material.wrap;
    if (rawNdotL + wrap <= 0.0f) { return float3(0.0f, 0.0f, 0.0f); }
    
    float theta = dot(-L, light.Direction);
    // 照射角外なら早期リターン
    if (theta < light.OuterCos) { return float3(0.0f, 0.0f, 0.0f); }

    // 2．シャドウ判定
    // 全ての条件を通過した場合のみシャドウレイを発射
    // ライトより億の物体に遮られないよう、Tmaxにはライトまでの距離を指定する
    if (rawNdotL > 0.0f
    	&& TraceShadowRay(scene, surface.WorldPos, surface.Normal, L, distance))
    {
        return float3(0.0f, 0.0f, 0.0f);
    }

    // 距離減衰
    float distAtten = saturate(1.0f - (distance / light.Range));
    distAtten *= distAtten;

    // 角度減衰
    float spotAtten = smoothstep(light.OuterCos, light.InnerCos, theta);
    
    // 3．Wrap Diffuse + Oren-Nayar
    // 陰影の境界を柔らかくする，輪郭で発散しない
    float NdotL = max(rawNdotL, 0.0f);
    float wrappedNdotL = ComputeWrapDiffuse(rawNdotL, wrap);
    float diffuseTerm = ComputeOrenNayarDiffuse(surface.Normal, L, surface.ViewDir, surface.Material.roughness, wrap);
    float3 diffuse = surface.Albedo * (1.0f - surface.Material.metallic) * diffuseTerm;

    // 4．鏡面ハイライト(Blinn-Phong)
    float3 H = normalize(L + surface.ViewDir);
    float NdotH = max(dot(surface.Normal, H), 0.0f);
    float smoothness = 1.0f - surface.Material.roughness;
    float shininess = lerp(4.0f, 128.0f, smoothness * smoothness);
    float3 specColor = lerp(float3(1.0f, 1.0f, 1.0f), surface.Albedo, surface.Material.metallic);
    float specNorm = (shininess + 8.0f) / (8.0f * PI);
	float3 specular = specColor * pow(NdotH, shininess) * specNorm * smoothness * surface.Material.specularScale * NdotL;
    
    // 5．Sheen(輪郭・しわの起毛光沢：浅い角度ほど強く光る)
    float3 sheen = EvaluateFabricSheen(
		surface.Normal, surface.ViewDir, surface.Albedo, wrappedNdotL, surface.Material);
    
    return (diffuse + specular + sheen) * light.Color * light.Intensity * distAtten * spotAtten;
}


// スポットライトの計算
float3 EvaluateSpotLight_Hair(
	SurfaceInfo surface,
	SpotLight light,
	RaytracingAccelerationStructure scene)
{
    if (light.Intensity <= 0.0f)
    {
        return float3(0.0f, 0.0f, 0.0f);
    }

    float3 toLight = light.Position - surface.WorldPos;
    float distance = length(toLight);

    // 距離外なら早期リターン
    if (distance > light.Range)
    {
        return float3(0.0f, 0.0f, 0.0f);
    }

    float3 L = toLight / distance;
    
    // 1．Wrapを考慮した裏面判定
    // (rawNdotLが-wrapより大きい範囲まで光を回り込ませる)
    float rawNdotL = dot(surface.Normal, L);
    float wrap = surface.Material.wrap;
    if (rawNdotL + wrap <= 0.0f)
    {
        return float3(0.0f, 0.0f, 0.0f);
    }
    
    float theta = dot(-L, light.Direction);
    // 照射角外なら早期リターン
    if (theta < light.OuterCos)
    {
        return float3(0.0f, 0.0f, 0.0f);
    }

    // 2．シャドウ判定
    // 全ての条件を通過した場合のみシャドウレイを発射
    // ライトより億の物体に遮られないよう、Tmaxにはライトまでの距離を指定する
    if (rawNdotL > 0.0f
    	&& TraceShadowRay(scene, surface.WorldPos, surface.Normal, L, distance))
    {
        return float3(0.0f, 0.0f, 0.0f);
    }

    // 距離減衰
    float distAtten = saturate(1.0f - (distance / light.Range));
    distAtten *= distAtten;

    // 角度減衰
    float spotAtten = smoothstep(light.OuterCos, light.InnerCos, theta);
    
    // 3．Wrap Diffuse + Oren-Nayar
    // 陰影の境界を柔らかくする，輪郭で発散しない
    float NdotL = max(rawNdotL, 0.0f);
    float wrappedNdotL = ComputeWrapDiffuse(rawNdotL, wrap);
    float diffuseTerm = ComputeOrenNayarDiffuse(surface.Normal, L, surface.ViewDir, surface.Material.roughness, wrap);
    float3 diffuse = surface.Albedo * (1.0f - surface.Material.metallic) * diffuseTerm;
    
    // 4．鏡面ハイライト(Blinn-Phong)
    float3 H = normalize(L + surface.ViewDir);
    float NdotH = max(dot(surface.Normal, H), 0.0f);
    float smoothness = 1.0f - surface.Material.roughness;
    float shininess = lerp(4.0f, 128.0f, smoothness * smoothness);
    float3 specColor = lerp(float3(1.0f, 1.0f, 1.0f), surface.Albedo, surface.Material.metallic);
    float specNorm = (shininess + 8.0f) / (8.0f * PI);
    float3 specular = specColor * pow(NdotH, shininess) * specNorm * smoothness * surface.Material.specularScale * NdotL;
    
    // 5．Sheen(輪郭・しわの起毛光沢：浅い角度ほど強く光る)
    float3 sheen = EvaluateFabricSheen(
		surface.Normal, surface.ViewDir, surface.Albedo, wrappedNdotL, surface.Material);
    
    return (diffuse + specular + sheen) * light.Color * light.Intensity * distAtten * spotAtten;
}

#endif