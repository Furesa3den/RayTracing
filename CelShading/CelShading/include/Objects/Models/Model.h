#pragma once
#include "Core/ComPtr.h"
#include "Graphics/SharedStruct.h"
#include "Graphics/VertexBuffer.h"
#include "Graphics/IndexBuffer.h"
#include "Graphics/DescriptorHeap.h"
#include "Objects/Object.h"
#include <d3d12.h>
#include <vector>

#include "Animation.h"
#include "Graphics/Material.h"

namespace Objects
{
	struct MeshConfig
	{
		const wchar_t* texPath;
		MaterialParam material;
		ShaderType shaderType = ShaderType::Default;
	};

	constexpr MaterialParam kMatEmisive = {
		.emissive = {1.0f, 1.0f, 1.0f},
		.roughness = 0.0f,
		.metallic = 0.0f,
		.specularScale = 0.0f,
		.sheen = 0.0f,
		.wrap = 0.0f,
		.sheenColor = {0.0f, 0.0f, 0.0f},
		.fabricFreq = 0.0f
	};

	class Model : public Object
	{
	public:
		Model(const wchar_t* filePath, bool inverseU, bool inverseV, bool loadBones = false);
		virtual void LoadMaterial(DescriptorHeap* descriptorHeap); // ラスタライズ用（既存DescriptorHeap）
		virtual void LoadMaterial( // DXR用（直接ヒープに書き込む）
			ComPtr<ID3D12DescriptorHeap>& heap,
			UINT incrementSize,
			UINT slotBegin,
			UINT slotStride = 1); // メッシュ間のスロット間隔

		virtual ~Model();

		// このモデルの全メッシュ分のインスタンスデスクを書き込む
		//   instanceDescs : シーン全体のインスタンス配列の先頭
		//   meshBase      : このモデルの先頭メッシュの通し番号
		//   blas          : シーン全体の BLAS 配列（通し番号で参照）
		//   offsetX       : X 方向の平行移動量
		virtual void CreateTLAS(
			D3D12_RAYTRACING_INSTANCE_DESC* instanceDescs,
			UINT meshBase,
			const std::vector<ComPtr<ID3D12Resource>>& blas);

		// ボーン行列の計算→頂点変形→VB更新
		void UpdateSkinning();

		bool LoadAnimation(const wchar_t* filePath);
		bool UpdateAnimation(float deltaTime);

		std::vector<Mesh>& GetMeshes();
		std::vector<VertexBuffer*>& GetVertexBuffers();
		std::vector<IndexBuffer*>& GetIndexBuffers();
		std::vector<DescriptorHandle*>& GetMaterialHandles();
		std::vector<MaterialParam>& GetMaterialParams();
		std::vector<ShaderType>& GetShaderTypes();
		const Skeleton& GetSkeleton() const;

		bool HasSkeleton() const;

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
		std::vector<std::unique_ptr<Texture2D>> m_textures;
		std::vector<MaterialParam> m_materialParams;
		std::vector<ShaderType> m_shaderTypes;
		Skeleton m_skeleton;
		std::vector<DirectX::XMFLOAT4X4> m_boneMatrices; // 計算済みのボーン行列
		std::vector<std::vector<Vertex>> m_skinnedVertices; // 変形後頂点の作業バッファ
		AnimationClip m_animation;
		float m_animTime = 0.0f;
		bool m_hasAnim = false;
		bool m_loopAnim = true;
	};
}
