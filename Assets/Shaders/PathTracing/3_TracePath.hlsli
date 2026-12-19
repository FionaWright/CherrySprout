#ifndef H_TRACE_H
#define H_TRACE_H

#include "PathTracing/Structs.h"
#include "PathTracing/Utils.hlsli"
#include "PathTracing/4_Hit.hlsli"
#include "PathTracing/4_Miss.hlsli"
#include "PathTracing/4_ComputeRayHit.hlsli"
#include "PathTracing/Debug/PathDumper.hlsli"
#include "PathTracing/Debug/Globals.hlsli"
#include "PathTracing/ReSTIR/GI.hlsli"
#include "PathTracing/Shift/Utils.hlsli"

#include "PathTracing/RandomSample.hlsli"
#include "Utils/HlslUtils.hlsli"

bool ResolvePathAncillaryVertex(
    inout PathState pathState,
    inout PathVertexList vertexList,
    inout RngInfo rngInfo,
    HitInfo hitInfo,
    bool isMiss,
    uint2 pixelCoord)
{
    if (isMiss)
    {
        float mis_env;
        float pdf_nee;
        float3 L_miss = Miss(pathState, mis_env, pdf_nee);
        float3 L_direct = pathState.Beta * L_miss * mis_env;
        pathState.Lo += ApplyFireflyThreshold(L_direct, gSettings.FireflyThreshold);

        DBG_OUTPUT3(L_direct, MissContrib);
        DBG_OUTPUT1(1.0f, KilledByMiss);

        if (PATH_VERTICES_REQUIRED)
            AddVertexEnvMap(vertexList, pathState.Beta, L_miss, mis_env, pdf_nee);

        return false;
    }

    float3 wo = -pathState.Desc.Direction;

    float pdf_nee_emission, mis_nee_emission;
    float3 emission = EvaluateHitEmission(hitInfo, pathState, wo, pdf_nee_emission, mis_nee_emission);
    float3 L_emission = emission * mis_nee_emission;
    bool isEmissive = any(L_emission > 0.0f);
    if (isEmissive)
    {
        float3 L_sample = pathState.Beta * L_emission;
        pathState.Lo += ApplyFireflyThreshold(L_sample, gSettings.FireflyThreshold);

        DBG_OUTPUT1(1.0f, KilledByEmission);

        if (PATH_VERTICES_REQUIRED)
            AddVertexEmissive(vertexList, pathState.Beta, emission, pdf_nee_emission, mis_nee_emission, hitInfo.HitPos, hitInfo.Ng_ff, hitInfo.Mat.Roughness);

        return false;
    }

	if (pathState.GetPathFlag(PathFlags::eIsTerminalRay))
		return false;

    PathVertexInfo vInfo = INIT0(PathVertexInfo);

    if (PATH_VERTICES_REQUIRED && FEAT_ADV(HybridShift))
        vInfo.InitialRngAncillaryState = rngInfo.IndependentRngState;
    if (PATH_VERTICES_REQUIRED)
        vInfo.InitialBeta = pathState.Beta;

    RngValuesAncillary rng = INIT0(RngValuesAncillary);
    SampleRngAncillaryBatch1(rngInfo, rng);

    if (FEAT_CORE(AlphaTesting))
    {
        float alpha = hitInfo.Mat.Albedo.a;
        bool cutout = alpha < EPSILON || rng.AlphaTest > alpha;
        if (cutout)
        {
            float NdV = dot(hitInfo.Ng_ff, pathState.Desc.Direction);
            pathState.Desc.Origin = hitInfo.HitPos + hitInfo.Ng_ff * EPSILON * sign(NdV);
            return true;
        }
    }

    SampleRngAncillaryBatch2(rngInfo, rng, gSettings.DirectNumSamples);

    if (FEAT_CORE(Transient))
        pathState.RollingPathDistance += hitInfo.RayT;

    float3 L_sample;
    Hit(pathState, rngInfo, rng, hitInfo, pixelCoord, L_sample, vInfo);

    pathState.Lo += ApplyFireflyThreshold(L_sample, gSettings.FireflyThreshold);

    DBG_PATH_DUMP_PATH_STATE(pathState);

    if (pathState.Beta.x <= 0 && pathState.Beta.y <= 0 && pathState.Beta.z <= 0)
    {
        if (PATH_VERTICES_REQUIRED && FEAT_CORE(NEE)) // Vertex only useful for NEE (TODO: Is this ok?)
        {
            vInfo.Lobe = LobeTag::eNEE;
            AddVertex(vertexList, vInfo);
        }

        DBG_OUTPUT1(1.0f, KilledByBetaLoss);
        return false;
    }

    if (PATH_VERTICES_REQUIRED)
        AddVertex(vertexList, vInfo);

    SampleRngAncillaryBatch3(rngInfo, rng);

    if (FEAT_CORE(RussianRoulette) && pathState.RaySegmentIdx >= gSettings.RussianRouletteMinBounces)
    {
        float p = saturate(max(pathState.Beta.r, max(pathState.Beta.g, pathState.Beta.b)));
        p = max(p, 0.05f);
        if (rng.RussianRoulette > p)
        {
            DBG_OUTPUT1(1.0f, KilledByRR);
            return false;
        }
        pathState.Beta /= p;
    }

	if (FEAT_ADV(RestirGI) && pathState.GetPathFlag(eIsPrimaryRay))
    {
        CandidateGI Y;
        float3 L_gi;
#if FEAT_ADV_D(AreaRestir)
        if (TrySampleReservoirGI<ReservoirGI_Area>(hitInfo, pathState.Beta, pixelCoord, wo, Y, L_gi))
#else
        if (TrySampleReservoirGI<ReservoirGI>(hitInfo, pathState.Beta, pixelCoord, wo, Y, L_gi))
#endif
        {
            //L_gi *= 0.5f;
            pathState.Lo += ApplyFireflyThreshold(L_gi, gSettings.FireflyThreshold);
            DBG_OUTPUT3(L_gi, RESTIRGI_GiLo);
            return false;
        }
    }

    DBG_PATH_DUMP_PATH_STATE(pathState);
    return true;
}

bool TracePathAncillary(inout PathState pathState, inout PathVertexList vertexList, inout RngInfo rngInfo, uint2 pixelCoord)
{
    bool isMiss;
    HitInfo hitInfo;
    ComputeRayHit(pixelCoord, pathState, isMiss, hitInfo);

    // Debug
    {
        DBG_SET_CURRENT_RAY_DEPTH(pathState.RaySegmentIdx);
        DBG_PATH_DUMP_MARK_EXPLORED();
        DBG_PATH_DUMP_PATH_STATE(pathState);
        DBG_OUTPUT3(Palette(gGBufferMaterialIdx[pixelCoord] - 1),             GBuffer_MatIdx);
        DBG_OUTPUT3(DecodeNormalOctahedral(gGBufferNormalsUv[pixelCoord].xy), GBuffer_NormalsUnorm);
        DBG_OUTPUT1(gGBufferDepth[pixelCoord].r,                              GBuffer_Depth);
        DBG_OUTPUT2(gGBufferNormalsUv[pixelCoord].zw,                         GBuffer_Uv);
        DBG_OUTPUT2(gGBufferMv[pixelCoord].xy,                                GBuffer_Mv);
    }

    return ResolvePathAncillaryVertex(pathState, vertexList, rngInfo, hitInfo, isMiss, pixelCoord);
}

PathSample TracePath(float3 origin, float3 dir, RngInfo rngInfo, uint2 pixelCoord)
{
    PathState pathState = CreatePathState(origin, dir);
    PathVertexList vertexList = CreatePathVertexList();

    for (uint i = 0; i < gSettings.MaxRayDepth; i++)
    {
        pathState.RaySegmentIdx = i;
        pathState.SetPathFlag(eIsPrimaryRay, i == 0);
        pathState.SetPathFlag(eIsTerminalRay, i == gSettings.MaxRayDepth - 1);

        if (!TracePathAncillary(pathState, vertexList, rngInfo, pixelCoord))
            break;
    }

    PathSample pathSample = INIT0(PathSample);
    {
        pathSample.Lo = pathState.Lo;

        if (PATH_VERTICES_REQUIRED)
            pathSample.VertexList = vertexList;
    }

    DBG_OUTPUT1(pathState.RaySegmentIdx == gSettings.MaxRayDepth, KilledByMaxDepth);
    DBG_OUTPUT_DUMP_DISABLE();
    {
        DBG_OUTPUT1(0.0f, KilledByBetaLoss);
        DBG_OUTPUT1(0.0f, KilledByRR);
        DBG_OUTPUT1(0.0f, KilledByMiss);
        DBG_OUTPUT1(0.0f, KilledByEmission);
        DBG_OUTPUT1(0.0f, RESTIR_ReservoirIdx);
        DBG_OUTPUT1(0.0f, RESTIR_ReservoirWeightSum);
        DBG_OUTPUT1(0.0f, RESTIR_ReservoirConfidence);
        DBG_OUTPUT1(0.0f, RESTIR_NdL);
        DBG_OUTPUT1(0.0f, RESTIR_W_Y);
        DBG_OUTPUT1(0.0f, RESTIR_Jacobian);
        DBG_OUTPUT1(0.0f, RESTIRGI_Dir);
        DBG_OUTPUT1(0.0f, RESTIRGI_DirectContrib);
        DBG_OUTPUT1(0.0f, RESTIRGI_BxdfRadiance);
        DBG_OUTPUT1(0.0f, RESTIRGI_BxdfPDF);
        DBG_OUTPUT1(0.0f, RESTIRGI_GiLo);
    }
    DBG_OUTPUT_DUMP_ENABLE();

    return pathSample;
}

#endif