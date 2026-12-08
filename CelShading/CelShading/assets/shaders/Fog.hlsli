#ifndef FOG_HLSLI
#define FOG_HLSLI

// ── フォグ共通設定 ─────────────────────────────────────────────────────────
// 暗いライブステージなら暗めの青紫〜黒、屋外なら空に近い色が馴染む
static const float3 FOG_COLOR       = float3(0.05f, 0.06f, 0.10f); // フォグの色
static const float FOG_MAX_OPACITY  = 0.85f; // フォグの最大濃度(1.0未満にすると遠景がわずかに残る)

// ── 距離フォグ（奥行き感：開始距離付き Exp2） ──────────────────────────────
static const float FOG_START_DISTANCE   = 300.0f; // フォグが掛かり始める距離(キャラが手前でかすまないように確保)
static const float FOG_DENSITY          = 0.001f; // 距離フォグの濃さ(大きいほど手前から濃くなる)

// ── 高さフォグ（床付近に溜まるステージスモーク表現） ───────────────────────
static const float FOG_HEIGHT_BASE      = 0.0f; // 最もスモークが濃い基準高さ(床のY座標)
static const float FOG_HEIGHT_FALLOFF   = 0.005f; // 高さに寄る減衰率(大きいほど床の低い位置だけに留まる)
static const float FOG_HEIGHT_DENSITY   = 0.00f; // 高さフォグの濃さ(0.0fで無効化)

// ── 背景（Miss シェーダー）用の地平線フォグ ────────────────────────────────
static const float FOG_SKY_HEIGHT_MAX = 0.25f; // 背景の空にフォグが馴染む仰角の上限(0.0=水平線，1.0=真上)

// 距離フォグの適用率(0.0～1.0)を計算
float ComputeDistanceFogFactor(float rayDistance)
{
    float fogDist = max(rayDistance - FOG_START_DISTANCE, 0.0f);
    float d = fogDist * FOG_DENSITY;
    
    return 1.0f - exp(-(d * d));
}

// 高さフォグの適用率(0.0～1.0)を計算(床付近ほど濃く、距離が伸びるほど厚くなる)
float ComputeHeightFogFactor(float rayDistance, float3 worldPos)
{
    if (FOG_HEIGHT_DENSITY <= 0.0f) { return 0.0f; }
    
    float heightAboveBase = max(worldPos.y - FOG_HEIGHT_BASE, 0.0f);
    float heightAtten = exp(-heightAboveBase * FOG_HEIGHT_FALLOFF);
    float fogDist = max(rayDistance - FOG_START_DISTANCE, 0.0f);
    
    return 1.0f - exp(-fogDist * FOG_HEIGHT_DENSITY * heightAtten);
}

// ヒット地点の色に距離フォグ+高さフォグを適用する
float3 ApplyFog(float3 color, float rayDistance, float3 worldPos)
{
    float distFog = ComputeDistanceFogFactor(rayDistance);
    float heightFog = ComputeHeightFogFactor(rayDistance, worldPos);

    // 2つのフォグを自然に合算(1-(1-a)(1-b))し、最大濃度でクランプ
    float fogFactor = 1.0f - (1.0f - distFog) * (1.0f - heightFog);
    fogFactor = min(saturate(fogFactor), FOG_MAX_OPACITY);

    return lerp(color, FOG_COLOR, fogFactor);
}

// 背景(Missシェーダー)の地平線付近をフォグ色に馴染ませる
float3 ApplySkyFog(float3 skyColor, float3 rayDirection)
{
    // レイが下向き～水平線付近ほどフォグ色を強く混ぜる
    float horizonFactor = 1.0f - smoothstep(0.0f, FOG_SKY_HEIGHT_MAX, max(rayDirection.y, 0.0f));
    float fogFactor = min(horizonFactor, FOG_MAX_OPACITY);

    return lerp(skyColor, FOG_COLOR, fogFactor);
}

#endif