// ─────────────────────────────────────────────────────────────────────────────
//  ClosestHit.hlsl
//  レイが三角形に当たったときに呼ばれる。
//  ヒットした三角形の3頂点を頂点/インデックスバッファから読み、
//  バリセントリクスで UV と法線を補間してテクスチャ付きの拡散照明を計算する。
// ─────────────────────────────────────────────────────────────────────────────

#include "Lighting.hlsli"
#include "Fog.hlsli"

// ── 診断用の表示切り替え ─────────────────────────────────────────────────────
//   0: 通常表示
//   1: メッシュごとの色分け（メッシュの重なり・割り当ての確認）
//   2: ray cone の LOD を白黒で表示（LOD 推定が効いているかの確認）
//   3: 三角形ごとの色分け（同一メッシュ内で三角形どうしが競合していないかの確認）
//   4: 表面（緑）/裏面（赤）の色分け
// 変更したら ClosestHit.cso の再生成（ビルド）が必要
#ifndef DEBUG_VIEW
#define DEBUG_VIEW 0
#endif


// ── ジオメトリ / 反射レイ用定数 ────────────────────────────────────────────
static const uint TRIANGLE_INDEX_STRIDE = 3u * 4u; // 三角形のバイト幅(3頂点×uint32)
static const uint MAX_REFLECTION_DEPTH = 1u; // 鏡面反射のレイの最大回帰回数
static const float REFLECT_STRENGTH_MIN = 0.02f; // 反射レイを発射する最小反射強度
static const float REFLECT_NORMAL_BIAS = 0.05f; // 反射レイの自己交差を防ぐ法線オフセット
static const float REFLECT_ROUGHNESS_MAX = 0.45f; // これより粗い面は鏡面反射レイを撃たない
static const float REFLECT_EFFECTIVE_MIN = 0.03f; // フレネル込みの実強度がこの値未満なら撃たない

// ── 診断用 (DEBUG_VIEW) 定数 ───────────────────────────────────────────────
static const float GOLDEN_RATIO_CONJUGATE = 0.61803398875f; // 色相を均等にずらす黄金比の共役
static const float DEBUG_LOD_MAX = 8.0f; // DEBUG_VIEW == 2で白になるLOD上限
static const uint DEBUG_TRI_HASH_PRIME = 100003u; // 三角形ID衝突を避ける素数乗数
static const float4 DEBUG_FRONT_FACE_COLOR = float4(0.0f, 0.7f, 0.0f, 1.0f); // 表面の診断色
static const float4 DEBUG_BACK_FACE_COLOR = float4(1.0f, 0.0f, 0.0f, 1.0f); // 裏面の診断色

// CPU 側 Vertex 構造体（60 byte）と同じレイアウト
struct Vertex
{
    float3 Position;
    float3 Normal;
    float2 UV;
    float3 Tangent;
    float4 Color;
};

// ── ローカルルートシグネチャ（メッシュごとに異なる） ────────────────────────
// 連続した3ディスクリプタ: t1=テクスチャ, t2=頂点バッファ, t3=インデックスバッファ
RaytracingAccelerationStructure g_Scene : register(t0);
Texture2D                g_DiffuseTex : register(t1, space1);
StructuredBuffer<Vertex> g_Vertices   : register(t2, space1);
ByteAddressBuffer        g_Indices    : register(t3, space1);
SamplerState             g_Sampler    : register(s0, space1);
ConstantBuffer<MaterialParam> g_Material : register(b0, space1);

// メッシュ番号から区別しやすい色を作る（黄金比で色相をずらす）
float3 MeshColor(uint id)
{
    float h = frac(id * GOLDEN_RATIO_CONJUGATE);
    return saturate(abs(frac(h + float3(1.0f, 2.0f / 3.0f, 1.0f / 3.0f)) * 6.0f - 3.0f) - 1.0f);
}


// 共通のヒット情報
// (頂点補間，LOD推定，法線変換，テクスチャ)
struct HitSurface
{
    float3 WorldPos;
    float3 Normal;
    float3 GeoNormal;
    float3 WorldTangent;
    float2 UV;
    float Lod;
    float3 Albedo;
};

HitSurface FetchHitSurface(BuiltInTriangleIntersectionAttributes attr, bool isPrimary)
{
    HitSurface hit;
    hit.WorldPos = WorldRayOrigin() + WorldRayDirection() * RayTCurrent();

	// ── ヒットした三角形の3頂点を取得 ───────────────────────────────────────
    // インデックスは uint32。1三角形 = 3 * 4 byte
    uint3 idx = g_Indices.Load3(PrimitiveIndex() * 3 * 4);

    Vertex v0 = g_Vertices[idx.x];
    Vertex v1 = g_Vertices[idx.y];
    Vertex v2 = g_Vertices[idx.z];

    // ── バリセントリクスで補間 ──────────────────────────────────────────────
    float3 bary = float3(
        1.0f - attr.barycentrics.x - attr.barycentrics.y,
        attr.barycentrics.x,
        attr.barycentrics.y);

    hit.UV = v0.UV * bary.x + v1.UV * bary.y + v2.UV * bary.z;
    float3 objectNormal = v0.Normal * bary.x + v1.Normal * bary.y + v2.Normal * bary.z;
    
    
    // オブジェクト空間の法線 → ワールド空間（逆転置行列 = WorldToObject を右から掛ける）
    hit.Normal = normalize(mul(objectNormal, (float3x3) WorldToObject3x4()));

    if (isPrimary)
    {
        // ── テクスチャ LOD の推定（レイ円錐 / ray cone） ─────────────────────────
        // レイトレーシングでは、ラスタライズのように隣接ピクセルとの UV 差分（ddx/ddy）から
        // ミップ段階を自動で決められない。そのため Sample ではなく SampleLevel を使い、
        // ray cone によって LOD を推定する。
       
        // 三角形の3頂点をワールド空間へ変換
        float3 p0 = mul(ObjectToWorld3x4(), float4(v0.Position, 1.0f));
        float3 p1 = mul(ObjectToWorld3x4(), float4(v1.Position, 1.0f));
        float3 p2 = mul(ObjectToWorld3x4(), float4(v2.Position, 1.0f));

        // ワールド空間の三角形面積（の2倍）と幾何法線
        float3 faceCross = cross(p1 - p0, p2 - p0);
        float worldArea2 = length(faceCross);
        float3 geoNormal = faceCross / max(worldArea2, TINY_EPSILON);

        // テクスチャ空間の三角形面積（の2倍）[テクセル²]
        uint texWidth, texHeight;
        g_DiffuseTex.GetDimensions(texWidth, texHeight);
        float2 uvEdge1 = v1.UV - v0.UV;
        float2 uvEdge2 = v2.UV - v0.UV;
        float uvArea2 = abs(uvEdge1.x * uvEdge2.y - uvEdge1.y * uvEdge2.x) * (float) texWidth * (float) texHeight;

        // Δ: ワールド空間の単位長さあたりのテクセル数（の log2）。面積比を平方根にして長さの比にする
        float delta = 0.5f * log2(max(uvArea2, TINY_EPSILON) / max(worldArea2, TINY_EPSILON));

        // ピクセル1つ分の円錐の広がり角。投影行列の逆行列から視野角を取り出す
        //   g_ProjInv[1][1] = tan(fovY / 2)、画面の高さ = DispatchRaysDimensions().y
        float tanHalfFovY = g_ProjInv[1][1];
        float spreadAngle = 2.0f * tanHalfFovY / (float) DispatchRaysDimensions().y;

        // ヒット位置での円錐の幅（カメラは1点なので、レイの出発点での幅は 0）
        float coneWidth = spreadAngle * RayTCurrent();

        // 斜めから見るほど足跡は表面上で引き伸ばされる。|n・d| で割って補正する。
        // 0 に近いと LOD が発散するため、下限を設ける（斜めの面が過度にぼけるのを防ぐ）
        float cosTheta = max(abs(dot(geoNormal, WorldRayDirection())), GRAZING_COS_MIN);

        hit.Lod = delta + log2(max(coneWidth / cosTheta, TINY_EPSILON));
        hit.Lod = max(hit.Lod, 0.0f); // 拡大時（負の LOD）は、最も細かいミップ0を使う
                
        float3 objectTangent = v0.Tangent * bary.x + v1.Tangent * bary.y + v2.Tangent * bary.z;
        hit.WorldTangent = mul((float3x3) ObjectToWorld3x4(), objectTangent);
                
        hit.GeoNormal = (dot(geoNormal, hit.Normal) < 0.0f) ? -geoNormal : geoNormal;
    
    }
    else
    {
        // 反射レイは粗めの固定ミップで高速サンプリング
        hit.Lod = 2.0f;
        hit.WorldTangent = 0.0f.xxx;
        hit.GeoNormal = hit.Normal;
    }
    
    // ray cone で推定した LOD を指定してサンプリングする
    float4 texColor = g_DiffuseTex.SampleLevel(g_Sampler, hit.UV, hit.Lod);
    hit.Albedo = texColor.rgb;

    return hit;
}

[shader("closesthit")]
void ClosestHit(inout RayPayload payload,
                in BuiltInTriangleIntersectionAttributes attr)
{
    bool isPrimary = payload.Depth == 0u;
    HitSurface hit = FetchHitSurface(attr, isPrimary);
    
    // 反射レイ(2次レイ)は軽量シェーディングで即リターン
    // シャドウレイは撃たない
    if (payload.Depth > 0u)
    {
        float3 reflColor = hit.Albedo * g_AmbientColor + g_Material.emissive;
        // ※ 影無しの簡易拡散だけ足す関数を用意すると映り込みの明るさも維持できる
        reflColor = ApplyFog(reflColor, RayTCurrent(), hit.WorldPos);
        payload.Color = float4(reflColor, 1.0f);
        payload.HitDistance = RayTCurrent();
        return;
    }
    
    // ── テクスチャサンプリング ───────────────────────────────────────────────
#if DEBUG_VIEW == 1
    // メッシュ番号ごとに色分けする。2つのメッシュが重なっていると、境界が細かく入り混じって見える
    payload.Color = float4(MeshColor(InstanceID()), 1.0f);
    return;
#elif DEBUG_VIEW == 2
    // ray cone で求めた LOD を白黒で表示する（LOD 8 で白）。遠い・斜めの面ほど明るくなる
    payload.Color = float4((hit.Lod / DEBUG_LOD_MAX).xxx, 1.0f);
    return;
#elif DEBUG_VIEW == 3
    // 三角形ごとに色分けする（同一メッシュ内の重なりの確認用）。
    // 三角形の形をした単色の塊がきれいに並べば、重なりはない。
    // 三角形の色が細かい点状に入り混じっていれば、同じ位置にある三角形どうしが競合している。
    payload.Color = float4(MeshColor(PrimitiveIndex() + InstanceID() * DEBUG_TRI_HASH_PRIME), 1.0f);
    return;
#elif DEBUG_VIEW == 4
    // 表面（緑）と裏面（赤）を色分けする。
    // 外側から見えるはずの場所に赤が混じっていれば、裏向きの三角形が手前に出ている。
    payload.Color = (HitKind() == HIT_KIND_TRIANGLE_FRONT_FACE)
        ? DEBUG_FRONT_FACE_COLOR
        : DEBUG_BACK_FACE_COLOR;
    return;
#endif

    // ── ライティング計算 ───────────────────────────────────────────────
    SurfaceInfo surface;
    surface.WorldPos = hit.WorldPos;
    surface.Normal = hit.Normal;
    surface.GeoNormal = hit.GeoNormal;
    surface.WorldTangent = hit.WorldTangent;
    surface.UV = hit.UV;
    surface.ViewDir = -WorldRayDirection();
    surface.Albedo = hit.Albedo;
    surface.Material = g_Material;
    
    // １．環境光の計算
	float3 finalColor = surface.Albedo * g_AmbientColor + surface.Material.emissive;

    // ２．各ライトの寄与を加算
    finalColor += EvaluateDirectionalLight(surface, g_DirLight, g_Scene);
    [unroll]
    for (uint i = 0; i < SPOT_LIGHT_COUNT; i++)
    {
        finalColor += EvaluateSpotLight(surface, g_spotLight[i], g_Scene);
    }
    
    // ３．鏡面反射レイ
    if (payload.Depth < MAX_REFLECTION_DEPTH && surface.Material.roughness < REFLECT_ROUGHNESS_MAX)
    {
        float smoothness = saturate(1.0f - surface.Material.roughness);
        float reflectStrength = smoothness * smoothness * surface.Material.specularScale;
        
        // フレネル反射率(非金属は正面4％、金属はベースカラーで強く反射)
        float3 F0 = lerp(DIELECTRIC_F0, surface.Albedo, surface.Material.metallic);
        float NdotV = max(dot(surface.Normal, surface.ViewDir), 0.0f);
        float3 fresnel = F0 + (1.0f - F0) * pow(1.0f - NdotV, FRESNEL_POWER);
        
        float3 reflWeight = fresnel * reflectStrength;
        float maxReflWeight = max(reflWeight.r, max(reflWeight.g, reflWeight.b));
        
        if (maxReflWeight > REFLECT_EFFECTIVE_MIN)
        {
            // 反射レイの設定(スケールが大きいシーンのためオフセットを0.05f程度に確保)
            RayDesc reflRay;
            reflRay.Origin = surface.WorldPos + hit.Normal * REFLECT_NORMAL_BIAS;
            reflRay.Direction = reflect(WorldRayDirection(), surface.Normal);
            reflRay.TMin = RAY_TMIN;
            reflRay.TMax = RAY_TMAX;

            RayPayload reflPayload;
            reflPayload.Color = float4(0.0f, 0.0f, 0.0f, 1.0f);
            reflPayload.Depth = payload.Depth + 1;
            reflPayload.HitDistance = RAY_TMAX;
            
            CountRay(RAY_STAT_REFLECT);
            TraceRay(
        	    g_Scene,
        	    RAY_FLAG_CULL_BACK_FACING_TRIANGLES | RAY_FLAG_FORCE_OPAQUE,
        	    INSTANCE_MASK_ALL,
        	    RAY_CONTRIB_PRIMARY,
        	    GEOM_STRIDE_PRIMARY,
        	    MISS_INDEX_PRIMARY,
        	    reflRay,
        	    reflPayload);
        
            finalColor += reflPayload.Color.rgb * reflWeight;
        }
    }

    finalColor = ApplyFog(finalColor, RayTCurrent(), hit.WorldPos);
    
    payload.Color = float4(finalColor, 1.0f);
    payload.HitDistance = RayTCurrent();
}

[shader("closesthit")]
void ClosestHit_Skin(inout RayPayload payload,
                in BuiltInTriangleIntersectionAttributes attr)
{
    bool isPrimary = payload.Depth == 0u;
    HitSurface hit = FetchHitSurface(attr, isPrimary);
    
    // 反射レイ(2次レイ)は軽量シェーディングで即リターン
    // シャドウレイは撃たない
    if (!isPrimary)
    {
        float3 reflColor = hit.Albedo * g_AmbientColor + g_Material.emissive;
        // ※ 影無しの簡易拡散だけ足す関数を用意すると映り込みの明るさも維持できる
        reflColor = ApplyFog(reflColor, RayTCurrent(), hit.WorldPos);
        payload.Color = float4(reflColor, 1.0f);
        payload.HitDistance = RayTCurrent();
        return;
    }
    
    // ── ライティング計算 ───────────────────────────────────────────────
    SurfaceInfo surface;
    surface.WorldPos = hit.WorldPos;
    surface.Normal = hit.Normal;
    surface.GeoNormal = hit.GeoNormal;
    surface.WorldTangent = hit.WorldTangent;
    surface.UV = hit.UV;
    surface.ViewDir = -WorldRayDirection();
    surface.Albedo = hit.Albedo;
    surface.Material = g_Material;
    
    // １．環境光の計算
    float3 finalColor = surface.Albedo * g_AmbientColor + surface.Material.emissive;

    // ２．各ライトの寄与を加算
    finalColor += EvaluateDirectionalLight(surface, g_DirLight, g_Scene);
    [unroll]
    for (uint i = 0; i < SPOT_LIGHT_COUNT; i++)
    {
        finalColor += EvaluateSpotLight_Skin(surface, g_spotLight[i], g_Scene);
    }
    
    finalColor = ApplyFog(finalColor, RayTCurrent(), hit.WorldPos);
    
    payload.Color = float4(finalColor, 1.0f);
    payload.HitDistance = RayTCurrent();
}

[shader("closesthit")]
void ClosestHit_Hair(inout RayPayload payload,
                in BuiltInTriangleIntersectionAttributes attr)
{
    bool isPrimary = payload.Depth == 0u;
    HitSurface hit = FetchHitSurface(attr, isPrimary);
    
    if (isPrimary)
    {
        // 毛束・繊維の凹凸と縦筋を法線・アルベドに適用
        ApplyHairDetail(hit.UV, hit.Lod, hit.WorldTangent, hit.Normal, hit.Albedo);        
    }
    
    // 反射レイ(2次レイ)は軽量シェーディングで即リターン
    // シャドウレイは撃たない
    if (payload.Depth > 0u)
    {
        float3 reflColor = hit.Albedo * g_AmbientColor + g_Material.emissive;
        // ※ 影無しの簡易拡散だけ足す関数を用意すると映り込みの明るさも維持できる
        reflColor = ApplyFog(reflColor, RayTCurrent(), hit.WorldPos);
        payload.Color = float4(reflColor, 1.0f);
        payload.HitDistance = RayTCurrent();
        return;
    }
    
    // ── ライティング計算 ───────────────────────────────────────────────
    SurfaceInfo surface;
    surface.WorldPos = hit.WorldPos;
    surface.Normal = hit.Normal;
    surface.GeoNormal = hit.GeoNormal;
    surface.WorldTangent = hit.WorldTangent;
    surface.UV = hit.UV;
    surface.ViewDir = -WorldRayDirection();
    surface.Albedo = hit.Albedo;
    surface.Material = g_Material;
            
    // １．環境光の計算(うっすらSheenを加える)
    float3 ambSheen = EvaluateAmbientSheen(surface.Normal, surface.ViewDir, surface.Material);
    float3 finalColor = (surface.Albedo + ambSheen) * g_AmbientColor + surface.Material.emissive;

    // ２．各ライトの寄与を加算
    finalColor += EvaluateDirectionalLight(surface, g_DirLight, g_Scene);
    [unroll]
    for (uint i = 0; i < SPOT_LIGHT_COUNT; i++)
    {
        finalColor += EvaluateSpotLight_Hair(surface, g_spotLight[i], g_Scene);
    }
    
    finalColor = ApplyFog(finalColor, RayTCurrent(), hit.WorldPos);
            
    payload.Color = float4(finalColor, 1.0f);
    payload.HitDistance = RayTCurrent();
}

[shader("closesthit")]
void ClosestHit_Eye(inout RayPayload payload,
	in BuiltInTriangleIntersectionAttributes attr)
{
    bool isPrimary = (payload.Depth == 0u);
    HitSurface hit = FetchHitSurface(attr, isPrimary);

    if (!isPrimary)
    {
        float3 reflColor = hit.Albedo * g_AmbientColor + g_Material.emissive;
        reflColor = ApplyFog(reflColor, RayTCurrent(), hit.WorldPos);
        payload.Color = float4(reflColor, 1.0f);
        payload.HitDistance = RayTCurrent();
        return;
    }
    
    SurfaceInfo surface;
    surface.WorldPos = hit.WorldPos;
    surface.Normal = hit.Normal;
    surface.GeoNormal = hit.GeoNormal;
    surface.WorldTangent = hit.WorldTangent;
    surface.UV = hit.UV;
    surface.ViewDir = -WorldRayDirection();
    surface.Albedo = hit.Albedo;
    surface.Material = g_Material;
    
    // モデルの傾きに追従する上方向ベクトルから上まぶたグラデーション影を計算
    float3 upDir = normalize(mul((float3x3) ObjectToWorld3x4(), float3(0.0f, 1.0f, 0.0f)));
    float lidMask = 0.0f;
    float3 lidTint = ComputeEyeLidShadow(surface.Normal, upDir, lidMask);
    
    // 環境光にも上まぶたの影を適応    
    float3 finalColor = surface.Albedo * g_AmbientColor * lidTint;
    
    // 平行光源
    if (g_DirLight.Intensity > 0.0f)
    {
        float dirLuma = dot(g_DirLight.Color, float3(0.2126f, 0.7152f, 0.0722f));
        float3 dirColor = lerp(dirLuma.xxx, g_DirLight.Color, EYE_LIGHT_COLOR_BLEND);
        float dirWrap = ComputeWrapDiffuse(dot(surface.Normal, -g_DirLight.Direction), EYE_DIFFUSE_WRAP);
        finalColor += surface.Albedo * dirColor * lidTint
                   * (g_DirLight.Intensity * dirWrap * EYE_LIGHT_SCALE);
    }
    
    [unroll]
    for (uint i = 0; i < SPOT_LIGHT_COUNT; i++)
    {
        finalColor += EvaluateSpotLight_Eye(surface, g_spotLight[i], lidTint, lidMask);
    }
    
    finalColor = ApplyFog(finalColor, RayTCurrent(), hit.WorldPos);
    
    payload.Color = float4(finalColor, 1.0f);
    payload.HitDistance = RayTCurrent();
}



[shader("closesthit")]
void ClosestHit_Cloth(inout RayPayload payload,
                in BuiltInTriangleIntersectionAttributes attr)
{
    bool isPrimary = payload.Depth == 0u;
    HitSurface hit = FetchHitSurface(attr, isPrimary);
    
    // 反射レイ(2次レイ)は軽量シェーディングで即リターン
    // シャドウレイは撃たない
    if (!isPrimary)
    {
        float3 reflColor = hit.Albedo * g_AmbientColor + g_Material.emissive;
        // ※ 影無しの簡易拡散だけ足す関数を用意すると映り込みの明るさも維持できる
        reflColor = ApplyFog(reflColor, RayTCurrent(), hit.WorldPos);
        payload.Color = float4(reflColor, 1.0f);
        payload.HitDistance = RayTCurrent();
        return;
    }
    
    if (HitKind() == HIT_KIND_TRIANGLE_BACK_FACE)
    {
        hit.Normal = -hit.Normal;
        hit.GeoNormal = -hit.GeoNormal;
    }
    
    // 布の折り目ディテール(fabricFreq > 0の時のみ有効)
    ApplyFabricDetail(hit.UV, hit.Lod, hit.WorldTangent, g_Material, hit.Normal, hit.Albedo);
   
    // ── ライティング計算 ───────────────────────────────────────────────
    SurfaceInfo surface;
    surface.WorldPos = hit.WorldPos;
    surface.Normal = hit.Normal;
    surface.GeoNormal = hit.GeoNormal;
    surface.WorldTangent = hit.WorldTangent;
    surface.UV = hit.UV;
    surface.ViewDir = -WorldRayDirection();
    surface.Albedo = hit.Albedo;
    surface.Material = g_Material;
    
    // １．環境光の計算(うっすらSheenを加える)
    float3 ambSheen = EvaluateAmbientSheen(surface.Normal, surface.ViewDir, surface.Material);
    float3 finalColor = (surface.Albedo + ambSheen) * g_AmbientColor + surface.Material.emissive;

    // ２．各ライトの寄与を加算
    finalColor += EvaluateDirectionalLight(surface, g_DirLight, g_Scene);
    [unroll]
    for (uint i = 0; i < SPOT_LIGHT_COUNT; i++)
    {
        finalColor += EvaluateSpotLight_Cloth(surface, g_spotLight[i], g_Scene);
    }
    
    finalColor = ApplyFog(finalColor, RayTCurrent(), hit.WorldPos);
    
    payload.Color = float4(finalColor, 1.0f);
    payload.HitDistance = RayTCurrent();
}
