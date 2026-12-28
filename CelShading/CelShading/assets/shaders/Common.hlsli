#ifndef COMMON_HLSLI
#define COMMON_HLSLI

// 数学定数
static const float PI     = 3.14159265f;
static const float TWO_PI = 6.28318530f;

// 汎用計算・安全ガード用定数
static const float EPSILON              = 1e-6f; // ゼロベクトル判定などの微小値
static const float TINY_EPSILON         = 1e-20f; // 面積計算・log2用の極小ガード値
static const float POW_MIN_EPSILON      = 1e-4f; // pow(0)によるNaN防止の下限値
static const float UP_AXIS_THRESHOLD    = 0.99f; // 接線フォールバック時の法線Y軸判定
static const float GRAZING_COS_MIN      = 0.05f; // 浅い角度での除算発散を防ぐcos下限値
static const float3 REC709_LUMA_WEIGHTS = float3(0.2126f, 0.7152f, 0.0722f); // 相対輝度を計算する重み係数

// レイトレーシング共通設定定数
static const float RAY_TMIN = 0.01f; // レイの最小判定距離
static const float RAY_TMAX = 10000.0f; // レイの最大判定距離
static const uint INSTANCE_MASK_ALL   = 0xFFu; // 全インスタンスをヒット対象にするマスク
static const uint RAY_CONTRIB_PRIMARY = 0u; // 通常レイのHitGroupオフセット
static const uint RAY_CONTRIB_SHADOW  = 0u; // シャドウレイのHitGroupオフセット
static const uint GEOM_STRIDE_PRIMARY = 0u; // 通常レイのジオメトリ単位ストライド
static const uint GEOM_STRIDE_SHADOW  = 0u; // シャドウレイのストライド(ClosestHitスキップ)
static const uint MISS_INDEX_PRIMARY  = 0u; // 通常レイ用Missシェーダー番号
static const uint MISS_INDEX_SHADOW   = 1u; // シャドウレイ用Missシェーダー番号

// PBR / ライティング共通定数
static const uint SPOT_LIGHT_COUNT = 5u; // シーン内のスポットライト数

// ── レイ本数計測用カウンタ（Root UAV: u3） ────────────────────────────────
#ifndef ENABLE_RAY_STATS
#define ENABLE_RAY_STATS 1
#endif

static const uint RAY_STAT_PRIMARY            = 0u; // プライマリレイ
static const uint RAY_STAT_REFLECT            = 1u; // 鏡面反射レイ
static const uint RAY_STAT_SHADOW             = 2u; // ライティング用シャドウレイ
static const uint RAY_STAT_VOLFOG             = 3u; // ボリュームフォグ用シャドウレイ
static const uint RAY_STAT_SUBCAM_MONITOR_HIT = 4u; // 2カメ表示先モニターへのヒット数

// LiveStageのメッシュ番号
// CreateTLASでInstanceID=メッシュ番号
static const uint SUBCAM_MONITOR_INSTANCE_ID = 2u;

#if ENABLE_RAY_STATS
RWStructuredBuffer<uint> g_RayCounters : register(u5);
#endif

// Wave単位で加算を集約し、アトミック競合による計測オーバーヘッドを抑える
void CountRay(uint statIndex)
{
    uint activeCount = WaveActiveCountBits(true);
    if (WaveIsFirstLane())
    {
        InterlockedAdd(g_RayCounters[statIndex], activeCount);
    }
}

// sRGB → Linear変換(IEC 61966-2-1)
float3 SRGBToLinear(float3 srgb)
{
    srgb = max(srgb, 0.0f);
    float3 low = srgb / 12.92f;
    float3 high = pow(max((srgb + 0.055f) / 1.055f, POW_MIN_EPSILON), 2.4f);
    
    return lerp(low, high, step(0.04045f, srgb));
}

// カラー値を1つの明るさへ変換
float ComputeLuminance(float3 linearColor)
{
    return dot(linearColor, REC709_LUMA_WEIGHTS);
}

// 平行光源データ
struct DirectionalLight
{
    float3 Direction; // 光の進行方向
    float Intensity; // 光の強さ
    float3 Color; // 光の色
    float Padding;
};

// スポットライトデータ
struct SpotLight
{
    float3 Position; // ライトの位置
    float Range; // 光が届く最大距離
    float3 Direction; // 照射方向(正規化済み)
    float InnerCos; // 内側角度のcos値
    float3 Color; // 光の色
    float OuterCos; // 外側角度のcos値
    float Intensity; // 光の強さ
    float3 Padding;
};

// マテリアルパラメータ
struct MaterialParam
{
    float3 emissive; // 自己発光色
    float roughness; // 粗さ
    float metallic; // 光沢
    float specularScale; // 反射強度
    float sheen; // 輪郭光沢の強度
    float wrap; // 陰影の柔らかさ
    float3 sheenColor; // 輪郭光沢の色
    float fabricFreq; // 折り目の細かさ
};

// ── グローバルルートシグネチャ ─────────────────────────────────────────────
cbuffer RayTracingCB : register(b0)
{
    float4x4 g_ViewInv;
    float4x4 g_ProjInv;
    DirectionalLight g_DirLight;
    SpotLight g_spotLight[SPOT_LIGHT_COUNT];
    float3 g_AmbientColor;
    float g_Time;
};

// ペイロード: ClosestHit / Miss が書き込む色
struct RayPayload
{
    float4 Color;
    uint   Depth;              // 現在の再帰深度
    float  HitDistance;        // プライマリレイのヒット距離(ボリュームフォグ用)
    float3 ReflectionColor;    // 反射色 x reflWeight(RGB)
    float  ReflectionDistance; // 反射レイのヒット距離
    float3 SurfaceNormal;      // 1次ヒット面のワールド法線
    float  SurfaceRoughness;   // 1次ヒット面のroughness(非反射面は-1.0f)
};


// シャドウレイ用ペイロード
struct ShadowPayload
{
    bool isShadowed;
};

#include "ShaderTuning.hlsli"

#endif
