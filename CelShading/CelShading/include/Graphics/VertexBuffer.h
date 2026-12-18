#pragma once
#include <d3d12.h>
#include "Core/ComPtr.h"

class VertexBuffer {
public:
	VertexBuffer(size_t size, size_t stride, const void* pInitData); // コンストラクタでバッファを生成
	static VertexBuffer* CreateUAV(size_t size, size_t stride); // GPUスキニング出力用
	
	void Update(const void* data, size_t size);
	D3D12_VERTEX_BUFFER_VIEW View() const; // 頂点バッファビューを取得
	bool IsValid(); // バッファの生成に成功したか
	ID3D12Resource* GetResource() const; // バッファのリソースを取得（DXR用）

private:
	VertexBuffer() = default; // CreateUAV用

	bool m_IsValid = false; // バッファの生成に成功したか
	bool m_IsUploadHeap = true;
	ComPtr<ID3D12Resource> m_pBuffer = nullptr; // バッファ
	D3D12_VERTEX_BUFFER_VIEW m_View = {}; // 頂点バッファビュー

	VertexBuffer(const VertexBuffer&) = delete;
	void operator = (const VertexBuffer&) = delete;
};