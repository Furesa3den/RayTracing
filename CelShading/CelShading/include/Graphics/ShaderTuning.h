#pragma once
#include <DirectXMath.h>
#include <cstdint>

// ── 共通ライティング / 反射 / 2カメ露出 ────────────────────────────────────
struct alignas(16) CommonLightingTuning
{
	float specShininessMin = 4.0f; // 最も粗い面の光沢指数
	float specShininessMax = 128.0f; // 最も滑らかな面の光沢指数
	float dielectricF0 = 0.04f; // 非金属の正面フレネル反射率
	float fresnelPower = 5.0f; // Schlickフレネル近似の指数

	float reflectRoughnessMax = 0.65f; // これより粗い面は鏡面反射レイを撃たない
	float reflectEffectiveMin = 0.010f; // フレネル込みの実強度がこの値未満なら撃たない
	float shadowNormalBias = 0.050f; // シャドウアクネ防止の法線方向オフセット
	float subCamExposure = 1.0f; // 2カメ映像の露出調整用
};
static_assert(sizeof(CommonLightingTuning) == 32);

// ── Skin シェーダー用 ─────────────────────────────────────────────
struct alignas(16) SkinTuning
{
	DirectX::XMFLOAT3 shadowTint = { 0.24f,0.13f,0.10f }; // 影側に残す暖色透過光
	float sssStrength = 0.85f; // 皮下散乱の強さ

	DirectX::XMFLOAT3 sssColor = { 1.00f,0.36f,0.22f }; // 明暗境界の皮下散乱色
	float sssShadowKeep = 0.35f; // 遮蔽影側での皮下散乱残存率

	float lightColorBlend = 0.65f; // ライト色の反映率(1.0で物理そのまま)
	float pad[3] = {}; // 16バイト用パディング
};
static_assert(sizeof(SkinTuning) == 48);

// ── Hair シェーダー用 ─────────────────────────────────────────────
struct alignas(16) HairTuning
{
	uint32_t useWorldDown = 1u; // 基準ベクトル(0u: メッシュ，1u: ワールド)
	uint32_t strandAlongV = 1u; // 天使の輪の基準ベクトル
	float specDiffuseSuppress = 0.60f; // 拡散反射が明るい箇所でハイライトを抑える割合
	float detailFadeLod = 5.0f; // 遷移ディテールが消えるLOD上限(モアレ防止)

	float strandFreq = 45.0f; // 太めの毛束の細かさ
	float strandFineFreq = 160.0f; // 細かい髪の遷移の細かさ
	float strandBump = 0.14f; // 毛束の凹凸に寄る法線揺らぎの強さ
	float strandAlbedoAmp = 0.045f;// 毛束の縦筋による明暗の幅

	float crownFadeStart = 0.30f; // ディテールが薄くなり始める上向き度合い
	float crownFadeEnd = 0.65f; // ディテールが完全に消える上向き度合い
	float jitterFreq = 35.0f; // 毛束の細かさ(大きいほど細かいギザ付き)
	float jitterAmp = 0.08f; // ギザ付きの上下揺れ幅(0.0で一直線の帯)

	DirectX::XMFLOAT3 spec1Color = { 1.0f,0.96f,0.88f }; // 1次ハイライトカラー
	float spec1Shift = -0.05f; // 1次ハイライトの帯の上下位置(負で上寄り/正で下寄り)

	float spec1Exponent = 90.0f; // 1次ハイライトの帯の細さ(大きいほど鋭く細い)
	float spec1Scale = 0.22f; // 1次ハイライトの強さ
	float spec1WhiteBlend = 0.30f; // 髪色に混ぜる1次ハイライトの白の割合
	float spec1CelBlend = 0.35f; // 1次ハイライトのセル調のくっきりエッジにする割合

	float spec1CelMin = 0.30f;
	float spec1CelMax = 0.55f;
	float spec2Shift = -0.18f; // 1次ハイライト寄り少しずらす
	float spec2Exponent = 20.0f; // 1次寄り太く広げる

	float spec2Scale = 0.28f; // 2次ハイライトの強さ
	float spec2AlbedoBoost = 1.05f; // 2次ハイライトを髪色を少し明るくして乗せる倍率
	float specWrapMin = -0.15f; // 裏面側でハイライトが消える境界
	float specWrapMax = 0.25f; // 正面側でハイライトが最大になる境界

	float rimPower = 3.5f; // 輪郭の細さ(大きいほどフチだけ光る)
	float rimStrength = 0.35f; // 輪郭の透け光の強さ
	float rimBacklightMin = 0.25f; // 正面光でも残す最低リム割合
	float rimWrapMin = 0.35f; // 影側でも残す最低リム割合

	float rimAlbedoBoost = 1.15f; // リムに乗せる髪色の明るさ倍率
	float rimColorBlend = 0.40f; // 髪色とsheenColorの混合比率
	float pad[2] = {}; // 16バイト用パディング
};
static_assert(sizeof(HairTuning) == 144);

// ── Eye シェーダー用 ──────────────────────────────────────────
struct alignas(16) EyeTuning
{
	float lightColorBlend = 0.15f; // ライトカラーのブレンド率
	float diffuseWrap = 0.50f; // 顔の向きによる減衰の柔らかさ
	float lightScale = 0.75f; // 周囲の歯だと馴染ませるための明るさ倍率
	float lidShadowStart = 0.05f; // 影が始まる上向き度合い

	DirectX::XMFLOAT3 lidShadowTint = { 0.231f,0.266f,0.468f }; // 最暗部の乗算色
	float lidShadowEnd = 0.55f; // 影が最も濃くなる上向き度合い

	float catchlightExponent = 140.0f; // 光点の鋭さ(大きいほど小さく丸い点になる)
	float catchlightEdgeMin = 0.35f; // セル調エッジの開始しきい値
	float catchlightEdgeMax = 0.65f; // セル調エッジの終了しきい値
	float catchlightStrength = 0.70f; // キャッチライトの強さ

	float catchlightColorMix = 0.25f; // ライト色を混ぜる割合(0.0: 純白)
	float catchlightLidAtten = 0.50f; // 上まぶたの影領域でキャッチライトを抑える最低割合
	float catchlightMaxLum = 0.90f; // ブルーム暴走を防ぐキャッチライト輝度上限
	float pad = 0.0f; // 16バイト用パディング
};
static_assert(sizeof(EyeTuning) == 64);

// ── Cloth / Fabric シェーダー用 ─────────────────────────────────────
struct alignas(16) ClothTuning
{
	float weaveFadeEndLod = 4.0f; // 織り目が完全に消える LOD 値（モアレ防止）
	float weaveBumpStrength = 0.10f; // 織り目による法線凹凸の強さ (目安: 0.15～0.35)
	float weaveAlbedoAmp = 0.01f; // 織り目によるアルベド明暗の変化幅
	float delightGamma = 0.88f; // 暗部を持ち上げるガンマ値 (<1.0 で影を和らげる)

	float delightBlend = 0.15f; // 元の色と影緩和後の色のブレンド率
	float sheenRimPower = 4.0f; // 輪郭光沢の鋭さ（大きいほど縁だけに細く光る）
	float sheenDarkBase = 0.25f; // 影側でも残す起毛光沢の最低割合 (0.25～1.0)
	float sheenAlbedoLift = 0.05f; // 生地色を起毛光沢に混ぜる際の明るさ底上げ

	float sheenTintBlend = 0.50f; // sheenColor と生地色の混合比率
	float ambientSheenPower = 3.0f; // 環境光による輪郭光沢の鋭さ
	float ambientSheenScale = 0.35f; // 環境光による起毛光沢の強度係数
	float shadowBounce = 0.12f; // 遮蔽影側に残すわずかな間接・透過光
};
static_assert(sizeof(ClothTuning) == 48);

// ── Monitor シェーダー用 ─────────────────────────────────────────
struct alignas(16) MonitorTuning
{
	float ledTexelStep = 8.0f; // テクスチャ何テクセルごとに1LEDを配置するか(小さいほど細かい)
	float ledRadius = 0.34f; // LED発光部の半径(最大0.5)
	float ledSoftness = 0.05f; // ドット境界の柔らかさ
	float ledDarken = 1.00f; // ドット間の暗い隙間の暗さ(0.0=なし，1.0=真っ黒)

	float ledCoreBoost = 0.25f; // ドット中心の明るさ補正(全体の暗くなりすぎを防ぐ)
	float ledFadeEndLod = 2.0f; // モアレ防止のためLED粒間を消しきるLOD上限
	float ledSnapBlendWidth = 0.25f; // この値以下になったら元テクスチャへ戻し始める
	float scanlineCount = 180.0f; // 画面縦方向の横縞本数

	float scanlineStrength = 0.18f; // 横縞の暗さ(0.0=なし)
	float scanlineFadeEndLod = 3.0f; // 遠景モアレ防止のフェード上限LOD
	float scrollSpeed = 0.18f; // 1秒間に画面の何割を流れるか
	float scrollWidth = 0.12f; // 明るい帯の太さ(UV比率)

	float scrollBoost = 0.15f; // 帯が通過する瞬間の明るさ加算倍率
	float pad[3] = {};
};
static_assert(sizeof(MonitorTuning) == 64);

// ── 空・距離フォグ・高さフォグ・ボリュームフォグ用 ─────────────────────────
struct alignas(16) SkyFogTuning
{
	DirectX::XMFLOAT3 skyHorizonColor = { 0.214f, 0.214f, 0.214f }; // 下側(地平線寄り・薄いグレー)
	float fogMaxOpacity = 0.85f; // フォグの最大濃度(1.0未満にすると遠景がわずかに残る)

	DirectX::XMFLOAT3 skyZenithColor = { 0.073f,0.214f, 0.604f }; // 上側(天頂寄り・薄いブルー)
	float fogSkyHeightMax = 0.25f;// 背景の空にフォグが馴染む仰角の上限(0.0=水平線，1.0=真上)

	DirectX::XMFLOAT3 fogColor = { 0.004f, 0.005f, 0.010f }; // フォグの色
	float fogStartDistance = 300.0f; // フォグが掛かり始める距離(キャラが手前でかすまないように確保)

	float fogDensity = 0.0005f; // 距離フォグの濃さ(大きいほど手前から濃くなる)
	float fogHeightBase = 0.0f; // 最もスモークが濃い基準高さ(床のY座標)
	float fogHeightFalloff = 0.005f; // 高さに寄る減衰率(大きいほど床の低い位置だけに留まる)
	float fogHeightDensity = 0.00f; // 高さフォグの濃さ(0.0fで無効化)


	uint32_t volFogStepCount = 8u; // 分割ステップ数(8:軽量，24:標準，24:高品質)
	float volFogStartDistance = 10.0f; // 光芒の計算を始める手前距離(カメラ直前のちらつき防止)
	float volFogMaxDistance = 1500.0f; // 光芒を計算する最大距離(ステージの奥行きに合わせる)
	float volFogDensity = 0.0010f; // 空間中の霧密度(FOG_DENSITYと同じスケール感)

	float volFogExtinctionScale = 0.500f; // 距離による自己減衰の強さ
	float volFogScatterStrength = 7.5f; // スポットライトの光芒の明るさ倍率
	float volFogAnisotropy = 0.300f; // 前方散乱の強さ g (-1～1 / 高いほど逆光で強く光る)
	float volFogIsoBlend = 0.750f; // 等方性散乱の混合率(0.0:逆光重視 ～ 1.0:全方向均一)

	float volFogHeightFalloff = 0.003f; // 高さによる減衰率(0.0fで高さ均一、既存FOG_HEIGHT_BASEを基準)
	float volFogMinStepLength = 80.0f; // 1ステップあたりの最小刻み幅(短い区間の過剰分割を防ぐ)
	float pad[2] = {};
};
static_assert(sizeof(SkyFogTuning) == 112);

// ── DXR 共通定数バッファ (register(b1)) ────────────────────────────────────
struct alignas(256) ShaderTuningCB
{
	CommonLightingTuning Common;
	SkinTuning Skin;
	HairTuning Hair;
	EyeTuning Eye;
	ClothTuning Cloth;
	MonitorTuning Monitor;
	SkyFogTuning SkyFog;
};
static_assert(sizeof(ShaderTuningCB) == 512,
	"ShaderTuningCB must match HLSL layout(512 bytes).");

// ── CPU側管理（Bloom / Composite RootConstants・AmbientColor 用） ──────────
struct PostProcessTuning
{
	// Scene Ambient
	DirectX::XMFLOAT3 ambientColor = { 0.012f, 0.012f, 0.015f };

	// Bloom
	float bloomThreshold = 1.0f;
	float bloomKnee = 0.5f;
	float bloomSpread = 1.5f;
	float bloomIntensity = 1.0f;

	// Composite / Tonemap
	float bilateralDepthSigma = 0.03f;
	float bilateralSpatialSigma = 1.25f;
	float tonemapExposure = 1.0f;
};