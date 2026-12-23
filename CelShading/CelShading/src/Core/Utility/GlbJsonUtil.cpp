#include "Core/Utility/GlbJsonUtil.h"

#include <cstring>
#include <fstream>

namespace GlbJson
{
	using json = nlohmann::json;

	bool ReadFileBytes(const std::wstring& path, std::vector<uint8_t>& out) {
		std::ifstream ifs(path, std::ios::binary | std::ios::ate);
		if (!ifs)return false;
		out.resize(static_cast<size_t>(ifs.tellg()));
		ifs.seekg(0, std::ios::beg);
		ifs.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
		return static_cast<bool>(ifs);
	}

	bool ParseGlbJson(const std::vector<uint8_t>& bytes, nlohmann::json& out) {
		constexpr uint32_t kMagicGlTF = 0x46546C67; // "glTF"
		constexpr uint32_t kChunkJSON = 0x4E4F534A; // "JSON"
		if (bytes.size() < 20) return false;

		uint32_t magic = 0, chunkLength = 0, chunkType = 0;
		std::memcpy(&magic, bytes.data() + 0, 4);
		std::memcpy(&chunkLength, bytes.data() + 12, 4);
		std::memcpy(&chunkType, bytes.data() + 16, 4);
		if (magic != kMagicGlTF || chunkType != kChunkJSON) return false;
		if (static_cast<size_t>(chunkLength) > bytes.size() - 20) return false;

		const auto* begin = bytes.data() + 20;
		out = json::parse(begin, begin + chunkLength, nullptr, false);
		return !out.is_discarded();
	}

	const nlohmann::json* FindPath(const nlohmann::json& root, std::initializer_list<const char*> keys) {
		const json* cur = &root;
		for (const char* key : keys) {
			if (!cur->is_object()) return nullptr;
			auto it = cur->find(key);
			if (it == cur->end()) return nullptr;
			cur = &(*it);
		}
		return cur;
	}

	int NodeIndexOf(const nlohmann::json& info, const char* key) {
		if (!info.is_object()) return -1;
		auto it = info.find(key);
		return (it != info.end() && it->is_number_integer()) ? it->get<int>() : -1;
	}

	std::string NodeName(const nlohmann::json& gltf, int nodeIndex) {
		const json* nodes = FindPath(gltf, { "nodes" });
		if (!nodes || !nodes->is_array()) return {};
		if (nodeIndex < 0 || static_cast<size_t>(nodeIndex) >= nodes->size()) return {};
		const json& node = (*nodes)[static_cast<size_t>(nodeIndex)];
		if (!node.is_object()) return {};
		auto it = node.find("name");
		return (it != node.end() && it->is_string()) ? it->get<std::string>() : std::string();
	}
}