#pragma once
#include "Scene/Scene.h"
#include "Core/Engine.h"
#include "Core/Tools/SceneControlGUI.h"
#include "Objects/Objects.h"
#include "Graphics/ConstantBuffer.h"
#include "Graphics/DescriptorHeap.h"
#include "Graphics/RayTracingPipeline.h"
#include "Graphics/ShaderTuning.h"
#include "Core/ComPtr.h"
#include <d3d12.h>
#include <vector>
#include <chrono>

#include "Graphics/Light.h"
#include "Objects/Camera.h"
#include "Objects/Lights/SpotLightController.h"

// ─────────────────────────────────────────────────────────────────────────────
//  シェーダーテーブルの各レコードに書き込む定数（ローカルルートシグネチャ用）
// ─────────────────────────────────────────────────────────────────────────────

struct alignas(256) RayTracingCB
{
	XMMATRIX ViewInv; // ビュー逆行列
	XMMATRIX ProjInv; // プロジェクション逆行列
	DirectionalLightCB DirLight;
	SpotLightCB SpotLight[5];
	XMFLOAT3 AmbientColor;
	float Time; // 経過時間(秒)
};

// ─────────────────────────────────────────────────────────────────────────────
//  DXR（DirectX Raytracing）を用いたシーン
//
//  Init() でBLAS/TLAS/シェーダーテーブル等を構築し、
//  Draw() で DispatchRays を発行してUAVへ書き込んだ後
//  スワップチェインのRTVにコピーします。
// ─────────────────────────────────────────────────────────────────────────────
class RayTracingScene : public Scene {
public:
	~RayTracingScene() override;
	bool Init()   override;
	void Update() override;
	void Draw()   override;

private:
	std::chrono::steady_clock::time_point m_prevTime{};
	float m_elapsedTime = 0.0f;

	// ── モデルデータ ──────────────────────────────────────────────────────────
	// 表示するモデル数
	static constexpr UINT kModelCount = 2;
	Objects::ModelBase* m_models[kModelCount] = {};
	// 各モデルの先頭メッシュの通し番号（BLAS・ヒットグループ・ディスクリプタ共通のインデックス）
	UINT m_meshBase[kModelCount] = {};
	// 全モデルの合計メッシュ数
	UINT m_totalMeshes = 0;

	// ── カメラ / 定数バッファ ─────────────────────────────────────────────────
	ConstantBuffer* m_rayTracingCB[Engine::FRAME_BUFFER_COUNT] = {};
	Objects::Camera* m_camera = nullptr;
	float m_distance = 0.0f;

	// ── 2カメ（ステージモニター中継用） ──────────────────────────────────────
	static constexpr UINT kSubCamWidth = 819;
	static constexpr UINT kSubCamHeight = 579;
	static constexpr UINT kSubCamMonitorMeshIndex = 2;
	static constexpr float kSubCamHz = 1.0f / 30.0f; // モニターのリフレッシュレート
	float m_subCamReflashCt = 0.0f;
	bool m_subCamNeedInitialRender = true;
	bool m_shouldRenderSubCam = false;
	ConstantBuffer* m_subRayTracingCB[Engine::FRAME_BUFFER_COUNT] = {};
	Objects::Camera* m_subCamera = nullptr;
	ComPtr<ID3D12Resource> m_subCamRawBuffer; // Pass0 描画用(UAV)
	ComPtr<ID3D12Resource> m_subCamFilteredBuffer; // モニター表示用(SRV)
	bool m_subCamMonitorVisible = true; // 起動直後は可視扱いで初回描画する

	// ── ライト ─────────────────────────────────────────────────
	static constexpr UINT kSpotLightCount = 5u;
	DirectionalLightCB m_dirLightCB = {};
	Objects::Lights::SpotLightController m_spotLightCtrl;

	// ── アクセラレーション構造 ────────────────────────────────────────────────
	bool m_asDirty = false; // モデルが変形・移動したフレームだけtrueにする
	// BLAS: メッシュ1本ごとに1つ
	std::vector<ComPtr<ID3D12Resource>> m_blas;
	std::vector<ComPtr<ID3D12Resource>> m_blasScratch;
	std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> m_blasGeomDescs;
	std::vector<D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC> m_blasBuildDescs;
	// TLAS: シーン全体を1つにまとめる
	ComPtr<ID3D12Resource> m_tlas;
	ComPtr<ID3D12Resource> m_tlasScratch;
	ComPtr<ID3D12Resource> m_instanceDescBuffer[Engine::FRAME_BUFFER_COUNT];
	D3D12_RAYTRACING_INSTANCE_DESC* m_mappedInstanceDescs[Engine::FRAME_BUFFER_COUNT] = {};
	D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC m_tlasBuildDesc = {};

	bool BuildBLAS(); // 全メッシュのBLASを構築
	void UpdateBLAS(ID3D12GraphicsCommandList4* cmd);
	bool BuildTLAS(); // TLASを構築
	void UpdateTLAS(ID3D12GraphicsCommandList4* cmd, UINT currentIndex);

	// ── レイトレーシングパイプライン + シェーダーテーブル ───────────────────────────────────────────
	RayTracingPipeline m_pipeline;

	// ── 出力バッファ（UAV） ───────────────────────────────────────────────────
	ComPtr<ID3D12Resource> m_outputBuffer;     // フル解像度カラー(R8G8B8A8_UNORM)
	ComPtr<ID3D12Resource> m_hdrBuffer;        // Pass1 HDRカラー(R16G16B16A16_FLOAT)
	ComPtr<ID3D12Resource> m_hitDistBuffer;    // フル解像度ヒット距離(R32_FLOAT)
	ComPtr<ID3D12Resource> m_volFogBuffer;     // 低解像度ボリュームフォグ(R16G16B16A16_FLOAT)
	ComPtr<ID3D12Resource> m_reflBufferA;      // フル解像度 生反射 / ブラー入力(R16G16B16A16_FLOAT)
	ComPtr<ID3D12Resource> m_reflBufferB;      // フル解像度 水平ブラー出力(R16G16B16A16_FLOAT)
	ComPtr<ID3D12Resource> m_reflGuideBuffer;  // フル解像度 反射ガイド(XYZ:法線，W:roughness)
	ComPtr<ID3D12Resource> m_bloomBufferA;     // 低解像度ブルームA(R16G16B16A16_FLOAT)
	ComPtr<ID3D12Resource> m_bloomBufferB;     // 低解像度ブルームB(R16G16B16A16_FLOAT)

	UINT m_volFogWidth = 0;
	UINT m_volFogHeight = 0;
	UINT m_reflWidth = 0;
	UINT m_reflHeight = 0;
	UINT m_bloomWidth  = 0;
	UINT m_bloomHeight = 0;

	
	D3D12_CPU_DESCRIPTOR_HANDLE m_outputUAVCpuHandle = {};
	D3D12_GPU_DESCRIPTOR_HANDLE m_outputUAVGpuHandle = {};

	// DXR用ディスクリプタヒープ（UAV・TLAS SRV・CB を1本に集約）
	ComPtr<ID3D12DescriptorHeap> m_dxrDescHeap;
	UINT                         m_dxrDescIncrementSize = 0;

	// ヒープ内の各スロット（番号）
	// グローバルヒープ: UAV(0), TLAS(1) の固定2枠 + メッシュごとのテクスチャ(2～)
	enum DxrHeapSlot : UINT {
		// DXR Pass 0 (2カメ) + Pass 1・2用(u0..u4 / t0..t1)
		SLOT_SUBCAM_RAW_UAV      = 0,  // u0 (DXR Pass0):             2カメ書き込み UAV[0]
		SLOT_SUBCAM_FILTERED_UAV = 1,  // u0 (Compute Pass 0.5):      2カメ書き込み UAV[1]
		SLOT_HDR_UAV             = 2,  // u0 (DXR PASS 1/ReflBlurV):  HDRカラー UAV
		SLOT_HITDIST_UAV         = 3,  // u1 (DXR Pass 1):            ヒット距離 UAV
		SLOT_VOLFOG_UAV          = 4,  // u2 (DXR Pass 2):            半解像度フォグ UAV
		SLOT_REFL_A_UAV          = 5,  // u3 (DXR Pass 1):            生反射 UAV
		SLOT_REFL_GUIDE_UAV      = 6,  // u4 (DXR Pass 1):            反射ガイド UAV
		SLOT_TLAS_SRV            = 7,  // t0 (DXR):                   TLAS SRV
		SLOT_HITDIST_SRV         = 8,  // t1 (DXR Pass 2):            ヒット距離 SRV
		SLOT_SUBCAM_RAW_SRV      = 9,  // t0 (Compute Pass 0.5):      2カメ表示 SRV[0]
		SLOT_SUBCAM_FILTERED_SRV = 10, // t3 (DXR Pass 0/1):          2カメ表示 SRV[1]
		
		// 反射ブラー用 UAV / SRV (Pass 2.5)
		SLOT_REFL_B_UAV          = 11, // u0 (ReflBlurH):             反射中間バッファB UAV
		SLOT_REFL_A_SRV          = 12, // t0 (ReflBlurH):             生反射A SRV
		SLOT_REFL_B_SRV          = 13, // t0 (ReflBlurV):             反射中間バッファB SRV
		SLOT_REFL_GUIDE_SRV      = 14, // t1 (ReflBlur H/V):          反射ガイド SRV
		SLOT_REFL_HITDIST_SRV    = 15, // t2 (ReflBlur H/V):          ヒット距離 SRV(t1と2連続)

		// ブルーム・コンポジット用UAV
		SLOT_OUTPUT_UAV          = 16, // u0 (Composite):             最終LDR出力 UAV
		SLOT_BLOOM_A_UAV         = 17, // u0 (Extract/BlurV):         ブルームA UAV
		SLOT_BLOOM_B_UAV         = 18, // u0 (BlurH):                 ブルームB UAV
		
		// コンポジット用SRV 4枚連続(t0..t3) + ブルーム入力兼用
		SLOT_HDR_SRV             = 19, // t0 (Composite / Extract):    HDRカラー SRV
		SLOT_COMP_HITDIST_SRV    = 20, // t1 (Composite):              ヒット距離 SRV
		SLOT_VOLFOG_SRV          = 21, // t2 (Composite):              低解像度フォグ SRV
		SLOT_BLOOM_A_SRV         = 22, // t3 (Composite) / t0 (BlurH): ブルームA SRV 
		SLOT_BLOOM_B_SRV         = 23, // t0 (BlurV):                  ブルームB SRV

		SLOT_TEX_BEGIN           = 24, // メッシュ用SRVの先頭
		SLOT_PER_MESH            = 3,  // 1メッシュあたり [テクスチャ, 頂点バッファ, インデックスバッファ] の3スロット
	};

	bool CreateOutputBuffer();
	bool CreateDxrDescriptorHeap();
	void UpdateDescriptors(ID3D12GraphicsCommandList4* cmd, UINT currentIndex);

	bool CreateTex2DUAV(
		DXGI_FORMAT fmt, UINT w, UINT h,
		ComPtr<ID3D12Resource>& outRes, const char* label);
	void RegisterTexUAV(UINT slot, ID3D12Resource* res, DXGI_FORMAT fmt);
	void RegisterTexSRV(UINT slot, ID3D12Resource* res, DXGI_FORMAT fmt);
	bool ApplyPassScalesIfNeeded();

	// ── シェーダー / ポストプロセス動的チューニング ────────────────────
	ConstantBuffer* m_shaderTuningCB[Engine::FRAME_BUFFER_COUNT] = {};
	ShaderTuningCB m_shaderTuning = {};
	PostProcessTuning m_postProcessTuning = {};

	// ── マテリアルバッファ（グローバル StructuredBuffer 用） ────────────────
	ComPtr<ID3D12Resource> m_materialBuffer[Engine::FRAME_BUFFER_COUNT];
	MaterialParam* m_mappedMaterials[Engine::FRAME_BUFFER_COUNT] = {};

	bool CreateMaterialBuffers();
	void SyncMaterialBuffer(UINT frameIndex);

	// ── レイ本数計測用バッファ（GPU カウンタ） ────────────────────────────
	enum RayStatCamera : UINT {
		RAY_CAM_MAIN = 0,
		RAY_CAM_SUB = 1,
		RAY_CAM_COUNT
	};
	
	static constexpr UINT kRayStatCount = 5;
	ComPtr<ID3D12Resource> m_rayCountBuffer[RAY_CAM_COUNT];
	ComPtr<ID3D12Resource> m_rayCountZeroUpload;
	ComPtr<ID3D12Resource> m_rayCountReadback[Engine::FRAME_BUFFER_COUNT][RAY_CAM_COUNT];
	const uint32_t* m_mappedRayCountReadback[Engine::FRAME_BUFFER_COUNT][RAY_CAM_COUNT] = {};
	bool m_rayCountReady[Engine::FRAME_BUFFER_COUNT] = {};

	bool CreateRayCountBuffers();
	void ReadbackRayStats(UINT currentIndex);

	Tools::ReflectionBlurParams m_reflBlurParams;
	Tools::PassScaleParams m_passScales;
	Tools::PassScaleParams m_appliedPassScales;

	// ── ヘルパー ──────────────────────────────────────────────────────────────
	// GPU上にバッファを確保する汎用ヘルパー
	static ComPtr<ID3D12Resource> CreateBuffer(
		UINT64 size,
		D3D12_RESOURCE_FLAGS flags,
		D3D12_RESOURCE_STATES initialState,
		D3D12_HEAP_TYPE heapType = D3D12_HEAP_TYPE_DEFAULT);

	// コマンドを即時実行して完了を待つ（AS構築用）
	void ExecuteAndWait();
};
