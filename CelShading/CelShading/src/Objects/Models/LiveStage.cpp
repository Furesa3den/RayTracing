#include "Objects/Models/LiveStage.h"

#include "Core/Engine.h"
#include "Objects/Models/Model.h"
#include "Graphics/Texture2D.h"

namespace Objects::Models
{
	void LiveStage::LoadMaterial(
		ComPtr<ID3D12DescriptorHeap>& heap,
		UINT incrementSize,
		UINT slotBegin,
		UINT slotStride)
	{
		auto device = g_Engine->Device();

		std::wstring texPath[] = {
			L"assets/models/LiveStage/Texture/Tex_LiveStage_A_Main.jpg",
			L"assets/models/empty.png",
			L"assets/models/LiveStage/Texture/",
			L"assets/models/LiveStage/Texture/",
			L"assets/models/LiveStage/Texture/",
			L"assets/models/LiveStage/Texture/",
			L"assets/models/LiveStage/Texture/",
			L"assets/models/LiveStage/Texture/",
			L"assets/models/LiveStage/Texture/",
			L"assets/models/LiveStage/Texture/",
		};

		for (size_t i = 0; i < m_meshes.size(); i++) {
			auto mainTex = Texture2D::Get(texPath[i]);

			D3D12_CPU_DESCRIPTOR_HANDLE cpuHandle = heap->GetCPUDescriptorHandleForHeapStart();
			cpuHandle.ptr += (slotBegin + i * slotStride) * incrementSize;

			auto srvDesc = mainTex->ViewDesc();
			device->CreateShaderResourceView(mainTex->Resource(), &srvDesc, cpuHandle);
		}
	}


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
