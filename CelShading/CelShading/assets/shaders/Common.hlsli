#ifndef COMMON_HLSLI
#define COMMON_HLSLI

static const float PI = 3.14159265f;
static const float TWO_PI = 6.28318530f;

// 汎用計算・安全ガード用定数
static const float EPSILON = 1e-6f; // ゼロベクトル判定などの微小値
static const float UP_AXIS_THRESHOLD = 0.99f; // 接線フォールバック時の法線Y軸判定
static const float POW_MIN_EPSILON = 1e-4f; // pow(0)によるNaN防止の下限値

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
    SpotLight g_spotLight[3];
    float3 g_AmbientColor;
    float g_Padding;
};

// ペイロード: ClosestHit / Miss が書き込む色
struct RayPayload
{
    float4 Color;
    uint Depth; // 現在の再帰深度
};


// シャドウレイ用ペイロード
struct ShadowPayload
{
    bool isShadowed;
};

#endif
