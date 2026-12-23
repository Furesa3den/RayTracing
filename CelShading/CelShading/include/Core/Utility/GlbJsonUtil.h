#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <nlohmann/json.hpp>

#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

namespace GlbJson 
{
	// ファイルをバイナリとして丸ごと読み込む
	bool ReadFileBytes(const std::wstring& path, std::vector<uint8_t>& out);

	// glbのチャンクを取り出してパースする
	bool ParseGlbJson(const std::vector<uint8_t>& bytes, nlohmann::json& out);

	// キーを順にたどる。途中でキーがない・オブジェクトでない場合はnullptr
	const nlohmann::json* FindPath(const nlohmann::json& root, std::initializer_list<const char*> keys);

	// オブジェクトから整数ノード番号を取り出す(無効時は-1)
	int NodeIndexOf(const nlohmann::json& info, const char* key = "node");

	// glTFのnodes[nodeIndex].nameを取得する
	std::string NodeName(const nlohmann::json& gltf, int nodeIndex);
}