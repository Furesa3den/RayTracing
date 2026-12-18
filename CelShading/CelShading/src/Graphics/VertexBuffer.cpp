#include "Graphics/VertexBuffer.h"
#include "Core/Engine.h"
#include "Core/App.h"
#include <d3dx12.h>

VertexBuffer::VertexBuffer(size_t size, size_t stride, const void* pInitData) {
	auto prop = CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_UPLOAD); // ヒーププロパティ
	auto desc = CD3DX12_RESOURCE_DESC::Buffer(size); // リソースの設定

	// リソースを生成
	auto hr = g_Engine->Device()->CreateCommittedResource(
		&prop,
		D3D12_HEAP_FLAG_NONE,
		&desc,
		D3D12_RESOURCE_STATE_GENERIC_READ,
		nullptr,
		IID_PPV_ARGS(m_pBuffer.GetAddressOf())
	);

	if (FAILED(hr)) {
		DebugLog("頂点バッファリソースの生成に失敗\n");
		return;
	}

	// 頂点バッファビューの設定
	m_View.BufferLocation = m_pBuffer->GetGPUVirtualAddress();
	m_View.SizeInBytes = static_cast<UINT>(size);
	m_View.StrideInBytes = static_cast<UINT>(stride);

	// マッピング
	if (pInitData != nullptr) {
		void* ptr = nullptr;
		hr = m_pBuffer->Map(0, nullptr, &ptr);

		if (FAILED(hr)) {
			DebugLog("頂点バッファマッピングに失敗\n");
			return;
		}

		// 頂点データをマッピング先に設定
		memcpy(ptr, pInitData, size);

		// マッピング解除
		m_pBuffer->Unmap(0, nullptr);
	}

	m_IsValid = true;
}

VertexBuffer* VertexBuffer::CreateUAV(size_t size, size_t stride) {
	auto* vb = new VertexBuffer();
	vb->m_IsUploadHeap = false;

	auto prop = CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_DEFAULT);
	auto desc = CD3DX12_RESOURCE_DESC::Buffer(size, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);

	// 初期状態はBLAS/ClosestHitが参照する
	auto hr = g_Engine->Device()->CreateCommittedResource(
		&prop,
		D3D12_HEAP_FLAG_NONE,
		&desc,
		D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
		nullptr,
		IID_PPV_ARGS(vb->m_pBuffer.GetAddressOf())
	);

	if (FAILED(hr)) {
		DebugLog("UAV頂点バッファリソースの生成に失敗\n");
		return vb;
	}

	vb->m_View.BufferLocation = vb->m_pBuffer->GetGPUVirtualAddress();
	vb->m_View.SizeInBytes = static_cast<UINT>(size);
	vb->m_View.StrideInBytes = static_cast<UINT>(stride);
	vb->m_IsValid = true;
	return vb;
}

void VertexBuffer::Update(const void* data, size_t size){
	if (!m_IsUploadHeap || !m_pBuffer) return; // DEFAULTヒープへの誤Mapを防止

	void* pMapped = nullptr;
	if (SUCCEEDED(m_pBuffer->Map(0, nullptr, &pMapped))){
		memcpy(pMapped, data, size);
		m_pBuffer->Unmap(0, nullptr);
	}
}

D3D12_VERTEX_BUFFER_VIEW VertexBuffer::View() const { return m_View; }

bool VertexBuffer::IsValid() { return m_IsValid; }

ID3D12Resource* VertexBuffer::GetResource() const { return m_pBuffer.Get(); }