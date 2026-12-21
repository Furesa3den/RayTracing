#pragma once
#include "Core/ComPtr.h"
#include "Graphics/SharedStruct.h"
#include "Graphics/VertexBuffer.h"
#include "Graphics/IndexBuffer.h"
#include "Graphics/DescriptorHeap.h"
#include "Objects/Object.h"
#include <d3d12.h>
#include <DirectXMath.h>
#include <memory>
#include <string>
#include <vector>

#include "Animation.h"
#include "Graphics/Material.h"

namespace Objects
{
	// メッシュごとのテクスチャ(またはマテリアル名)・マテリアル・シェーダー種別の設定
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

	// FBX / VRM モデル共通の基底クラス
	// メッシュ読み込み・頂点/インデックスバッファ・GPUスキニング・アニメーション再生を担当する
	class ModelBase : public Object
	{
	public:
		ModelBase(const wchar_t* filePath, bool inverseU, bool inverseV, bool loadBones = false);
		virtual ~ModelBase();

		// DXR用（直接ヒープに書き込む）
		// 埋め込みテクスチャ → 外部テクスチャ(.tga) → 白テクスチャ の順に使う
		virtual void LoadMaterial(
			ComPtr<ID3D12DescriptorHeap>& heap,
			UINT incrementSize,
			UINT slotBegin,
			UINT slotStride = 1); // メッシュ間のスロット間隔

		// このモデルの全メッシュ分のインスタンスデスクを書き込む
		//   instanceDescs : シーン全体のインスタンス配列の先頭
		//   meshBase      : このモデルの先頭メッシュの通し番号
		//   blas          : シーン全体の BLAS 配列（通し番号で参照）
		virtual void CreateTLAS(
			D3D12_RAYTRACING_INSTANCE_DESC* instanceDescs,
			UINT meshBase,
			const std::vector<ComPtr<ID3D12Resource>>& blas);

		// ボーン行列を計算して指定フレームのGPUバッファへ書き込む
		void UpdateBoneMatrices(UINT frameIndex);

		// GPUスキニングのComputeコマンドを記録する
		void DispatchSkinning(
			ID3D12GraphicsCommandList* cmd,
			ID3D12RootSignature* rootSig,
			ID3D12PipelineState* pso,
			UINT frameIndex);

		bool LoadAnimation(const wchar_t* filePath);
		bool UpdateAnimation(float deltaTime, UINT frameIndex);

	public: // アニメーション管理
		void SetAnimPaused(bool paused);
		bool IsAnimPaused() const;

		void SetAnimLoop(bool loop);
		bool IsAnimLoop() const;

		void SetAnimSpeed(float speed);
		float GetAnimSpeed() const;

		float GetAnimTimeSec() const;
		float GetAnimDurationSec() const;
		void SetAnimTimeSec(float timeSec);
		void ResetAnimation();

	public: // ゲッター・判定
		std::vector<Mesh>& GetMeshes();
		std::vector<VertexBuffer*>& GetVertexBuffers();
		std::vector<IndexBuffer*>& GetIndexBuffers();
		std::vector<DescriptorHandle*>& GetMaterialHandles();
		std::vector<MaterialParam>& GetMaterialParams();
		std::vector<ShaderType>& GetShaderTypes();
		const Skeleton& GetSkeleton() const;
		const std::string& GetAnimationName() const;

		bool HasSkeleton() const;
		bool HasAnimation() const;

	protected:
		// アニメーションファイルからクリップを読み込む。既定は Assimp(FBX など)
		// モデル固有の形式(VRMA など)に対応する場合は派生クラスで上書きする
		virtual bool LoadAnimationClip(const wchar_t* filePath, AnimationClip& outClip);

		bool CreateVertexBuffer();
		bool CreateIndexBuffer();
		bool CreateGpuSkinningBuffers();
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
		std::vector<ComPtr<ID3D12Resource>> m_bindVertexBuffers; // メッシュごとのバインドポーズ頂点
		std::vector<ComPtr<ID3D12Resource>> m_skinDataBuffers; // メッシュごとのボーンindex/weight
		std::vector<ComPtr<ID3D12Resource>> m_boneMatrixBuffers; // フレーム数分のボーン行列Uploadバッファ
		std::vector<DirectX::XMFLOAT4X4*> m_mappedBoneMatrices;
		AnimationClip m_animation;
		float m_animTime = 0.0f;
		bool m_hasAnim = false;
		bool m_loopAnim = true;

	protected: // アニメーション制御
		float m_animSpeed = 1.0f;
		bool m_animPaused = false;
		bool m_animPoseDirty = false;
	};
}
