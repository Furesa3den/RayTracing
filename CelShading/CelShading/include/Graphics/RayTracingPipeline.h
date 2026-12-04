#pragma once

#include "Core/ComPtr.h"
#include "Material.h"
#include <d3d12.h>
#include <vector>


struct HitGroupRecordInput
{
	ShaderType shaderType = ShaderType::Default;
	D3D12_GPU_DESCRIPTOR_HANDLE srvTableHandle = {};
	MaterialParam material = {};
};

// ─────────────────────────────────────────────────────────────────────────────
//  DXR パイプライン管理クラス
//  ルートシグネチャ・StateObject・シェーダーテーブル（SBT）の生成と保持を担当する
// ─────────────────────────────────────────────────────────────────────────────
class RayTracingPipeline
{
public:
	// グローバル/ローカルルートシグネチャとStateObjectを生成する
	bool Init();

	// メッシュごとの入力からRayGen/Miss/HitGroupの各シェーダーテーブルを構築する
	bool BuildShaderTable(const std::vector<HitGroupRecordInput>& records);

	// 描画用のディスクリプタ生成
	D3D12_DISPATCH_RAYS_DESC MakeDispatchRaysDesc(UINT width, UINT height) const;

	bool IsValid() const;

	// Getter関数
	ID3D12RootSignature* GetGlobalRootSignature() const;
	ID3D12StateObject* GetStateObject() const;

private:
	bool CreateRootSignature();
	bool CreateStateObject();

	static ComPtr<ID3D12Resource> CreateUploadBuffer(UINT64 size);

private:
	// ルートシグネチャ / パイプライン
	ComPtr<ID3D12RootSignature> m_globalRootSignature;
	ComPtr<ID3D12RootSignature> m_localRootSignature;
	ComPtr<ID3D12StateObject> m_rtStateObject;
	ComPtr<ID3D12StateObjectProperties> m_rtStateObjectProps;

	// シェーダーテーブル(SBT)
	ComPtr<ID3D12Resource> m_rayGenTable;
	UINT64 m_rayGenRecordSize = 0;

	ComPtr<ID3D12Resource> m_missTable;
	UINT64 m_missRecordSize = 0;
	UINT64 m_missTableSize = 0;

	ComPtr<ID3D12Resource> m_hitGroupTable;
	UINT64 m_hitGroupRecordSize = 0;
	UINT64 m_hitGroupCount = 0;

};
