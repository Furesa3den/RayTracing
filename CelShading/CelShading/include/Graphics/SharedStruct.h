#pragma once
#include <d3dx12.h>
#include <DirectXMath.h>
#include "Objects/Models/Skeleton.h"

struct EmbeddedTexture {
	std::string Key; // "*0"などの識別子(同一テクスチャの重複ロード防止用)
	std::vector<uint8_t> Data; // 圧縮済みバイト列(PNG/JPEG)
	uint32_t Width = 0; // 非圧縮時のみ使用(圧縮時は0)
	uint32_t Height = 0;
};

struct Mesh {
	std::string Name; // メッシュ名
	std::string MaterialName; // マテリアル名
	std::vector<Vertex> Vertices;
	std::vector<uint32_t> Indices;
	std::wstring DiffuseMap; // 外部ファイルパス(FBX等)
	EmbeddedTexture EmbeddedDiffuse; // 埋め込みテクスチャ(VRM/GLB用)
	std::vector<VertexSkinData> SkinData;
};

struct Vertex {
public:
	DirectX::XMFLOAT3 Position; // 位置座標
	DirectX::XMFLOAT3 Normal; // 法線
	DirectX::XMFLOAT2 UV; // uv座標
	DirectX::XMFLOAT3 Tangent; // 接空間
	DirectX::XMFLOAT4 Color; // 頂点色

	static const D3D12_INPUT_LAYOUT_DESC InputLayout;

private:
	static const int InputElementCount = 5;
	static const D3D12_INPUT_ELEMENT_DESC InputElements[InputElementCount];
};

struct alignas(256) Transform {
	DirectX::XMMATRIX World; // ワールド行列
	DirectX::XMMATRIX View; // ビュー行列
	DirectX::XMMATRIX Proj; // 投影行列
};

struct Mesh {
	std::vector<Vertex> Vertices; // 頂点データの配列
	std::vector<uint32_t> Indices; // インデックスの配列
	std::wstring DiffuseMap; // テクスチャのファイルパス
	std::vector<VertexSkinData> SkinData; // 頂点ごとのボーン番号・ウェイト
};