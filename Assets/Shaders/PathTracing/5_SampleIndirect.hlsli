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

    if (FEAT_ADV(PathGuiding) && Rand01Ex(rngInfo) >= GUIDING_BXDF_PROB)
    {
        // TODO: RNG is very messy, likely to break shift mappings

        float2 leafRng = rng.LobeSelect; // Note: Reusing these RNG values

		float pdfGuiding;
        SampleFullTree(gSdTree, gQuadTreeHeap, gQuadTrees, rngInfo, leafRng, hitInfo.HitPos, wi, pdfGuiding);

        lobe = LobeTag::eAll; // TODO: ?
        isDirac = false; // TODO: ?

        bxdfEval = BxDF::Evaluate(hitInfo, wo, wi, lobe);

		pdf = (GUIDING_BXDF_PROB * bxdfEval.PDF) + ((1 - GUIDING_BXDF_PROB) * pdfGuiding);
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

		if (FEAT_ADV(PathGuiding))
		{
			float pdfGuiding = EvaluateFullTree(gSdTree, gQuadTreeHeap, gQuadTrees, hitInfo.HitPos, wi);
			//float pdfGuiding = 0.0f;
			pdf = (GUIDING_BXDF_PROB * bxdfEval.PDF) + ((1 - GUIDING_BXDF_PROB) * pdfGuiding);
		}
		else
        	pdf = bxdfEval.PDF;
    }

    {
        DBG_OUTPUT3(bxdfEval.Radiance,                 BxDF_f);
        DBG_OUTPUT1(bxdfEval.PDF,                      BxDF_PDF);
        DBG_OUTPUT3(wi,                                BxDF_L_w);
        DBG_OUTPUT1(0.0f,                              GUIDING_QuadTreeIdx);
        DBG_OUTPUT1(0.0f,                              GUIDING_SpatialMinBounds);
        DBG_OUTPUT1(0.0f,                              GUIDING_SpatialMaxBounds);
        DBG_OUTPUT1(0.0f,                              GUIDING_SpatialDepth);
        DBG_OUTPUT1(0.0f,                              GUIDING_DirMinBounds);
        DBG_OUTPUT1(0.0f,                              GUIDING_DirWidth);
        DBG_OUTPUT1(0.0f,                              GUIDING_DirDepth);
        DBG_OUTPUT1(0.0f,                              GUIDING_DirRootFlux);
        DBG_OUTPUT1(0.0f,                              GUIDING_DirLeafFlux);
        DBG_OUTPUT1(0.0f,                              GUIDING_DirUV);
        DBG_OUTPUT1(0.0f,                              GUIDING_DirWi);
        DBG_OUTPUT1(0.0f,                              GUIDING_PDF);
        DBG_OUTPUT1(0.0f,                              GUIDING_WriteFlux);
        DBG_OUTPUT1(0.0f,                              GUIDING_WriteQuadTreeIdx);
        DBG_OUTPUT1(0.0f,                              GUIDING_WriteUV);
    }

    if (pdf == 0.0f)
        return 0.0f;

    float NdL = dot(hitInfo.Ns_ff, wi);

    float3 contrib = bxdfEval.Radiance * abs(NdL);
    return contrib;
}

#endif