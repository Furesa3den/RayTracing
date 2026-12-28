// ─────────────────────────────────────────────────────────────────────────────
//  ClosestHit.hlsl
//  レイが三角形に当たったときに呼ばれる。
//  ヒットした三角形の3頂点を頂点/インデックスバッファから読み、
//  バリセントリクスで UV と法線を補間してテクスチャ付きの拡散照明を計算する。
// ─────────────────────────────────────────────────────────────────────────────

#include "Lighting.hlsli"
#include "Fog.hlsli"
#include "Monitor.hlsli"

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
static const float REFLECT_NORMAL_BIAS = 0.01f; // 反射レイの自己交差を防ぐ法線オフセット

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
RaytracingAccelerationStructure g_Scene      : register(t0);
StructuredBuffer<MaterialParam> g_Materials  : register(t2);
Texture2D                       g_SubCamTex  : register(t3);
Texture2D                       g_DiffuseTex : register(t1, space1);
StructuredBuffer<Vertex>        g_Vertices   : register(t2, space1);
ByteAddressBuffer               g_Indices    : register(t3, space1);
SamplerState                    g_Sampler    : register(s0, space1);

cbuffer MaterialIndexCB : register(b0, space1)
{
    uint g_MaterialIndex;
};

MaterialParam GetCurrentMaterial()
{
    return g_Materials[g_MaterialIndex];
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

#if DEBUG_VIEW != 0
// メッシュ番号から区別しやすい色を作る（黄金比で色相をずらす）
float3 MeshColor(uint id)
{
    float h = frac(id * GOLDEN_RATIO_CONJUGATE);
    return saturate(abs(frac(h + float3(1.0f, 2.0f / 3.0f, 1.0f / 3.0f)) * 6.0f - 3.0f) - 1.0f);
}

float4 EvaluateDebugView(HitSurface hit)
{
#if DEBUG_VIEW == 1
    // メッシュ番号ごとに色分けする。
    // 2つメッシュが重なっていると、境界が細かく入り混じって見える
    return float4(MeshColor(InstanceID()), 1.0f);
#elif DEBUG_VIEW == 2
    // ray coneで求めたLODを白黒で表示する(LOD8で白)
    // 遠い・斜めの面ほど明るくなる
    return float4((hit.Lod / DEBUG_LOD_MAX).xxx, 1.0f);
#elif DEBUG_VIEW == 3
    // 三角形ごとに色分けする
    // 同一メッシュの重なりの確認用
    return float4(MeshColor(PrimitiveIndex() + InstanceID() * DEBUG_TRI_HASH_PRIME), 1.0f);
#elif DEBUG_VIEW == 4
    // 表面(緑)と裏面(赤)を色分けする
    return (HitKind() == HIT_KIND_TRIANGLE_FRONT_FACE)
        ? DEBUG_FRONT_FACE_COLOR
        : DEBUG_BACK_FACE_COLOR;
#elif DEBUG_VIEW == 5
    // ワールド法線の可視化
    return float4(hit.Normal * 0.5f+ 0.5f, 1.0f);
#elif DEBUG_VIEW == 6
    // 反射方向の可視化
    float3 r = reflect(WorldRayDirection(), hit.Normal);
    return float4(r * 0.5f + 0.5f, 1.0f);
#else
    return float4(hit.Albedo, 1.0f);
#endif
}
#endif


HitSurface FetchHitSurface(BuiltInTriangleIntersectionAttributes attr, bool isPrimary)
{
    HitSurface hit;
    hit.WorldPos = WorldRayOrigin() + WorldRayDirection() * RayTCurrent();

	// ── ヒットした三角形の3頂点を取得 ───────────────────────────────────────
    // インデックスは uint32。1三角形 = 3 * 4 byte
    uint3 idx = g_Indices.Load3(PrimitiveIndex() * TRIANGLE_INDEX_STRIDE);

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

        // 拡大時（負の LOD）は、最も細かいミップ0を使う
        hit.Lod = max(delta + log2(max(coneWidth / cosTheta, TINY_EPSILON)), 0.0f);
                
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
    hit.Albedo = SRGBToLinear(texColor.rgb);

    return hit;
}

// フォグ適用とペイロードへの書き込み(全シェーダー共通)
void FinalizeHitPayload(float3 color, float3 worldPos, inout RayPayload payload)
{
    payload.Color = float4(ApplyFog(color, RayTCurrent(), worldPos), 1.0f);
    payload.HitDistance = RayTCurrent();
}

// HitSurfaceからライティング用のSurfaceInfoを構築
SurfaceInfo MakeSurfaceInfo(HitSurface hit)
{
    SurfaceInfo surface;
    surface.WorldPos = hit.WorldPos;
    surface.Normal = hit.Normal;
    surface.GeoNormal = hit.GeoNormal;
    surface.WorldTangent = hit.WorldTangent;
    surface.UV = hit.UV;
    surface.ViewDir = -WorldRayDirection();
    surface.Albedo = hit.Albedo;
    surface.Material = GetCurrentMaterial();
    
    return surface;
}

// 1次レイの共通前処理
// 2次(反射)レイやデバッグ表示の場合はここで完結させfalseを返す
bool BeginPrimaryHit(
    BuiltInTriangleIntersectionAttributes attr,
    inout RayPayload payload,
    out HitSurface hit,
    bool modulateEmissive = false,
    bool applyLighting = true)
{
    bool isPrimary = (payload.Depth == 0u);
    hit = FetchHitSurface(attr, isPrimary);
    
    // 反射レイ(2次レイ)は軽量シェーディングで即リターン
    // シャドウレイは撃たない
    if (!isPrimary)
    {
        SurfaceInfo surface = MakeSurfaceInfo(hit);
        float3 emissive = modulateEmissive
            ? (hit.Albedo * GetCurrentMaterial().emissive)
            : GetCurrentMaterial().emissive;
        float3 reflColor = surface.Albedo * g_AmbientColor + emissive;
        if (applyLighting)
        {
            reflColor += EvaluateReflectionDirectionalLight(surface, g_DirLight);
            
            [unroll]
            for(uint i = 0; i < SPOT_LIGHT_COUNT; ++i)
            {
                reflColor += EvaluateReflectionSpotLight(surface, g_spotLight[i]);
            }
        }
                
        FinalizeHitPayload(reflColor, hit.WorldPos, payload);
        return false;
    }
    
#if DEBUG_VIEW != 0
    payload.Color = EvaluateDebugView(hit);
    payload.HitDistance = RayTCurrent();
    return false;
#endif
    
    return true;
}

// 環境光 + 自己発光 + 平行光源(Default / Skin / Hair / Cloth 共通)
float3 EvaluateBaseLighting(SurfaceInfo surface, bool useAmbientSheen)
{
    float3 ambientBase = surface.Albedo;
    if (useAmbientSheen)
    {
        ambientBase += EvaluateAmbientSheen(surface.Normal, surface.ViewDir, surface.Material);   
    }
    
    float3 color = ambientBase * g_AmbientColor + surface.Material.emissive;
    color += EvaluateDirectionalLight(surface, g_DirLight, g_Scene);
    
    return color;
}

// 鏡面反射レイの評価
void EvaluateReflection(SurfaceInfo surface, inout RayPayload payload)
{
    if (payload.Depth >= MAX_REFLECTION_DEPTH 
        || surface.Material.roughness >= g_Common.ReflectRoughnessMax)
    {
        return;
    }
    
    float smoothness = saturate(1.0f - surface.Material.roughness);
    float reflectStrength = smoothness * smoothness * surface.Material.specularScale;
    
    // フレネル反射率(非金属は正面4％、金属はベースカラーで強く反射)
    float3 F0 = lerp(g_Common.DielectricF0.xxx, surface.Albedo, surface.Material.metallic);
    float NdotV = max(dot(surface.Normal, surface.ViewDir), 0.0f);
    float3 fresnel = F0 + (1.0f - F0) * pow(1.0f - NdotV, g_Common.FresnelPower);
    
    float3 reflWeight = fresnel * reflectStrength;
    float maxReflWeight = max(reflWeight.r, max(reflWeight.g, reflWeight.b));
    
    // 実強度によるアーリーリターン
    if (maxReflWeight <= g_Common.ReflectEffectiveMin) return;
    
    // 反射面であることをフル解像度へ記録(低解像度時の非代表ピクセルでも記録する)
    payload.SurfaceNormal = surface.Normal;
    payload.SurfaceRoughness = surface.Material.roughness;
    
    // 低解像度反射時の非代表ピクセルは反射レイを撃たない
    if (payload.ReflectionDistance < 0.0f) return;
    
    // 反射レイの設定(スケールが大きいシーンのためオフセットを確保)
    float reflBias = max(REFLECT_NORMAL_BIAS, RayTCurrent() * POW_MIN_EPSILON);
    RayDesc reflRay;
    reflRay.Origin = surface.WorldPos + surface.Normal * reflBias;
    reflRay.Direction = reflect(WorldRayDirection(), surface.Normal);
    reflRay.TMin = RAY_TMIN;
    reflRay.TMax = RAY_TMAX;
    
    RayPayload reflPayload = (RayPayload)0;
    reflPayload.Color = float4(0.0f, 0.0f, 0.0f, 1.0f);
    reflPayload.Depth = payload.Depth + 1u;
    reflPayload.HitDistance = RAY_TMAX;
    reflPayload.ReflectionDistance = RAY_TMAX;
    reflPayload.SurfaceRoughness = -1.0f;
    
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
    
    // 1次ヒット地点までの距離フォグ透過率を掛けて加算合成時の整合を保つ
    float fogTransmittance = 1.0f - ComputeFogFactor(RayTCurrent(), surface.WorldPos);
    payload.ReflectionColor = reflPayload.Color.rgb * reflWeight * fogTransmittance;
    payload.ReflectionDistance = reflPayload.HitDistance;
}

// ─────────────────────────────────────────────────────────────────────────────
//  ClosestHit エントリポイント
// ─────────────────────────────────────────────────────────────────────────────
[shader("closesthit")]
void ClosestHit(inout RayPayload payload,
                in BuiltInTriangleIntersectionAttributes attr)
{
    HitSurface hit;
    if (!BeginPrimaryHit(attr, payload, hit)) return;
    
    // ── ライティング計算 ───────────────────────────────────────────────
    SurfaceInfo surface = MakeSurfaceInfo(hit);
    
    // 1．環境光の計算
    float3 finalColor = EvaluateBaseLighting(surface, false);

    // 2．各ライトの寄与を加算
    [unroll]
    for (uint i = 0; i < SPOT_LIGHT_COUNT; i++)
    {
        finalColor += EvaluateSpotLight(surface, g_spotLight[i], g_Scene);
    }
    
    // 3．鏡面反射レイ
    EvaluateReflection(surface, payload);

    FinalizeHitPayload(finalColor, hit.WorldPos, payload);
}

[shader("closesthit")]
void ClosestHit_Emissive(inout RayPayload payload,
                in BuiltInTriangleIntersectionAttributes attr)
{
    HitSurface hit = FetchHitSurface(attr, false);
    
    // ── ライティング計算 ───────────────────────────────────────────────
    SurfaceInfo surface = MakeSurfaceInfo(hit);
    
    float3 finalColor = g_AmbientColor + surface.Material.emissive;
    
    FinalizeHitPayload(finalColor, hit.WorldPos, payload);
}

[shader("closesthit")]
void ClosestHit_Skin(inout RayPayload payload,
                in BuiltInTriangleIntersectionAttributes attr)
{
    HitSurface hit;
    if (!BeginPrimaryHit(attr, payload, hit)) return;
    
    // ── ライティング計算 ───────────────────────────────────────────────
    SurfaceInfo surface = MakeSurfaceInfo(hit);
    
    // 1．環境光の計算
    float3 finalColor = EvaluateBaseLighting(surface, false);

    // 2．ライトの寄与を加算
    [unroll]
    for (uint i = 0; i < SPOT_LIGHT_COUNT; i++)
    {
        finalColor += EvaluateSpotLight_Skin(surface, g_spotLight[i], g_Scene);
    }
    
    FinalizeHitPayload(finalColor, hit.WorldPos, payload);
}

[shader("closesthit")]
void ClosestHit_Hair(inout RayPayload payload,
                in BuiltInTriangleIntersectionAttributes attr)
{
    HitSurface hit;
    if (!BeginPrimaryHit(attr, payload, hit)) return;
    
    // 毛束・繊維の凹凸と縦筋を法線・アルベドに適用
    ApplyHairDetail(hit.UV, hit.Lod, hit.WorldTangent, hit.Normal, hit.Albedo);    
    
    // ── ライティング計算 ───────────────────────────────────────────────
    SurfaceInfo surface = MakeSurfaceInfo(hit);
            
    // 1．環境光の計算(うっすらSheenを加える)
    float3 finalColor = EvaluateBaseLighting(surface, true);

    // 2．各ライトの寄与を加算
    [unroll]
    for (uint i = 0; i < SPOT_LIGHT_COUNT; i++)
    {
        finalColor += EvaluateSpotLight_Hair(surface, g_spotLight[i], g_Scene);
    }
    
    FinalizeHitPayload(finalColor, hit.WorldPos, payload);
}

[shader("closesthit")]
void ClosestHit_Eye(inout RayPayload payload,
	in BuiltInTriangleIntersectionAttributes attr)
{
    HitSurface hit;
    if (!BeginPrimaryHit(attr, payload, hit)) return;
    
    // ── ライティング計算 ───────────────────────────────────────────────
    SurfaceInfo surface = MakeSurfaceInfo(hit);
    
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
        float3 dirColor = lerp(dirLuma.xxx, g_DirLight.Color, g_Eye.LightColorBlend);
        float dirWrap = ComputeWrapDiffuse(dot(surface.Normal, -g_DirLight.Direction), g_Eye.DiffuseWrap);
        finalColor += surface.Albedo * dirColor * lidTint
                   * (g_DirLight.Intensity * dirWrap * g_Eye.LightScale);
    }
    
    [unroll]
    for (uint i = 0; i < SPOT_LIGHT_COUNT; i++)
    {
        finalColor += EvaluateSpotLight_Eye(surface, g_spotLight[i], lidTint, lidMask);
    }
    
    FinalizeHitPayload(finalColor, hit.WorldPos, payload);
}

[shader("closesthit")]
void ClosestHit_Cloth(inout RayPayload payload,
                in BuiltInTriangleIntersectionAttributes attr)
{
    HitSurface hit;
    if (!BeginPrimaryHit(attr, payload, hit)) return;
    
    if (HitKind() == HIT_KIND_TRIANGLE_BACK_FACE)
    {
        hit.Normal = -hit.Normal;
        hit.GeoNormal = -hit.GeoNormal;
    }
    
    // 布の折り目ディテール(fabricFreq > 0の時のみ有効)
    ApplyFabricDetail(hit.UV, hit.Lod, hit.WorldTangent, GetCurrentMaterial(), hit.Normal, hit.Albedo);
   
    // ── ライティング計算 ───────────────────────────────────────────────
    SurfaceInfo surface = MakeSurfaceInfo(hit);
    
    // 1．環境光の計算(うっすらSheenを加える)
    float3 finalColor = EvaluateBaseLighting(surface, true);

    // 2．ライトの寄与を加算
    [unroll]
    for (uint i = 0; i < SPOT_LIGHT_COUNT; i++)
    {
        finalColor += EvaluateSpotLight_Cloth(surface, g_spotLight[i], g_Scene);
    }
    
    FinalizeHitPayload(finalColor, hit.WorldPos, payload);

}

[shader("closesthit")]
void ClosestHit_Monitor(inout RayPayload payload,
                in BuiltInTriangleIntersectionAttributes attr)
{
    // 2カメ表示先モニターが直接または反射経由で参照されたことを記録
    const bool isSubCamMonitor = InstanceID() == SUBCAM_MONITOR_INSTANCE_ID;
    if (isSubCamMonitor)
    {
        CountRay(RAY_STAT_SUBCAM_MONITOR_HIT);
    }
    
    HitSurface hit;
    if (!BeginPrimaryHit(attr, payload, hit, true, false))
    {
        // 2次反射レイで背面モニターに当たった場合も2カメ映像の色を使う
        if(isSubCamMonitor && payload.Depth > 0u)
        {
            float3 subAlbedo =
                SRGBToLinear(g_SubCamTex.SampleLevel(g_Sampler, hit.UV, 0.0f).rgb);
            float3 reflColor = subAlbedo * (g_AmbientColor + GetCurrentMaterial().emissive);
            FinalizeHitPayload(reflColor, hit.WorldPos, payload);
        }
        return;
    }
    
    // ── ライティング計算 ───────────────────────────────────────────────
    SurfaceInfo surface = MakeSurfaceInfo(hit);
    
    uint texW, texH;
    if(isSubCamMonitor)
    {
        g_SubCamTex.GetDimensions(texW, texH);
        surface.Albedo = SRGBToLinear(g_SubCamTex.SampleLevel(g_Sampler, hit.UV, 0.0f).rgb);
    }
    else
    {
        g_DiffuseTex.GetDimensions(texW, texH);
    }
    float2 texSize = float2(texW, texH);
    
    // 1．LED 1粒の中を単色に揃える(セル中心UV+セル幅ミップでサンプリング)
    float ledFade = ComputeMonitorLedFade(hit.Lod);
    float3 monitorAlbedo = surface.Albedo;
    if (ledFade > 0.0f)
    {
        float2 cellUV = ComputeMonitorLedCellUV(hit.UV, texSize);
        float cellLod = isSubCamMonitor ? 0.0f : ComputeMonitorLedCellLod(hit.Lod);
        float3 cellColor = isSubCamMonitor
            ? SRGBToLinear(g_SubCamTex.SampleLevel(g_Sampler, cellUV, 0.0f).rgb)
            : SRGBToLinear(g_DiffuseTex.SampleLevel(g_Sampler, cellUV, cellLod).rgb);
       
    	// ドットが見えている間(ledFade>=0.25)は100%単色、遠景で消えきる直前だけ元色へ戻す
        float snapBlend = ComputeMonitorLedSnapBlend(ledFade);
    	monitorAlbedo = lerp(surface.Albedo, cellColor, snapBlend);
    }
    
    // 2．LEDドットを乗算して発光
    float monitorMask = EvaluateMonitorMask(hit.UV, hit.Lod, texSize, g_Time);
    float3 finalColor = monitorAlbedo * (g_AmbientColor + surface.Material.emissive * monitorMask);

    // 3．カバーガラス表面の映り込み
    EvaluateReflection(surface, payload);
    
    FinalizeHitPayload(finalColor, hit.WorldPos, payload);    
}
