#ifndef LIGHTING_HLSLI
#define LIGHTING_HLSLI

// シェーディングに必要なヒット地点の表面情報
struct SurfaceInfo
{
    float3 WorldPos;    // ヒットしたワールド座標(スポットライトやシャドウレイで使用)
    float3 Normal;      // ワールド法線(正規化済み)
    float3 ViewDir;     // カメラへ向かう視線ベクトル(鏡面反射用)
    float3 Albedo;      // テクスチャから取得したベースカラー
};

// 平行光源データ
struct DirectionalLight
{
    float3 Direction;   // 光の進行方向
    float Intensity;    // 光の強さ
    float3 Color;       // 光の色
    float Padding;
};

// スポットライトデータ
struct SpotLight
{
    float3 Position;    // ライトの位置
    float Range;        // 光が届く最大距離
    float3 Direction;   // 照射方向(正規化済み)
    float InnerCos;     // 内側角度のcos値
    float3 Color;       // 光の色
    float OuterCos;     // 外側角度のcos値
    float Intensity;    // 光の強さ
    float3 Padding;
};

// シャドウレイ用ペイロード
struct ShadowPayload
{
    bool isShadowed;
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

    float3 toLight = normalize(-light.Direction);
    float NdotL = max(dot(surface.Normal, toLight), 0.0f);

    // 面の裏側なら早期リターン
	if (NdotL <= 0.0f) { return float3(0.0f, 0.0f, 0.0f); }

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
    
    // 拡散反射
    float NdotL = max(dot(surface.Normal, L), 0.0f);

    // 面の裏側なら早期リターン
    if (NdotL <= 0.0f) { return float3(0.0f, 0.0f, 0.0f); }

    float theta = dot(-L, normalize(light.Direction));
    // 照射角外なら早期リターン
    if (theta < light.OuterCos) { return float3(0.0f, 0.0f, 0.0f); }

    // 全ての条件を通過した場合のみシャドウレイを発射
    // ライトより億の物体に遮られないよう、Tmaxにはライトまでの距離を指定する
    if (TraceShadowRay(scene, surface.WorldPos, surface.Normal, L, distance))
    {
        return float3(0.0f, 0.0f, 0.0f);
    }

    // 距離減衰
    float distAtten = saturate(1.0f - (distance / light.Range));
    distAtten *= distAtten;

    // 角度減衰
    float spotAtten = smoothstep(light.OuterCos, light.InnerCos, theta);
    
    return surface.Albedo * light.Color * light.Intensity * NdotL * distAtten * spotAtten;
}

#endif