#ifndef H_SAMPLE_INDIRECT_H
#define H_SAMPLE_INDIRECT_H

#include "PathTracing/RandomSample.hlsli"
#include "PathTracing/Debug/Tests/IndirectTests.hlsli"

#include "PathTracing/Guiding/Spatial/Interface.hlsli"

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

    bool guidingEnabled = FEAT_ADV(PathGuiding) && !MaterialIsDirac(hitInfo.Mat.Roughness);

    if (guidingEnabled && Rand01Ex(rngInfo) >= gSettings.GuidingAlpha)
    {
        // TODO: RNG is very messy, likely to break shift mappings

        float2 leafRng = rng.LobeSelect; // Note: Reusing these RNG values

        lobe = LobeTag::eAll; // TODO: ?
        isDirac = false; // TODO: ?

		float pdfGuiding;
        if (!Guiding_Sample(gSdTree, GUIDING_DIR_DISTS, rngInfo, leafRng, hitInfo.HitPos, wi, pdfGuiding))
        {
            DBG_OUTPUT1(1, GUIDING_DirFailedSample);
            pdf = 0.0f;
            return 0.0f;
        }

        bxdfEval = BxDF::Evaluate(hitInfo, wo, wi, lobe);

		pdf = (gSettings.GuidingAlpha * bxdfEval.PDF) + ((1 - gSettings.GuidingAlpha) * pdfGuiding);

        DBG_OUTPUT3(wi, 	                                GUIDING_DirWi);
		DBG_OUTPUT1(pdf, 	                                GUIDING_PDF);
        DBG_OUTPUT3(hitInfo.SFrame.ToLocal(wi),          BxDF_L_s);
        DBG_OUTPUT1(hitInfo.SFrame.ToLocal(wi).z < 0.0f, GUIDING_Transmitted);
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

		if (guidingEnabled)
		{
			float pdfGuiding = Guiding_Evaluate(gSdTree, GUIDING_DIR_DISTS, hitInfo.HitPos, wi);
			pdf = (gSettings.GuidingAlpha * bxdfEval.PDF) + ((1 - gSettings.GuidingAlpha) * pdfGuiding);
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
        DBG_OUTPUT1(0.0f,                              GUIDING_DirRelFlux);
        DBG_OUTPUT1(0.0f,                              GUIDING_DirLeafFlux);
        DBG_OUTPUT1(0.0f,                              GUIDING_DirUV);
        DBG_OUTPUT1(0.0f,                              GUIDING_DirWi);
        DBG_OUTPUT1(0.0f,                              GUIDING_PDF);
        DBG_OUTPUT1(0.0f,                              GUIDING_DirFailedSample);
        DBG_OUTPUT1(0.0f,                              GUIDING_DirNumComponents);
        DBG_OUTPUT1(0.0f,                              GUIDING_DirSelComponent);
        DBG_OUTPUT1(0.0f,                              GUIDING_DirWeight);
        DBG_OUTPUT1(0.0f,                              GUIDING_DirMu);
        DBG_OUTPUT1(0.0f,                              GUIDING_DirKappa);
    }

    if (pdf == 0.0f)
        return 0.0f;

    float NdL = dot(hitInfo.Ns_ff, wi);

    float3 contrib = bxdfEval.Radiance * abs(NdL);
    return contrib;
}

#endif