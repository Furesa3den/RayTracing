#include "Objects/Models/LiveStage.h"

namespace Objects::Models
{
	void LiveStage::CreateTLAS(
		D3D12_RAYTRACING_INSTANCE_DESC* instanceDescs,
		UINT meshBase,
		const std::vector<ComPtr<ID3D12Resource>>& blas)
	{
		for (UINT i = 0; i < static_cast<UINT>(m_meshes.size()); i++)
		{
			const UINT g = meshBase + i; // 通し番号
			auto& inst = instanceDescs[g];
			memset(&inst, 0, sizeof(inst));
			// 単位行列 + X 方向の平行移動（行優先 3x4）
			for (int i = 0; i < 3; i++)
			{
				for (int k = 0; k < 4; k++)
				{
					inst.Transform[i][k] = m_transform[i][k];
				}
			}
			inst.InstanceID = i; // モデル内メッシュ番号（デバッグ色を両モデルで揃える）
			inst.InstanceMask = 0xFF;
			inst.InstanceContributionToHitGroupIndex = g; // ヒットグループレコードは通し番号で参照
			inst.Flags = D3D12_RAYTRACING_INSTANCE_FLAG_NONE;
			inst.AccelerationStructure = blas[g]->GetGPUVirtualAddress();
		}
	}
}
