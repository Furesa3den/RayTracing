#pragma once
#include "Objects/Models/Model.h"

namespace Objects::Models
{
	class LiveStage : public Model
	{
	public:
		LiveStage() : Model(L"assets/models/LiveStage/LiveStage.fbx", false, false)
		{
		}

		void LoadMaterial( // DXR用（直接ヒープに書き込む）
			ComPtr<ID3D12DescriptorHeap>& heap,
			UINT incrementSize,
			UINT slotBegin,
			UINT slotStride = 1) override; // メッシュ間のスロット間隔

		void CreateTLAS(
			D3D12_RAYTRACING_INSTANCE_DESC* instanceDescs,
			UINT meshBase,
			const std::vector<ComPtr<ID3D12Resource>>& blas) override;
	};
}
