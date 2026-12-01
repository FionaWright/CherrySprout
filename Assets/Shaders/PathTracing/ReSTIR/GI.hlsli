#ifndef H_RESTIR_GI_H
#define H_RESTIR_GI_H

#include "BxDFs/GetBxDF.hlsli"

#if FEAT_ADV_D(RestirGI)

#include "PathTracing/RandomSample.hlsli"
#include "PathTracing/NEE/SampleNEE.hlsli"
#include "PathTracing/VisibilityRays.hlsli"
#include "PathTracing/HitInfo/GetHitInfo.hlsli"
#include "PathTracing/4_Miss.hlsli"
#include "PathTracing/Shift/ShiftMapping/Components/Reconnect.hlsli"
#include "PathTracing/Shift/ShiftMapping/Components/ReconnectEnv.hlsli"

#include "PathTracing/ReSTIR/Structs.h"
#include "PathTracing/ReSTIR/ReservoirBuffer.hlsli"
#include "PathTracing/ReSTIR/WRS.hlsli"
#include "Utils/Debug/Palette.h"
#include "PathTracing/Debug/Assert.hlsli"

#define MISS_SAMPLES_VALID 1
#define NON_MISS_SAMPLES_VALID 1

template <typename TPrimaryRayInfo>
void Generate(inout RngInfo rngInfo, TPrimaryRayInfo primaryRayInfo, out CandidateGI X_i)
{
    RngValuesAncillary::RngValuesBxDF rngBxDF = SampleRngBxDF(rngInfo);

    float3 wo = -primaryRayInfo.CenterRayDirection;

    BxdfEval bxdfEval;
    BxdfSample bxdfSample = BxDF::Sample(rngBxDF, primaryRayInfo.HitInfo, wo, bxdfEval);

    // TODO: Simpler function that doesn't extract everything?
    bool isMiss;
    HitInfo secondaryHitInfo;
    {
        RayQuery<RAY_FLAGS> q;
        RayDesc ray;
        ray.Origin = primaryRayInfo.HitInfo.HitPosBiased;
        ray.Direction = bxdfSample.Wi;
        ray.TMin = TMIN_BIAS_COEF * EPSILON;
        ray.TMax = INF;

        q.TraceRayInline(gTLAS, RAY_FLAGS, 0xFF, ray);
        while (q.Proceed()) {}
        isMiss = q.CommittedStatus() != COMMITTED_TRIANGLE_HIT;

        if (!isMiss)
            GetHitInfo(q, secondaryHitInfo);
    }

#if !MISS_SAMPLES_VALID
    if (isMiss)
#elif !NON_MISS_SAMPLES_VALID
    if (!isMiss)
#else
    if (!isMiss && !FEAT_CORE(NEE))
#endif
    {
        X_i.IsMiss = false;
        X_i.DirectContribution = 0.0f;
        X_i.BxdfEval.Radiance = 0.0f;
        X_i.BxdfEval.PDF = 0.0f;
        X_i.Jacobian = 0.0f;
        return;
    }

    float3 E_direct = 0.0f;
    if (isMiss)
    {
        float mis, _;
        E_direct = Miss(bxdfSample.Wi, bxdfEval.PDF, false, bxdfSample.IsDirac, mis, _);
        if (FEAT_ADV(RestirMis))
            E_direct *= mis;
    }
    else if (FEAT_CORE(NEE))
    {
        RngValuesAncillary::RngValuesNEE rngNEE = SampleRngNEE(rngInfo);

        float3 wo = -bxdfSample.Wi;
        float pdf, _;
        float mis;
        float3 radiance = SampleNEE(rngNEE, secondaryHitInfo, 1, wo, pdf, _, mis);
        E_direct = radiance / max(1e-6f, pdf);
        if (FEAT_ADV(RestirMis))
            E_direct *= mis;
    }

    X_i.SourcePositionBiased = primaryRayInfo.HitInfo.HitPosBiased;
    X_i.DestPosition = isMiss ? bxdfSample.Wi : secondaryHitInfo.HitPos;
    X_i.DestNg = isMiss ? 0 : secondaryHitInfo.Ng;
    X_i.IsMiss = isMiss;
    X_i.DirectContribution = E_direct;
    X_i.BxdfEval = bxdfEval;
    X_i.Jacobian = 1.0f;
}

template <typename TPrimaryRayInfo>
void Shift(inout CandidateGI X_i, TPrimaryRayInfo primaryRayInfo)
{
#if !MISS_SAMPLES_VALID
    if (X_i.IsMiss)
#elif !NON_MISS_SAMPLES_VALID
    if (!X_i.IsMiss)
#else
    if (!X_i.IsMiss && !FEAT_CORE(NEE))
#endif
    {
        return;
    }

    bool primaryOnSecondaryVertex = all(X_i.DestPosition == primaryRayInfo.HitInfo.HitPos);
    if (!X_i.IsMiss && primaryOnSecondaryVertex)
    {
        X_i.BxdfEval.Radiance = 0.0f; // TODO: IsValid flag in reservoir?
        return;
    }

    float3 wi = X_i.IsMiss ? X_i.DestPosition : normalize(X_i.DestPosition - primaryRayInfo.HitInfo.HitPos);

    bool swappedSidesOfSurface = dot(X_i.DestNg, wi) >= 0.0f;
    if (!X_i.IsMiss && swappedSidesOfSurface)
    {
        X_i.BxdfEval.Radiance = 0.0f;
        // TODO: Could possibly allow this to still be valid, but would need NEE re-evaluation which is annoying
        return;
    }

    float3 wo = -primaryRayInfo.CenterRayDirection;

    X_i.BxdfEval = BxDF::Evaluate(primaryRayInfo.HitInfo, wo, wi, LobeTag::eAll);

    float3 x1 = X_i.SourcePositionBiased;
    float3 y1 = primaryRayInfo.HitInfo.HitPosBiased;

    if (all(x1 == y1))
    {
        X_i.Jacobian = 1.0f;
        return;
    }

    float3 y1_Ng = primaryRayInfo.HitInfo.Ng_ff;

    ShiftResult shiftResult;
    if (X_i.IsMiss)
    {
        shiftResult = ShiftReconnectEnvironment(y1_Ng, wi);
    }
    else
    {
        float3 x2 = X_i.DestPosition;
        float3 x2_Ng = dot(X_i.DestNg, wi) >= 0.0f ? -X_i.DestNg : X_i.DestNg; // Recompute face-forward

        shiftResult = ShiftReconnect(x1, y1, y1_Ng, x2, x2_Ng);
    }

    if (!shiftResult.IsSuccessful)
    {
        X_i.BxdfEval.Radiance = 0.0f; // TODO: IsValid flag in reservoir?
        return;
    }

    X_i.Jacobian = shiftResult.Jacobian;
}

template <typename TPrimaryRayInfo>
float Target(CandidateGI X_i, TPrimaryRayInfo primaryRayInfo)
{
#if !MISS_SAMPLES_VALID
    if (X_i.IsMiss)
#elif !NON_MISS_SAMPLES_VALID
    if (!X_i.IsMiss)
#else
    if (!X_i.IsMiss && !FEAT_CORE(NEE))
#endif
    {
        return 0.0f;
    }

    bool primaryOnSecondaryVertex = all(X_i.DestPosition == primaryRayInfo.HitInfo.HitPos);
    if (!X_i.IsMiss && primaryOnSecondaryVertex)
        return 0.0f;

    float3 wi = X_i.IsMiss ? X_i.DestPosition : normalize(X_i.DestPosition - primaryRayInfo.HitInfo.HitPos);
    float NdL = max(0.0f, dot(primaryRayInfo.HitInfo.Ns_ff, wi));
    if (NdL <= 0 || X_i.Jacobian <= 0.0f)
        return 0.0f;

    if (X_i.BxdfEval.PDF < EPSILON || length(X_i.BxdfEval.Radiance) <= 0.0f || length(X_i.DirectContribution) <= 0.0f)
        return 0.0f;

    if (FEAT_ADV(RestirTargetVisibility))
    {
        bool occluded;
        if (X_i.IsMiss)
            TestVisibilityDirection(primaryRayInfo.HitInfo.HitPosBiased, X_i.DestPosition, occluded);
        else
            TestVisibilityPoints(primaryRayInfo.HitInfo.HitPosBiased, X_i.DestPosition, occluded);
        if (occluded)
            return 0.0f;
    }

    float3 beta = 1.0f;

    // Primary Hit BxDF Sample
    float3 E_indirect = X_i.BxdfEval.Radiance * abs(NdL);
    beta *= E_indirect;

    // NEE Sample
    float3 Lo = beta * X_i.DirectContribution;

    return Luminance(Lo) * X_i.Jacobian;
}

float PDF(CandidateGI X_i)
{
    return X_i.BxdfEval.PDF;
}

template <typename TReservoir>
bool TrySampleReservoirGI(
    HitInfo hitInfo,
    float3 beta,
    uint2 pixelCoord,
    float3 wo,
    out CandidateGI Y,
    out float3 Lo)
{
    Lo = 0.0f;

    uint reservoirIdx = GetReservoirBufferIndex_Final(gSettings.FrameDimensions, pixelCoord, gRestirSettings.TemporalEnabled, gRestirSettings.SpatialEnabled);
    TReservoir reservoir = gReservoirBufferGI[reservoirIdx];
    Y = reservoir.Y;

#if !MISS_SAMPLES_VALID
    if (Y.IsMiss)
#elif !NON_MISS_SAMPLES_VALID
    if (!Y.IsMiss)
#else
    if (!Y.IsMiss && !FEAT_CORE(NEE))
#endif
    {
        return false;
    }

    float3 wi = Y.IsMiss ? Y.DestPosition : normalize(Y.DestPosition - hitInfo.HitPos);

    // Debug
    {
        DBG_OUTPUT3(Palette(reservoirIdx),          RESTIR_ReservoirIdx);
        DBG_OUTPUT1(reservoir.WeightSum,            RESTIR_ReservoirWeightSum);
        DBG_OUTPUT1(reservoir.Confidence / 30,      RESTIR_ReservoirConfidence);
        DBG_OUTPUT1(max(0, dot(wi, hitInfo.Ns_ff)), RESTIR_NdL);
        DBG_OUTPUT1(reservoir.W_Y,                  RESTIR_W_Y);
        DBG_OUTPUT1(Y.Jacobian,                     RESTIR_Jacobian);

        DBG_OUTPUT3(wi,                             RESTIRGI_Dir);
        DBG_OUTPUT3(Y.DirectContribution,           RESTIRGI_DirectContrib);
        DBG_OUTPUT3(Y.BxdfEval.Radiance,            RESTIRGI_BxdfRadiance);
        DBG_OUTPUT1(Y.BxdfEval.PDF,                 RESTIRGI_BxdfPDF);

        DBG_ASSERT_GE(reservoir.W_Y, 0.0f,          RESTIR_W_Y_RANGE);
        DBG_ASSERT_GE(reservoir.WeightSum, 0.0f,    RESTIR_WEIGHT_SUM_RANGE);
    }

    bool primaryOnSecondaryVertex = all(Y.DestPosition == hitInfo.HitPos);
    if (!Y.IsMiss && primaryOnSecondaryVertex)
        return false;

    if (reservoir.Confidence <= 0.0f || reservoir.W_Y <= 0.0f)
        return false;

    float NdL = max(0, dot(wi, hitInfo.Ns_ff));
    if (NdL <= 0 || length(Y.BxdfEval.Radiance) <= 0.0f || Y.Jacobian <= 0.0f || length(Y.DirectContribution) <= 0.0f)
        return false;

    bool occluded;
    if (Y.IsMiss)
        TestVisibilityDirection(hitInfo.HitPosBiased, Y.DestPosition, occluded);
    else
        TestVisibilityPoints(hitInfo.HitPosBiased, Y.DestPosition, occluded);
    if (occluded)
        return 0.0f;

    // Primary Hit BxDF Sample
    float3 E_indirect = Y.BxdfEval.Radiance * abs(NdL) * reservoir.W_Y;
    beta *= E_indirect;

    // NEE Sample
    Lo = beta * Y.DirectContribution;

    return true;
}

#else

template <typename TPrimaryRayInfo> void Generate(inout RngInfo rngInfo, TPrimaryRayInfo primaryRayInfo, out CandidateGI X_i) { X_i = (CandidateGI)0; }
template <typename TPrimaryRayInfo> void Shift(inout CandidateGI X_i, TPrimaryRayInfo primaryRayInfo) {}
template <typename TPrimaryRayInfo> float Target(CandidateGI X_i, TPrimaryRayInfo primaryRayInfo) { return NAN; }
float PDF(CandidateGI X_i) { return NAN; }
template <typename TReservoir> bool TrySampleReservoirGI(
    HitInfo hitInfo,
    float3 beta,
    uint2 pixelCoord,
    float3 wo,
    out CandidateGI Y,
    out float3 Lo) { Y = (CandidateGI)0; Lo = NAN; return NAN; }

#endif

#endif