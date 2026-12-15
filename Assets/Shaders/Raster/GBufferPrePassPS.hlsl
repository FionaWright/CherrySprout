#include "MicrofacetModels/MicrofacetUtils.hlsli"
#include "Utils/SharedUtils.h"
#include "Utils/HlslUtils.hlsli"
#include "Utils/Math/ShadingFrame.h"
#include "Utils/CBVs.h"
#include "Scene/Material.h"

struct VsOut
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
    float3 normal : TEXCOORD1;
    uint materialIdx : TEXCOORD2;
    float4 prevClipPos : TEXCOORD4;
};

ConstantBuffer<CbvGBufferPrePass_PerInstance> gInfo : register(b0); // Push Constants

StructuredBuffer<Material> gMegaBufferMaterials : register(t1);

Texture2D<float4> gSceneTextures[] : register(t0, space1);

SamplerState gSampler : register(s0);

struct GBufferOut
{
    uint   MaterialIdx1       : SV_Target0;
    float4 Normals2_UV2       : SV_Target1;
	float2 MV2                : SV_Target2;
};

#define NORMALS_MAPS_ENABLED 1

GBufferOut PSMain(VsOut input)
{
    GBufferOut output;

    float3 Ns = normalize(input.normal);

    float2 uv = float2(input.uv.x, 1 - input.uv.y);

    Material mat = gMegaBufferMaterials[input.materialIdx];

    if (NORMALS_MAPS_ENABLED && mat.TexIdxNormal != -1)
    {
        float3 bumpSample = gSceneTextures[NonUniformResourceIndex(mat.TexIdxNormal)].Sample(gSampler, uv).rgb;
        bumpSample = RemapUtoS(bumpSample);
        bumpSample.y = -bumpSample.y; // DX-convention

        ShadingFrame bumpFrame = CreateShadingFrame(Ns);
        Ns = bumpFrame.ToWorld(bumpSample);
        Ns = normalize(Ns);
    }

    float2 mv = ComputeMotionVectors(input.position, input.prevClipPos, gInfo.TexelSize);

    float2 Ns_oct = EncodeNormalOctahedral(Ns);

    output.MaterialIdx1 = input.materialIdx + 1;
    output.Normals2_UV2 = float4(Ns_oct, uv);
    output.MV2 = mv;
    return output;
}