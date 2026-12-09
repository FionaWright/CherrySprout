#ifndef H_SAMPLE_INDIRECT_H
#define H_SAMPLE_INDIRECT_H

#include "PathTracing/RandomSample.hlsli"
#include "PathTracing/Debug/Tests/IndirectTests.hlsli"

#include "PathTracing/Guiding/Tree.hlsli"

float3 SampleIndirectLighting(
    inout RngInfo rngInfo,
    RngValuesAncillary::RngValuesBxDF rng,
    HitInfo hitInfo,
    float3 wo,

    out float3 wi,
    out float pdf,
    out bool isDirac,
    out LobeTag lobe
)
{
    BxdfEval bxdfEval;

    if (FEAT_ADV(PathGuiding))
    {
        // TODO: RNG is very messy, likely to break shift mappings

        float2 leafRng = rng.LobeSelect; // Note: Reusing these RNG values
        SampleFullTree(gSdTree, gQuadTreeHeap, gQuadTrees, rngInfo, leafRng, hitInfo.HitPos, wi, pdf);

        lobe = LobeTag::eAll; // TODO: ?
        isDirac = false; // TODO: ?

        bxdfEval = BxDF::Evaluate(hitInfo, wo, wi, lobe);
    }
    else
    {
        BxdfSample bxdfSample;

        if (!TryRunIndirectTests(bxdfSample, bxdfEval, rng, hitInfo, wo))
        {
            bxdfSample = BxDF::Sample(rng, hitInfo, wo, bxdfEval);
        }

        wi = bxdfSample.Wi;
        isDirac = bxdfSample.IsDirac;
        lobe = bxdfSample.Lobe;
        pdf = bxdfEval.PDF;
    }

    DBG_OUTPUT3(bxdfEval.Radiance,                 BxDF_f);
    DBG_OUTPUT1(bxdfEval.PDF,                      BxDF_PDF);
    DBG_OUTPUT3(wi,                                BxDF_L_w);

    if (pdf == 0.0f)
        return 0.0f;

    float NdL = dot(hitInfo.Ns_ff, wi);

    float3 contrib = bxdfEval.Radiance * abs(NdL);
    return contrib;
}

#endif