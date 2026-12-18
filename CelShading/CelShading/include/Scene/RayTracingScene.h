#pragma once
#include "Scene/Scene.h"
#include "Core/Engine.h"
#include "Objects/Objects.h"
#include "Graphics/ConstantBuffer.h"
#include "Graphics/DescriptorHeap.h"
#include "Graphics/RayTracingPipeline.h"
#include "Core/ComPtr.h"
#include <d3d12.h>
#include <vector>
#include <chrono>

#include "Objects/Camera.h"

// ─────────────────────────────────────────────────────────────────────────────
//  シェーダーテーブルの各レコードに書き込む定数（ローカルルートシグネチャ用）
// ─────────────────────────────────────────────────────────────────────────────
struct DirectionalLightCB
{
	XMFLOAT3 direction; // ライトの方向(正規化済み)
	float intensity; // ライトの強度
	XMFLOAT3 color;
	float padding;
};

struct SpotLightCB
{
	XMFLOAT3 position;
	float range;
	XMFLOAT3 direction; // ライトの方向(正規化済み)
	float innerCos;
	XMFLOAT3 color;
	float outerCos;
	float intensity; // ライトの強度
	XMFLOAT3 padding;
};

struct alignas(256) RayTracingCB {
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
	Objects::Model* m_models[kModelCount] = {};
	// 各モデルの先頭メッシュの通し番号（BLAS・ヒットグループ・ディスクリプタ共通のインデックス）
	UINT m_meshBase[kModelCount] = {};
	// 全モデルの合計メッシュ数
	UINT m_totalMeshes = 0;

	// ── カメラ / 定数バッファ ─────────────────────────────────────────────────
	ConstantBuffer* m_rayTracingCB[Engine::FRAME_BUFFER_COUNT] = {};
	Objects::Camera* m_camera = nullptr;
	float m_distance = 0.0f;

	// ── ライト ─────────────────────────────────────────────────
	static constexpr UINT kSpotLightCount = 5u;
	DirectionalLightCB m_dirLightCB = {};
	SpotLightCB m_spotLightCB[kSpotLightCount] = {};
	XMFLOAT3 m_spotLightTarget = {};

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
	ComPtr<ID3D12Resource> m_bloomBufferA;     // 低解像度ブルームA(R16G16B16A16_FLOAT)
	ComPtr<ID3D12Resource> m_bloomBufferB;     // 低解像度ブルームB(R16G16B16A16_FLOAT)

	static constexpr UINT kVolFogDownscale = 4; // 1/X ボリュームフォグ解像度
	UINT m_volFogWidth = 0;
	UINT m_volFogHeight = 0;

	static constexpr UINT kBloomDownscale = 4; // 1/X ブルーム解像度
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
		// DXR Pass 1・2用(u0..u2 / t0..t1)
		SLOT_HDR_UAV       = 0,  // u0 (DXR PASS 1):    HDRカラー UAV
		SLOT_HITDIST_UAV      = 1,  // u1 (DXR Pass 1):    ヒット距離 UAV
		SLOT_HALFVOLFOG_UAV   = 2,  // u2 (DXR Pass 2):    半解像度フォグ UAV
		SLOT_TLAS_SRV         = 3,  // t0 (DXR):           TLAS SRV
		SLOT_HITDIST_SRV      = 4,  // t1 (DXR Pass 2):    ヒット距離 SRV
		
		// ブルーム・コンポジット用UAV
		SLOT_OUTPUT_UAV       = 5,  // u0 (Composite):     最終LDR出力 UAV
		SLOT_BLOOM_A_UAV      = 6,  // u0 (Extract/BlurV): ブルームA UAV
		SLOT_BLOOM_B_UAV      = 7,  // u0 (BlurH):         ブルームB UAV
		
		// コンポジット用SRV 4枚連続(t0..t3) + ブルーム入力兼用
		SLOT_HDR_SRV          = 8,  // t0 (Composite / Extract): HDRカラー SRV
		SLOT_COMP_HITDIST_SRV = 9,  // t1 (Composite):           ヒット距離 SRV
		SLOT_HALFVOLFOG_SRV   = 10, // t2 (Composite):           半解像度フォグ SRV
		SLOT_BLOOM_A_SRV      = 11, // t3 (Composite) / t0 (BlurH): ブルームA SRV 
		SLOT_BLOOM_B_SRV      = 12, // t0 (BlurV):                  ブルームB SRV

		SLOT_TEX_BEGIN        = 13, // メッシュ用SRVの先頭
		SLOT_PER_MESH         = 3,  // 1メッシュあたり [テクスチャ, 頂点バッファ, インデックスバッファ] の3スロット
	};

	bool CreateOutputBuffer();
	bool CreateDxrDescriptorHeap();
	void UpdateDescriptors(ID3D12GraphicsCommandList4* cmd, UINT currentIndex);


	// ── マテリアルバッファ（グローバル StructuredBuffer 用） ────────────────
	ComPtr<ID3D12Resource> m_materialBuffer[Engine::FRAME_BUFFER_COUNT];
	MaterialParam* m_mappedMaterials[Engine::FRAME_BUFFER_COUNT] = {};

	bool CreateMaterialBuffers();
	void SyncMaterialBuffer(UINT frameIndex);

	// ── レイ本数計測用バッファ（GPU カウンタ） ────────────────────────────
	static constexpr UINT kRayStatCount = 4;
	ComPtr<ID3D12Resource> m_rayCountBuffer;
	ComPtr<ID3D12Resource> m_rayCountZeroUpload;
	ComPtr<ID3D12Resource> m_rayCountReadback[Engine::FRAME_BUFFER_COUNT];
	const uint32_t* m_mappedRayCountReadback[Engine::FRAME_BUFFER_COUNT] = {};
	bool m_rayCountReady[Engine::FRAME_BUFFER_COUNT] = {};

	bool CreateRayCountBuffers();
	void ReadbackRayStats(UINT currentIndex);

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
