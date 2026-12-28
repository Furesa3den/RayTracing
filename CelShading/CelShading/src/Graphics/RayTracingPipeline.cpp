#include "Graphics/RayTracingPipeline.h"

#include "Core/Engine.h"
#include "Core/App.h"
#include "Graphics/RayTracingShaders.h"
#include <d3dx12.h>
#include <cstdio>
#include <cstring>

namespace
{
	// ─────────────────────────────────────────────────────────────────────────────
	//  定数
	// ─────────────────────────────────────────────────────────────────────────────
	// シェーダーテーブル: 各レコードは ShaderIdentifier(32 byte) を
	// D3D12_RAYTRACING_SHADER_TABLE_BYTE_ALIGNMENT(64 byte) にアライン
	constexpr UINT kShaderIdentifierSize = D3D12_SHADER_IDENTIFIER_SIZE_IN_BYTES;
	constexpr UINT kShaderRecordAlign = D3D12_RAYTRACING_SHADER_TABLE_BYTE_ALIGNMENT;

	constexpr UINT64 AlignUp(UINT64 val, UINT64 align)
	{
		return (val + align - 1) & ~(align - 1);
	}

	// .cso ファイルをバイナリで読み込むヘルパー
	bool LoadCsoFile(const wchar_t* path, std::vector<uint8_t>& outBytes)
	{
		FILE* fp = nullptr;
		if (_wfopen_s(&fp, path, L"rb") != 0 || !fp) return false;

		fseek(fp, 0, SEEK_END);
		long size = ftell(fp);
		fseek(fp, 0, SEEK_SET);
		outBytes.resize(static_cast<size_t>(size));
		fread(outBytes.data(), 1, static_cast<size_t>(size), fp);
		fclose(fp);
		return true;
	};
}

bool RayTracingPipeline::Init()
{
	if (!CreateRootSignature()) return false;
	if (!CreateStateObject()) return false;
	if (!CreateReflectionBlurPipeline()) return false;
	if (!CreateBloomPipeline()) return false;
	if (!CreateCompositePipeline()) return false;
	if (!CreateSkinningPipeline()) return false;

	return true;
}

// ─────────────────────────────────────────────────────────────────────────────
//  グローバル / ローカルルートシグネチャ
// ─────────────────────────────────────────────────────────────────────────────
bool RayTracingPipeline::CreateRootSignature()
{
	// ── グローバルルートシグネチャ ─────────────────────────────────────────
	//   0: DescriptorTable → UAV (u0..u4) 出力 / ヒット距離 / 低解像度フォグ
	//   1: DescriptorTable → SRV (t0..t1) TLAS / ヒット距離SRV
	//   2: Root CBV (b0)					カメラ / ライト定数
	//   3: ShaderTuningCB (b1)             シェーダー変数
	//   4: Root SRV (t2)                   マテリアル配列(StructuredBuffer)
	//   5: DescripterTable → SRV (t3)     2カメ表示用テクスチャ(Ping-Pong)
	//   6: Root UAV (u5)                   レイ本数カウンタ
	{
		CD3DX12_ROOT_PARAMETER params[7] = {};

		CD3DX12_DESCRIPTOR_RANGE uavRange(D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 5, 0);
		params[0].InitAsDescriptorTable(1, &uavRange);

		CD3DX12_DESCRIPTOR_RANGE srvRange(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 0);
		params[1].InitAsDescriptorTable(1, &srvRange);

		params[2].InitAsConstantBufferView(0, 0, D3D12_SHADER_VISIBILITY_ALL);
		params[3].InitAsConstantBufferView(1, 0, D3D12_SHADER_VISIBILITY_ALL);
		params[4].InitAsShaderResourceView(2, 0);
		
		CD3DX12_DESCRIPTOR_RANGE subCamSrvRange(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 3);
		params[5].InitAsDescriptorTable(1, &subCamSrvRange);

		params[6].InitAsUnorderedAccessView(5, 0);

		D3D12_ROOT_SIGNATURE_DESC desc = {};
		desc.NumParameters = _countof(params);
		desc.pParameters = params;
		desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;

		ComPtr<ID3DBlob> sigBlob, errBlob;
		HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1_0,
		                                         sigBlob.GetAddressOf(), errBlob.GetAddressOf());
		if (FAILED(hr))
		{
			DebugLog("グローバルルートシグネチャのシリアライズに失敗\n");
			return false;
		}

		hr = g_Engine->Device()->CreateRootSignature(
			0, sigBlob->GetBufferPointer(), sigBlob->GetBufferSize(),
			IID_PPV_ARGS(m_globalRootSignature.GetAddressOf()));
		if (FAILED(hr))
		{
			DebugLog("グローバルルートシグネチャの生成に失敗\n");
			return false;
		}
	}

	// ── ローカルルートシグネチャ（HitGroup 専用） ──────────────────────────
	//   0: DescriptorTable → SRV (t1:テクスチャ, t2:VB, t3:IB / space1)
	//   1: RootConstants   → CBV (b0:MaterialParam / space1)
	{
		// t1(テクスチャ), t2(頂点バッファ), t3(インデックスバッファ) を space1 に
		// 連続した3ディスクリプタとして1つのテーブルで渡す
		CD3DX12_DESCRIPTOR_RANGE texRange(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 3, 1, 1);
		CD3DX12_ROOT_PARAMETER localParams[2] = {};
		localParams[0].InitAsDescriptorTable(1, &texRange);
		localParams[1].InitAsConstants(1, 0, 1);

		// スタティックサンプラー (s0, space1)
		D3D12_STATIC_SAMPLER_DESC samplerDesc = {};
		samplerDesc.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
		samplerDesc.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
		samplerDesc.AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
		samplerDesc.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
		samplerDesc.MinLOD = 0.0f;
		samplerDesc.MaxLOD = D3D12_FLOAT32_MAX; // 0のままだとミップ0に固定される。ray cone で求めた LOD を使うために必要
		samplerDesc.ShaderRegister = 0;
		samplerDesc.RegisterSpace = 1; // space1
		samplerDesc.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

		D3D12_ROOT_SIGNATURE_DESC localDesc = {};
		localDesc.NumParameters = _countof(localParams);
		localDesc.pParameters = localParams;
		localDesc.NumStaticSamplers = 1;
		localDesc.pStaticSamplers = &samplerDesc;
		localDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_LOCAL_ROOT_SIGNATURE;

		ComPtr<ID3DBlob> sigBlob, errBlob;
		HRESULT hr = D3D12SerializeRootSignature(&localDesc, D3D_ROOT_SIGNATURE_VERSION_1_0,
		                                         sigBlob.GetAddressOf(), errBlob.GetAddressOf());
		if (FAILED(hr))
		{
			DebugLog("ローカルルートシグネチャのシリアライズに失敗\n");
			return false;
		}

		hr = g_Engine->Device()->CreateRootSignature(
			0, sigBlob->GetBufferPointer(), sigBlob->GetBufferSize(),
			IID_PPV_ARGS(m_localRootSignature.GetAddressOf()));
		if (FAILED(hr))
		{
			DebugLog("ローカルルートシグネチャの生成に失敗\n");
			return false;
		}
	}

	return true;
}

// ─────────────────────────────────────────────────────────────────────────────
//  DXR パイプライン（StateObject）
// ─────────────────────────────────────────────────────────────────────────────
bool RayTracingPipeline::CreateStateObject()
{
	std::vector<uint8_t> rayGenBytes, missBytes, chitBytes;
	if (!LoadCsoFile(RTShaders::kRayGenCso, rayGenBytes))
	{
		DebugLog("RayGen.cso の読み込みに失敗\n");
		return false;
	}
	if (!LoadCsoFile(RTShaders::kMissCso, missBytes))
	{
		DebugLog("Miss.cso の読み込みに失敗\n");
		return false;
	}
	if (!LoadCsoFile(RTShaders::kClosestHitCso, chitBytes))
	{
		DebugLog("ClosestHit.cso の読み込みに失敗\n");
		return false;
	}

	constexpr size_t kHitGroupCount = RTShaders::kHitGroups.size();

	std::vector<D3D12_STATE_SUBOBJECT> subObjects;
	subObjects.reserve(kHitGroupCount + 16);

	// ── DXIL ライブラリ ────────────────────────────
	D3D12_EXPORT_DESC rgExports[] = {
		{RTShaders::kRayGenName, nullptr, D3D12_EXPORT_FLAG_NONE},
		{RTShaders::kRayGenVolFogName, nullptr, D3D12_EXPORT_FLAG_NONE},
		{RTShaders::kRayGenSubCamName, nullptr, D3D12_EXPORT_FLAG_NONE},
	};
	D3D12_EXPORT_DESC msExports[] = {
		{RTShaders::kMissName, nullptr, D3D12_EXPORT_FLAG_NONE},
		{RTShaders::kShadowMissName, nullptr, D3D12_EXPORT_FLAG_NONE},
	};

	std::array<D3D12_EXPORT_DESC, kHitGroupCount> chExports = {};
	for (size_t i = 0; i < kHitGroupCount; ++i)
	{
		chExports[i] = {
			RTShaders::kHitGroups[i].closestHitName,
			nullptr,
			D3D12_EXPORT_FLAG_NONE
		};
	}

	D3D12_DXIL_LIBRARY_DESC rgLib = {};
	rgLib.DXILLibrary = {rayGenBytes.data(), rayGenBytes.size()};
	rgLib.NumExports = _countof(rgExports);
	rgLib.pExports = rgExports;

	D3D12_DXIL_LIBRARY_DESC msLib = {};
	msLib.DXILLibrary = {missBytes.data(), missBytes.size()};
	msLib.NumExports = _countof(msExports);
	msLib.pExports = msExports;

	D3D12_DXIL_LIBRARY_DESC chLib = {};
	chLib.DXILLibrary = {chitBytes.data(), chitBytes.size()};
	chLib.NumExports = static_cast<UINT>(chExports.size());
	chLib.pExports = chExports.data();

	subObjects.push_back({D3D12_STATE_SUBOBJECT_TYPE_DXIL_LIBRARY, &rgLib});
	subObjects.push_back({D3D12_STATE_SUBOBJECT_TYPE_DXIL_LIBRARY, &msLib});
	subObjects.push_back({D3D12_STATE_SUBOBJECT_TYPE_DXIL_LIBRARY, &chLib});

	// ── ヒットグループ（ClosestHit をまとめる） ────────────────────────────
	std::array<D3D12_HIT_GROUP_DESC, kHitGroupCount> hitGroupDescs = {};
	std::array<const wchar_t*, kHitGroupCount> hitGroupExports = {};

	for (size_t i = 0; i < kHitGroupCount; ++i)
	{
		const auto& entry = RTShaders::kHitGroups[i];

		hitGroupDescs[i].HitGroupExport = entry.hitGroupName;
		hitGroupDescs[i].Type = D3D12_HIT_GROUP_TYPE_TRIANGLES;
		hitGroupDescs[i].ClosestHitShaderImport = entry.closestHitName;
		subObjects.push_back({D3D12_STATE_SUBOBJECT_TYPE_HIT_GROUP, &hitGroupDescs[i]});

		hitGroupExports[i] = entry.hitGroupName;
	}

	// ── シェーダーコンフィグ（ペイロード・バリセントリクスのサイズ） ────────
	D3D12_RAYTRACING_SHADER_CONFIG shaderConfig = {};
	shaderConfig.MaxPayloadSizeInBytes = // ペイロード
		sizeof(float) * 4    // Color
		+ sizeof(uint32_t)   // Depth
		+ sizeof(float)      // HitDistance
		+ sizeof(float) * 4  // ReflectionColor, ReflectionDistance
		+ sizeof(float) * 4; // SurfaceNormal, SurfaceRoughness
	shaderConfig.MaxAttributeSizeInBytes = 2 * sizeof(float);
	subObjects.push_back({D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_SHADER_CONFIG, &shaderConfig});

	// ── パイプラインコンフィグ（最大再帰深度） ─────────────────────────────
	D3D12_RAYTRACING_PIPELINE_CONFIG pipelineConfig = {};
	pipelineConfig.MaxTraceRecursionDepth = 2; // 最大再帰回数
	subObjects.push_back({D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_PIPELINE_CONFIG, &pipelineConfig});

	// ── グローバルルートシグネチャ ─────────────────────────────────────────
	D3D12_GLOBAL_ROOT_SIGNATURE globalRS = {m_globalRootSignature.Get()};
	subObjects.push_back({D3D12_STATE_SUBOBJECT_TYPE_GLOBAL_ROOT_SIGNATURE, &globalRS});

	// ── ローカルルートシグネチャ（ClosestHit に関連付け） ───────────────────
	D3D12_LOCAL_ROOT_SIGNATURE localRS = {m_localRootSignature.Get()};
	subObjects.push_back({D3D12_STATE_SUBOBJECT_TYPE_LOCAL_ROOT_SIGNATURE, &localRS});

	// ローカルルートシグネチャを HitGroup に関連付ける
	D3D12_SUBOBJECT_TO_EXPORTS_ASSOCIATION localAssoc = {};
	localAssoc.pSubobjectToAssociate = &subObjects.back(); // 直前のローカルRS
	localAssoc.NumExports = static_cast<UINT>(hitGroupExports.size());
	localAssoc.pExports = hitGroupExports.data();
	subObjects.push_back({D3D12_STATE_SUBOBJECT_TYPE_SUBOBJECT_TO_EXPORTS_ASSOCIATION, &localAssoc});

	// ── StateObject 生成（ID3D12Device5 経由） ─────────────────────────────
	D3D12_STATE_OBJECT_DESC soDesc = {};
	soDesc.Type = D3D12_STATE_OBJECT_TYPE_RAYTRACING_PIPELINE;
	soDesc.NumSubobjects = static_cast<UINT>(subObjects.size());
	soDesc.pSubobjects = subObjects.data();

	ComPtr<ID3D12Device5> device5;
	g_Engine->Device()->QueryInterface(IID_PPV_ARGS(device5.GetAddressOf()));
	if (!device5)
	{
		DebugLog("ID3D12Device5の取得に失敗\n");
		return false;
	}

	HRESULT hr = device5->CreateStateObject(&soDesc, IID_PPV_ARGS(m_rtStateObject.GetAddressOf()));
	if (FAILED(hr))
	{
		DebugLog("DXR StateObjectの生成に失敗 (hr=0x%08X)\n", static_cast<unsigned>(hr));
		return false;
	}

	m_rtStateObject->QueryInterface(IID_PPV_ARGS(m_rtStateObjectProps.GetAddressOf()));
	return true;
}

bool RayTracingPipeline::CreateBloomPipeline(){
	// ── ブルーム共通ルートシグネチャ ───────────────────────────────────────
	//   0: DescriptorTable → UAV (u0) 出力
	//   1: DescriptorTable → SRV (t0) 入力
	//   2: RootConstants   → CBV (b0) 4 float（Extract: Threshold/Knee, Blur: Dir/Spread）
	//   StaticSampler (s0) → Linear / Clamp
	{
		CD3DX12_ROOT_PARAMETER params[3] = {};

		CD3DX12_DESCRIPTOR_RANGE uavRange(D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0);
		params[0].InitAsDescriptorTable(1, &uavRange);

		CD3DX12_DESCRIPTOR_RANGE srvRange(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0);
		params[1].InitAsDescriptorTable(1, &srvRange);

		params[2].InitAsConstants(4, 0, 0);

		D3D12_STATIC_SAMPLER_DESC samplerDesc = {};
		samplerDesc.Filter           = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
		samplerDesc.AddressU         = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		samplerDesc.AddressV         = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		samplerDesc.AddressW         = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		samplerDesc.MaxLOD           = D3D12_FLOAT32_MAX;
		samplerDesc.ShaderRegister   = 0;
		samplerDesc.RegisterSpace    = 0;
		samplerDesc.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

		D3D12_ROOT_SIGNATURE_DESC desc = {};
		desc.NumParameters     = _countof(params);
		desc.pParameters       = params;
		desc.NumStaticSamplers = 1;
		desc.pStaticSamplers   = &samplerDesc;
		desc.Flags             = D3D12_ROOT_SIGNATURE_FLAG_NONE;
		
		ComPtr<ID3DBlob> sigBlob, errBlob;
		HRESULT hr = D3D12SerializeRootSignature(
			&desc, D3D_ROOT_SIGNATURE_VERSION_1_0,
			sigBlob.GetAddressOf(), errBlob.GetAddressOf()
		);
		if(FAILED(hr)){
			DebugLog("ブルーム用ルートシグネチャのシリアライズに失敗\n");
			return false;
		}

		hr = g_Engine->Device()->CreateRootSignature(
			0, sigBlob->GetBufferPointer(), sigBlob->GetBufferSize(),
			IID_PPV_ARGS(m_bloomRootSignature.GetAddressOf())
		);
		if(FAILED(hr)){
			DebugLog("ブルーム用ルートシグネチャの生成に失敗\n");
			return false;
		}
	}

	auto createCSPSO = [&](const wchar_t* csoPath, ComPtr<ID3D12PipelineState>& outPSO)->bool {
		std::vector<uint8_t> csBytes;
		if (!LoadCsoFile(csoPath, csBytes) || csBytes.empty()) {
			DebugLog("ブルーム用CSの読み込みに失敗\n");
			return false;
		}

		D3D12_COMPUTE_PIPELINE_STATE_DESC psoDesc = {};
		psoDesc.pRootSignature = m_bloomRootSignature.Get();
		psoDesc.CS = { csBytes.data(), csBytes.size() };

		HRESULT hr = g_Engine->Device()->CreateComputePipelineState(
			&psoDesc, IID_PPV_ARGS(outPSO.GetAddressOf()));
		if (FAILED(hr)) {
			DebugLog("ブルーム用ComputePSOの生成に失敗 (hr=0x%08X)\n", static_cast<unsigned>(hr));
			return false;
		}

		return true;
	};

	if (!createCSPSO(RTShaders::kBloomExtractCso, m_bloomExtractPSO)) return false;
	if (!createCSPSO(RTShaders::kBloomBlurCso, m_bloomBlurPSO)) return false;

	return true;
}

bool RayTracingPipeline::CreateCompositePipeline(){
	// ── ルートシグネチャ ───────────────────────────────────────────────────
	//   0: DescriptorTable → UAV (u0)    g_Output (LDR)
	//   1: DescriptorTable → SRV (t0..t3) HdrColor, HitDist, HalfVolFog, Bloom
	//   2: Contents        → CompositeCB (b0)
	//   StaticSampler (s0) → Linear / Clamp
	{
		CD3DX12_ROOT_PARAMETER params[3] = {};

		CD3DX12_DESCRIPTOR_RANGE uavRange(D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0);
		params[0].InitAsDescriptorTable(1, &uavRange);

		CD3DX12_DESCRIPTOR_RANGE srvRange(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 4, 0);
		params[1].InitAsDescriptorTable(1, &srvRange);

		params[2].InitAsConstants(4, 0, 0);

		D3D12_STATIC_SAMPLER_DESC samplerDesc = {};
		samplerDesc.Filter           = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
		samplerDesc.AddressU         = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		samplerDesc.AddressV         = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		samplerDesc.AddressW         = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		samplerDesc.MaxLOD           = D3D12_FLOAT32_MAX;
		samplerDesc.ShaderRegister   = 0;
		samplerDesc.RegisterSpace    = 0;
		samplerDesc.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

		D3D12_ROOT_SIGNATURE_DESC desc = {};
		desc.NumParameters     = _countof(params);
		desc.pParameters       = params;
		desc.NumStaticSamplers = 1;
		desc.pStaticSamplers   = &samplerDesc;
		desc.Flags             = D3D12_ROOT_SIGNATURE_FLAG_NONE;

		ComPtr<ID3DBlob> sigBlob, errBlob;
		HRESULT hr = D3D12SerializeRootSignature(
			&desc, D3D_ROOT_SIGNATURE_VERSION_1_0,
			sigBlob.GetAddressOf(), errBlob.GetAddressOf());
		
		if(FAILED(hr)){
			DebugLog("コンポジット用ルートシグネチャのシリアライズに失敗\n");
			return false;
		}

		hr = g_Engine->Device()->CreateRootSignature(
			0, sigBlob->GetBufferPointer(), sigBlob->GetBufferSize(),
			IID_PPV_ARGS(m_compositeRootSignature.GetAddressOf()));

		if(FAILED(hr)){
			DebugLog("コンポジット用ルートシグネチャの生成に失敗\n");
			return false;
		}
	}

	// ── Compute PSO ────────────────────────────────────────────────────────
	std::vector<uint8_t> csBytes;
	if (!LoadCsoFile(RTShaders::kCompositeVolFogCso, csBytes))
	{
		DebugLog("CompositeVolFogCS.csoの読み込みに失敗\n");
		return false;
	}

	D3D12_COMPUTE_PIPELINE_STATE_DESC psoDesc = {};
	psoDesc.pRootSignature = m_compositeRootSignature.Get();
	psoDesc.CS = { csBytes.data(), csBytes.size() };

	HRESULT hr = g_Engine->Device()->CreateComputePipelineState(
		&psoDesc, IID_PPV_ARGS(m_compositePSO.GetAddressOf()));
	if(FAILED(hr)){
		DebugLog("コンポジット用ComputePSOの生成に失敗(hr=0x%08X)\n", static_cast<unsigned>(hr));
		return false;
	}

	return true;
}

bool RayTracingPipeline::CreateSkinningPipeline() {
	// 0: Root SRV (t0) バインドポーズ頂点
	// 1: Root SRV (t1) スキンデータ
	// 2: Root SRV (t2) ボーン行列
	// 3: Root UAV (u0) 出力頂点
	// 4: Root Constants (b0) VertexCount, BoneCount
	CD3DX12_ROOT_PARAMETER params[5] = {};
	params[0].InitAsShaderResourceView(0, 0);
	params[1].InitAsShaderResourceView(1, 0);
	params[2].InitAsShaderResourceView(2, 0);
	params[3].InitAsUnorderedAccessView(0, 0);
	params[4].InitAsConstants(2, 0, 0);

	D3D12_ROOT_SIGNATURE_DESC desc = {};
	desc.NumParameters = _countof(params);
	desc.pParameters = params;
	desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;

	ComPtr<ID3DBlob> sigBlob, errBlob;
	HRESULT hr = D3D12SerializeRootSignature(
		&desc,
		D3D_ROOT_SIGNATURE_VERSION_1_0,
		sigBlob.GetAddressOf(),
		errBlob.GetAddressOf()
	);
	if (FAILED(hr)) {
		if (errBlob)
		{
			DebugLog("スキニング用ルートシグネチャのシリアライズに失敗: %s\n",
			         static_cast<const char*>(errBlob->GetBufferPointer()));
		}
		else
		{
			DebugLog("スキニング用ルートシグネチャのシリアライズに失敗\n");
		}
		return false;
	}

	hr = g_Engine->Device()->CreateRootSignature(
		0,
		sigBlob->GetBufferPointer(),
		sigBlob->GetBufferSize(),
		IID_PPV_ARGS(m_skinningRootSignature.GetAddressOf())
	);
	if (FAILED(hr)) {
		DebugLog("スキニング用ルートシグネチャの生成に失敗\n");
		return false;
	}

	std::vector<uint8_t> csBytes;
	if (!LoadCsoFile(RTShaders::kSkinningCso, csBytes) || csBytes.empty())
	{
		DebugLog("SkinningCS.csoの読み込みに失敗\n");
		return false;
	}

	D3D12_COMPUTE_PIPELINE_STATE_DESC psoDesc = {};
	psoDesc.pRootSignature = m_skinningRootSignature.Get();
	psoDesc.CS = { csBytes.data(), csBytes.size() };

	hr = g_Engine->Device()->CreateComputePipelineState(
		&psoDesc, IID_PPV_ARGS(m_skinningPSO.GetAddressOf()));

	if (FAILED(hr)) {
		DebugLog("スキニング用ComputePSOの生成に失敗(hr=0x%08X)\n", static_cast<unsigned>(hr));
		return false;
	}

	return true;
}

bool RayTracingPipeline::CreateReflectionBlurPipeline(){
	// ── 反射ブラー共通ルートシグネチャ ─────────────────────────────────────
	//   0: DescriptorTable → UAV (u0)     出力 (BlurH: ReflB, BlurV: HDR)
	//   1: DescriptorTable → SRV (t0)     入力反射 (BlurH: ReflA, BlurV: ReflB)
	//   2: DescriptorTable → SRV (t1..t2) 反射ガイド(t1) + ヒット距離(t2)
	//   3: RootConstants   → CBV (b0)     4 float (BlurScale, MaxRadiusPx, NormalTh, DepthTh)
	{
		CD3DX12_ROOT_PARAMETER params[4] = {};

		CD3DX12_DESCRIPTOR_RANGE uavRange(D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0);
		params[0].InitAsDescriptorTable(1, &uavRange);

		CD3DX12_DESCRIPTOR_RANGE reflSrvRange(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0);
		params[1].InitAsDescriptorTable(1, &reflSrvRange);

		CD3DX12_DESCRIPTOR_RANGE guideSrfRange(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 1);
		params[2].InitAsDescriptorTable(1, &guideSrfRange);

		params[3].InitAsConstants(6, 0, 0);

		D3D12_ROOT_SIGNATURE_DESC desc = {};
		desc.NumParameters = _countof(params);
		desc.pParameters = params;
		desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;

		ComPtr<ID3DBlob> sigBlob, errBlob;
		HRESULT hr = D3D12SerializeRootSignature(
			&desc, D3D_ROOT_SIGNATURE_VERSION_1_0,
			sigBlob.GetAddressOf(), errBlob.GetAddressOf());
		if(FAILED(hr)){
			DebugLog("反射ブラー用ルートシグネチャのシリアライズに失敗\n");
			return false;
		}

		hr = g_Engine->Device()->CreateRootSignature(
			0, sigBlob->GetBufferPointer(), sigBlob->GetBufferSize(),
			IID_PPV_ARGS(m_reflBlurRootSignature.GetAddressOf()));
		if(FAILED(hr)){
			DebugLog("反射ブラー用ルートシグネチャの生成に失敗\n");
			return false;
		}
	}

	auto createCSPSO = [&](const wchar_t* csoPath, ComPtr<ID3D12PipelineState>& outPSO)-> bool {
		std::vector<uint8_t> csBytes;
		if (!LoadCsoFile(csoPath, csBytes) || csBytes.empty()) {
			DebugLog("反射ブラー用CSの読み込みに失敗: %ls\n", csoPath);
			return false;
		}

		D3D12_COMPUTE_PIPELINE_STATE_DESC psoDesc = {};
		psoDesc.pRootSignature = m_reflBlurRootSignature.Get();
		psoDesc.CS = { csBytes.data(), csBytes.size() };

		HRESULT hr = g_Engine->Device()->CreateComputePipelineState(
			&psoDesc, IID_PPV_ARGS(outPSO.GetAddressOf()));
		if (FAILED(hr)) {
			DebugLog("反射ブラー用ComputePSOの生成に失敗 (hr=0x%08X)\n", static_cast<unsigned>(hr));
			return false;
		}
		return true;
	};

	if (!createCSPSO(RTShaders::kReflBlurHCso, m_reflBlurHPSO)) return false;
	if (!createCSPSO(RTShaders::kReflBlurVCso, m_reflBlurVPSO)) return false;

	return true;
}

// ─────────────────────────────────────────────────────────────────────────────
//  シェーダーテーブル生成
// ─────────────────────────────────────────────────────────────────────────────
bool RayTracingPipeline::BuildShaderTable(const std::vector<HitGroupRecordInput>& hitRecords)
{
	if (!m_rtStateObjectProps)
	{
		DebugLog("StateObjectProps が未初期化\n");
		return false;
	}

	const UINT64 baseRecordSize = AlignUp(kShaderIdentifierSize, kShaderRecordAlign);

	//── 1. RayGen テーブル ──────────────────────────────────────────────────
	{
		void* rayGenId = m_rtStateObjectProps->GetShaderIdentifier(RTShaders::kRayGenName);
		void* rayGenVolFogId = m_rtStateObjectProps->GetShaderIdentifier(RTShaders::kRayGenVolFogName);
		void* rayGenSubComId = m_rtStateObjectProps->GetShaderIdentifier(RTShaders::kRayGenSubCamName);
		if (!rayGenId || !rayGenVolFogId || !rayGenSubComId)
		{
			DebugLog("RayGenのShaderIdentifier取得に失敗\n");
			return false;
		}

		constexpr UINT64 rayGenRecordCount = 3;
		m_rayGenRecordSize = baseRecordSize;
		m_rayGenTable = CreateUploadBuffer(baseRecordSize * rayGenRecordCount);

		uint8_t* pMapped = nullptr;
		m_rayGenTable->Map(0, nullptr, reinterpret_cast<void**>(&pMapped));
		// スロット0: RayGen
		memcpy(pMapped + m_rayGenRecordSize * 0, rayGenId, kShaderIdentifierSize);
		// スロット1: RayGen_VolFog
		memcpy(pMapped + m_rayGenRecordSize * 1, rayGenVolFogId, kShaderIdentifierSize);
		// スロット2: RayGen_SubCamera
		memcpy(pMapped + m_rayGenRecordSize * 2, rayGenSubComId, kShaderIdentifierSize);
		m_rayGenTable->Unmap(0, nullptr);
	}

	// ── 2. Miss テーブル（スロット0: 通常, スロット1: シャドウ） ────────────
	{
		void* missId = m_rtStateObjectProps->GetShaderIdentifier(RTShaders::kMissName);
		void* sdwMissId = m_rtStateObjectProps->GetShaderIdentifier(RTShaders::kShadowMissName);
		if (!missId || !sdwMissId)
		{
			DebugLog("MissまたはShadowMissのShaderIdentifier取得に失敗\n");
			return false;
		}

		constexpr UINT64 missRecordCount = 2;
		m_missRecordSize = baseRecordSize;
		m_missTableSize = baseRecordSize * missRecordCount;
		m_missTable = CreateUploadBuffer(m_missTableSize);

		uint8_t* pMapped = nullptr;
		m_missTable->Map(0, nullptr, reinterpret_cast<void**>(&pMapped));

		//スロット 0 (MissShaderIndex = 0): 通常レイ用
		memcpy(pMapped + m_missRecordSize * 0, missId, kShaderIdentifierSize);
		//スロット 1 (MissShaderIndex = 1): シャドウレイ用
		memcpy(pMapped + m_missRecordSize * 1, sdwMissId, kShaderIdentifierSize);

		m_missTable->Unmap(0, nullptr);
	}

	// ── 3. HitGroup テーブル ────────────────────────────────────────────────
	// ヒットグループテーブル: メッシュ数分のレコード
	// 各レコード = ShaderIdentifier(32B) + GPUDescriptorHandle(8B) をアライン
	{
		constexpr size_t kShaderTypeCount = static_cast<size_t>(ShaderType::Count);
		std::array<void*, kShaderTypeCount> shaderIds = {};

		for (const auto& entry : RTShaders::kHitGroups)
		{
			const size_t typeIndex = static_cast<size_t>(entry.type);
			void* id = m_rtStateObjectProps->GetShaderIdentifier(entry.hitGroupName);

			if (typeIndex >= kShaderTypeCount || shaderIds[typeIndex] != nullptr || !id)
			{
				DebugLog("HitGroupのShaderIdentifier取得に失敗\n");
				return false;
			}
			shaderIds[typeIndex] = id;
		}

		// ローカルルートシグネチャのパラメータ: DescriptorTable (GPU handle 8 byte)
		const UINT64 localParamSize = sizeof(D3D12_GPU_DESCRIPTOR_HANDLE) + sizeof(uint32_t);
		m_hitGroupRecordSize = AlignUp(kShaderIdentifierSize + localParamSize, kShaderRecordAlign);
		m_hitGroupCount = hitRecords.size();

		const UINT64 hitTableSize = m_hitGroupRecordSize * m_hitGroupCount;
		m_hitGroupTable = CreateUploadBuffer(hitTableSize);

		uint8_t* pMapped = nullptr;
		m_hitGroupTable->Map(0, nullptr, reinterpret_cast<void**>(&pMapped));

		for (size_t g = 0; g < m_hitGroupCount; ++g)
		{
			const auto& rec = hitRecords[g];
			uint8_t* pRecord = pMapped + g * m_hitGroupRecordSize;

			// (1) ShaderIdentifier
			void* shaderId = shaderIds[static_cast<size_t>(rec.shaderType)];
			memcpy(pRecord, shaderId, kShaderIdentifierSize);

			// (2) ローカルルートパラメータ: SRVテーブルのGPUハンドル
			memcpy(pRecord + kShaderIdentifierSize,
			            &rec.srvTableHandle, sizeof(rec.srvTableHandle));

			// (3) ローカルルートパラメータ: MaterialParam
			memcpy(pRecord + kShaderIdentifierSize + sizeof(rec.srvTableHandle),
			       &rec.materialIndex, sizeof(rec.materialIndex));
		}

		m_hitGroupTable->Unmap(0, nullptr);
	}

	return true;
}

D3D12_DISPATCH_RAYS_DESC RayTracingPipeline::MakeDispatchRaysDesc(UINT width, UINT height, UINT rayGenIndex) const
{
	D3D12_DISPATCH_RAYS_DESC desc = {};
	desc.RayGenerationShaderRecord.StartAddress = 
		m_rayGenTable->GetGPUVirtualAddress() + m_rayGenRecordSize * rayGenIndex;
	desc.RayGenerationShaderRecord.SizeInBytes = m_rayGenRecordSize;

	desc.MissShaderTable.StartAddress = m_missTable->GetGPUVirtualAddress();
	desc.MissShaderTable.SizeInBytes = m_missTableSize;
	desc.MissShaderTable.StrideInBytes = m_missRecordSize;

	desc.HitGroupTable.StartAddress = m_hitGroupTable->GetGPUVirtualAddress();
	desc.HitGroupTable.SizeInBytes = m_hitGroupRecordSize * m_hitGroupCount;
	desc.HitGroupTable.StrideInBytes = m_hitGroupRecordSize;

	desc.Width = width;
	desc.Height = height;
	desc.Depth = 1;

	return desc;
}

ComPtr<ID3D12Resource> RayTracingPipeline::CreateUploadBuffer(UINT64 size)
{
	auto heapProp = CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_UPLOAD);
	auto desc = CD3DX12_RESOURCE_DESC::Buffer(size, D3D12_RESOURCE_FLAG_NONE);

	ComPtr<ID3D12Resource> buf;
	g_Engine->Device()->CreateCommittedResource(
		&heapProp, D3D12_HEAP_FLAG_NONE, &desc,
		D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
		IID_PPV_ARGS(buf.GetAddressOf()));

	return buf;
}

bool RayTracingPipeline::IsValid() const {
	return m_rtStateObject != nullptr
		&& m_reflBlurHPSO != nullptr
		&& m_reflBlurVPSO != nullptr
		&& m_bloomExtractPSO != nullptr
		&& m_bloomBlurPSO != nullptr
		&& m_compositePSO != nullptr
		&& m_skinningPSO != nullptr;
}

ID3D12RootSignature* RayTracingPipeline::GetGlobalRootSignature() const { return m_globalRootSignature.Get(); }
ID3D12StateObject* RayTracingPipeline::GetStateObject() const { return m_rtStateObject.Get(); }

ID3D12RootSignature* RayTracingPipeline::GetBloomRootSignature() const { return m_bloomRootSignature.Get(); }
ID3D12PipelineState* RayTracingPipeline::GetBloomExtractPSO() const { return m_bloomExtractPSO.Get(); }
ID3D12PipelineState* RayTracingPipeline::GetBloomBlurPSO() const { return m_bloomBlurPSO.Get(); }

ID3D12RootSignature* RayTracingPipeline::GetCompositeRootSignature() const { return m_compositeRootSignature.Get(); }
ID3D12PipelineState* RayTracingPipeline::GetCompositePSO() const { return m_compositePSO.Get(); }

ID3D12RootSignature* RayTracingPipeline::GetSkinningRootSignature() const { return m_skinningRootSignature.Get(); }
ID3D12PipelineState* RayTracingPipeline::GetSkinningPSO() const { return m_skinningPSO.Get(); }

ID3D12RootSignature* RayTracingPipeline::GetReflBlurRootSignature() const { return m_reflBlurRootSignature.Get(); }
ID3D12PipelineState* RayTracingPipeline::GetReflBlurHPSO() const { return m_reflBlurHPSO.Get(); }
ID3D12PipelineState* RayTracingPipeline::GetReflBlurVPSO() const { return m_reflBlurVPSO.Get(); }