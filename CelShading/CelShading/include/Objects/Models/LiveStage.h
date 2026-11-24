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

		void CreateTLAS(
			D3D12_RAYTRACING_INSTANCE_DESC* instanceDescs,
			UINT meshBase,
			const std::vector<ComPtr<ID3D12Resource>>& blas) override;
	};
}
