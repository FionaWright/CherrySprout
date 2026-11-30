#include "Utils/CBVs.h"

#include "BxDFs/GetBxDF.hlsli"

#include "Utils/Math/Punctual.hlsli"
#include "MicrofacetModels/MicrofacetUtils.hlsli"
#include "Utils/SharedUtils.h"
#include "Utils/Math/ShadingFrame.h"
#include "Utils/Debug/NaNTests.hlsli"
#include "Scene/Material.h"
#include "Utils/Debug/Palette.h"
#include "Utils/Random.h"
#include "PostProcessing/ToneMapping.hlsli"

#include "Raster/Utils/ShadowMapPuncInfo.h"

#include "PathTracing/Structs.h"

ConstantBuffer<CbvForward> gSettings                          : register(b0, space0);
ConstantBuffer<CbvShadowMapSample> gSettingsShadows           : register(b1, space0);

StructuredBuffer<Material> gMaterials                         : register(t0, space0);
StructuredBuffer<PunctualLight> gPunctuals                    : register(t1, space0);
StructuredBuffer<ShadowMapPuncInfo> gPunctualShadowMapInfo    : register(t2, space0);

Texture2D<float2> gBrdfInt                                    : register(t3, space0);
TextureCube gSkyBox                                           : register(t4, space0);
Texture2D<float> gShadowMapDir                                : register(t5, space0);

Texture2D<uint> gGBufferMaterialIdx                           : register(t6, space0);
Texture2D<float4> gGBufferNormalsUv                           : register(t7, space0);
Texture2D<float> gGBufferDepth                                : register(t8, space0);
Texture2D<float2> gGBufferMv                                  : register(t9, space0);
Texture2D<float> gAO                                          : register(t10, space0);
TextureCube gIrradiance                                       : register(t11, space0);
Texture2D<float4> gRestirDiBaked                               : register(t12, space0);

Texture2D<float4> gSceneTextures[]                            : register(t0, space1);
TextureCube<float> gShadowMapsPoint[]                         : register(t0, space2);
Texture2D<float> gShadowMapsDistant[]                         : register(t0, space3);

RWTexture2D<float4> gTexPrimal                                : register(u0, space0);

SamplerState gSamplerLinearWrap                               : register(s0, space0);
SamplerState gSamplerPointClamp                               : register(s1, space0);

#include "PathTracing/HitInfo/ApplyMaterialTextures.hlsli"
#include "PathTracing/HitInfo/ReconstructPrimaryRay.hlsli"
#include "PathTracing/3_GetPrimaryRay.hlsli"
#include "PathTracing/ReSTIR/ReservoirBuffer.hlsli"
#include "Raster/Utils/EvaluatePunctuals.hlsli"
#include "Raster/Utils/Shadows.hlsli"

float3 directLighting(inout RngInfo rngInfo, uint2 pixelCoord, HitInfo hitInfo, float3 wo)
{
    if (RasterFlagGet(gSettings.Flags, RasterFlags::eRayTracedDI))
    {
        uint reservoirIdx = GetReservoirBufferIndex_Final(pixelCoord);
        ReservoirDI reservoir = gReservoirBufferDI[reservoirIdx];

        float3 wi = normalize(reservoir.Y.LightEval.Direction);
        BxdfEval bxdfEval = BxDF::Evaluate(hitInfo, wo, wi, LobeTag::eAll);

        float3 neeRadiance = gRestirDiBaked[pixelCoord].rgb;

        return neeRadiance * bxdfEval.Radiance;
    }

    float3 E_direct = 0.0f;

    if (RasterFlagGet(gSettings.Flags, RasterFlags::eDirectionalLight))
    {
        float3 dirLightRadiance = 1.0f;

        float3 wi = -gSettings.DirLightDir;
        float NdL = dot(hitInfo.Ns_ff, wi);

        BxdfEval bxdfEval = BxDF::Evaluate(hitInfo, wo, wi, LobeTag::eAll);

        if (bxdfEval.PDF > 0.0f)
        {
            float shadowFactor = 1.0f;
            if (RasterFlagGet(gSettings.Flags, RasterFlags::eShadowMaps))
            {
                uint cascadeIdx = 0; // TODO

                float3 normalBias = hitInfo.Ns_ff * gSettingsShadows.NormalBiasDistant;
                float4 biasedPos = float4(hitInfo.HitPos.xyz + normalBias, 1);

                float4 shadowPos = mul(gSettingsShadows.ShadowMatrices[cascadeIdx], biasedPos);
                shadowPos.xyz = shadowPos.xyz / shadowPos.w;
                shadowPos.xy = RemapStoU(shadowPos.xy);

                shadowFactor = GetShadowFactorDirectional(rngInfo, shadowPos.xyz);
            }

            E_direct += shadowFactor * abs(NdL) * dirLightRadiance * bxdfEval.Radiance;
        }
    }

    if (RasterFlagGet(gSettings.Flags, RasterFlags::ePunctualLights))
    {
        E_direct += EvaluatePunctuals(rngInfo, hitInfo, wo, hitInfo.HitPos);
    }

    return E_direct;
}

float3 indirectLighting(inout RngInfo rngInfo, uint2 pixelCoord, HitInfo hitInfo, float3 wo)
{
    float NdV = saturate(dot(hitInfo.Ns_ff, wo));

    float3 E_ibl = 0.0f;
    if (RasterFlagGet(gSettings.Flags, RasterFlags::eEnvironmentMap))
    {
        float3 wi = reflect(-wo, hitInfo.Ns_ff);
        float NdL = dot(hitInfo.Ns_ff, wi);

        float lod = hitInfo.Mat.Roughness * (gSettings.MaxCubemapMipMaps - 1);
        float3 envSample = gSkyBox.SampleLevel(gSamplerLinearWrap, wi, lod).rgb;

        float3 F0 = lerp(0.04f, hitInfo.Mat.Albedo.rgb, hitInfo.Mat.Metallic);
        float3 F = F_Schlick(NdV, F0);

        float2 uv_brdfInt = saturate(float2(max(NdV, 0), hitInfo.Mat.Roughness));
        float2 brdfIntSample = gBrdfInt.SampleLevel(gSamplerLinearWrap, uv_brdfInt, 0).rg;
        E_ibl = envSample * (F * brdfIntSample.r + brdfIntSample.g);
        E_ibl = max(0, E_ibl);

        BxdfEval bxdfEval = BxDF::Evaluate(hitInfo, wo, wi, LobeTag::eLambertian);
        float3 irradianceIblSample = gIrradiance.SampleLevel(gSamplerLinearWrap, hitInfo.Ns_ff, 0).rgb;
        float3 diffuseIBL = bxdfEval.Radiance * irradianceIblSample;
        E_ibl += diffuseIBL;
    }

    float3 E_ambient = 0.0f;
    if (RasterFlagGet(gSettings.Flags, RasterFlags::eAmbient))
        E_ambient = hitInfo.Mat.Albedo.rgb * 0.1f;

    if (RasterFlagGet(gSettings.Flags, RasterFlags::eAmbientOcclusion))
    {
        float ao = gAO[pixelCoord].r;
        E_ambient *= ao;
        E_ibl *= ao;
    }

    return E_ibl + E_ambient;
}

[numthreads(16, 16, 1)]
void CSMain(uint3 DTid : SV_DispatchThreadID)
{
    uint2 pixelCoord = DTid.xy;

    uint2 dim;
    gTexPrimal.GetDimensions(dim.x, dim.y);

    if (any(pixelCoord > dim))
        return;

    HitInfo hitInfo;
    bool isMiss;
    float depthNonLinear;
    ReconstructPrimaryRayHit(
        gSettings.CameraPosition,
        pixelCoord,
        gGBufferMaterialIdx,
        gGBufferNormalsUv,
        gGBufferDepth,
        gMaterials,
        hitInfo,
        isMiss,
        depthNonLinear);

    if (isMiss)
    {
        float3 origin;
        float3 wi;

        RngValuesPrimary rng = (RngValuesPrimary)0;
        GetPrimaryRay(
            rng, gSettings.CameraPosition, gSettings.TexelSize, pixelCoord,
            gSettings.InvV, gSettings.InvP, 0.0f, 0.0f,
            origin, wi);

        float3 envSample = gSkyBox.SampleLevel(gSamplerLinearWrap, wi, 0).rgb;
        gTexPrimal[pixelCoord] = float4(envSample, 1.0f);
        return;
    }

    float3 wo = normalize(gSettings.CameraPosition - hitInfo.HitPos.xyz);

    RngInfo rngInfo = InitializeRngInfo(pixelCoord, 0, gSettings.FrameIdx, 12005);

    float3 E_direct = directLighting(rngInfo, pixelCoord, hitInfo, wo);
    float3 E_indirect = indirectLighting(rngInfo, pixelCoord, hitInfo, wo);

    float3 E = E_direct + E_indirect;

    if (IsNaN3(E))
        E = GetNaNVisualizerColor(pixelCoord, gSettings.FrameIdx, dim);

    gTexPrimal[pixelCoord] = float4(E, hitInfo.Mat.Albedo.a);
}