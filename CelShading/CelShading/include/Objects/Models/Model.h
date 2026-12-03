#pragma once
#include "Core/ComPtr.h"
#include "Graphics/SharedStruct.h"
#include "Graphics/VertexBuffer.h"
#include "Graphics/IndexBuffer.h"
#include "Graphics/DescriptorHeap.h"
#include "Objects/Object.h"
#include <d3d12.h>
#include <vector>

#include "Graphics/Material.h"


namespace Objects {
	struct MeshConfig
	{
		const wchar_t* texPath;
		MaterialParam material;
	};

	class Model : public Object
	{
	public:
		Model(const wchar_t* filePath, bool inverseU, bool inverseV);
		virtual void LoadMaterial(DescriptorHeap* descriptorHeap); // ラスタライズ用（既存DescriptorHeap）
		virtual void LoadMaterial( // DXR用（直接ヒープに書き込む）
			ComPtr<ID3D12DescriptorHeap>& heap,
			UINT incrementSize,
			UINT slotBegin,
			UINT slotStride = 1); // メッシュ間のスロット間隔

		// このモデルの全メッシュ分のインスタンスデスクを書き込む
		//   instanceDescs : シーン全体のインスタンス配列の先頭
		//   meshBase      : このモデルの先頭メッシュの通し番号
		//   blas          : シーン全体の BLAS 配列（通し番号で参照）
		//   offsetX       : X 方向の平行移動量
		virtual void CreateTLAS(
			D3D12_RAYTRACING_INSTANCE_DESC* instanceDescs,
			UINT meshBase,
			const std::vector<ComPtr<ID3D12Resource>>& blas);

		std::vector<Mesh>& GetMeshes();
		std::vector<VertexBuffer*>& GetVertexBuffers();
		std::vector<IndexBuffer*>& GetIndexBuffers();
		std::vector<DescriptorHandle*>& GetMaterialHandles();
		std::vector<MaterialParam>& GetMaterialParams();

	protected:
		bool CreateVertexBuffer();
		bool CreateIndexBuffer();
		std::wstring ReplaceExtension(const std::wstring& origin, const char* ext);

	protected:
		const wchar_t* modelFile;
		std::vector<Mesh> m_meshes;
		std::vector<VertexBuffer*> m_vertexBuffers;
		std::vector<IndexBuffer*> m_indexBuffers;
		std::vector<DescriptorHandle*> m_materialHandles;
		std::vector<MaterialParam> m_materialParams;
	};
}
