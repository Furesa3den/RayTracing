// ─────────────────────────────────────────────────────────────────────────────
//  SkinningCS.hlsl
//  バインドポーズ頂点 + ボーンウェイト + ボーン行列から変形後頂点を計算する
// ─────────────────────────────────────────────────────────────────────────────

// 汎用計算用定数
static const float SKIN_EPSILON   = 1e-6f; // ゼロ判定用の微小値
static const float SKIN_EPSILON_SQ = 1e-12f; // 長さの2乗用のゼロ判定微小値

struct Vertex
{
    float3 Position;
    float3 Normal;
    float2 UV;
    float3 Tangent;
    float4 Color;
};

struct VertexSkinData
{
    uint4 BoneIndices;
    float4 BoneWeights;
};

struct BoneMatrix
{
    row_major float4x4 Mat;
};

cbuffer SkinningCB : register(b0)
{
    uint g_VertexCount;
    uint g_BoneCount;
};

StructuredBuffer<Vertex>         g_BindVertices : register(t0);
StructuredBuffer<VertexSkinData> g_SkinData     : register(t1);
StructuredBuffer<BoneMatrix>     g_BoneMatrices : register(t2);
RWStructuredBuffer<Vertex>       g_OutVertices  : register(u0);

[numthreads(64, 1, 1)]
void main( uint3 dtid : SV_DispatchThreadID )
{
    uint idx = dtid.x;
    if (idx >= g_VertexCount) return;
    
    Vertex src = g_BindVertices[idx];
    VertexSkinData skin = g_SkinData[idx];
    
    float4x4 skinMat = (float4x4) 0;
    float weightSum = 0.0f;
    
    [unroll]
    for (int k = 0; k < 4; ++k)
    {
        float w = skin.BoneWeights[k];
        uint boneIdx = skin.BoneIndices[k];
        if (w > 0.0f && boneIdx < g_BoneCount)
        {
            skinMat += g_BoneMatrices[boneIdx].Mat * w;
            weightSum += w;
        }
    }

    Vertex dst = src;
    if (weightSum > 0.0f)
    {
        // Position (XMVector3TransformCoordと同等)
        float4 pos = mul(float4(src.Position, 1.0f), skinMat);
        dst.Position = pos.xyz / max(pos.w, SKIN_EPSILON);
        
        // Normal / Tangent(ゼロベクトルによるNaNをガード)
        float3 nrm = mul(src.Normal, (float3x3) skinMat);
        float nrmLenSq = dot(nrm, nrm);
        dst.Normal = (nrmLenSq > SKIN_EPSILON_SQ) ? (nrm * rsqrt(nrmLenSq)) : src.Normal;
        
        float3 tan = mul(src.Tangent, (float3x3) skinMat);
        float tanLenSq = dot(tan, tan);
        dst.Tangent = (tanLenSq > SKIN_EPSILON_SQ) ? (tan * rsqrt(tanLenSq)) : src.Tangent;
    }

    g_OutVertices[idx] = dst;
}