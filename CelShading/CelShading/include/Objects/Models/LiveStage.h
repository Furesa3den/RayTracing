#pragma once
#include "Objects/Models/Model.h"

namespace Objects::Models
{
	class LiveStage : public Model
	{
	public:
		LiveStage();

		void LoadMaterial( // DXR用（直接ヒープに書き込む）
			ComPtr<ID3D12DescriptorHeap>& heap,
			UINT incrementSize,
			UINT slotBegin,
			UINT slotStride = 1) override; // メッシュ間のスロット間隔
	};
}
