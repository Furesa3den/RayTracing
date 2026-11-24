#pragma once
#include "Objects/Models/Model.h"

namespace Objects::Models
{
	class Alicia : public Model
	{
	public:
		Alicia() : Model(L"assets/models/Alicia/Alicia_solid_Unity.FBX", false, true)
		{
		}

		void CreateTLAS(
			D3D12_RAYTRACING_INSTANCE_DESC* instanceDescs,
			UINT meshBase,
			const std::vector<ComPtr<ID3D12Resource>>& blas) override;

	};
}
