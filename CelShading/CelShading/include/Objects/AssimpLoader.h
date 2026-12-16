#pragma once
#define NOMINMAX
#include <d3d12.h>
#include <DirectXMath.h>
#include <string>
#include <vector>
#include "Models/Animation.h"

struct Mesh;
struct Vertex;
struct Skeleton;

struct aiMesh;
struct aiScene;
struct aiMaterial;
struct aiNode;

struct ImportSettings { // インポートするときのパラメータ
	const wchar_t* filename = nullptr; // ファイルパス
	std::vector<Mesh>& meshes; // 出力先のメッシュ配列
	bool inverseU = false; // U座標を反転
	bool inverseV = false; // V座標を反転
	Skeleton* skeleton = nullptr; // nullptr以外を渡すとボーンを読み込む
};

class AssimpLoader {
public:
	bool Load(ImportSettings setting); // モデルをロード
	bool LoadAnimation(const std::wstring& filePath, AnimationClip& outClip);

private:
	void LoadMesh(Mesh& dst, const aiMesh* src, bool inverseU, bool inverseV, Skeleton* skeleton);
	
	void LoadBones(Mesh& dst, const aiMesh* src, Skeleton& skeleton);
	void LoadNodeHierarchy(const aiNode* node, int parentIndex, Skeleton& skeleton);

	void LoadTexture(const wchar_t* filename, Mesh& dst, const aiScene* scene, const aiMaterial* src);
};