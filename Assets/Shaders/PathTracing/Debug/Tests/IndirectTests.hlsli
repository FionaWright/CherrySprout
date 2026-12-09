#ifndef H_INDIRECT_TESTS_H
#define H_INDIRECT_TESTS_H

bool TryRunIndirectTests(
    inout BxdfSample bxdfSample,
    inout BxdfEval bxdfEval,

    RngValuesAncillary::RngValuesBxDF rng,
    HitInfo hitInfo,
    float3 wo)
{
    if (FEAT_DBG(BxdfTestHemisphere) && gRunBxdfTestForPixel)
    {
        bxdfSample.Wi = RandHemisphereCosineWorld(rng.Microfacet.x, rng.Microfacet.y, hitInfo.SFrame);
        bxdfSample.IsDirac = false;
        bxdfSample.Lobe = LobeTag::eLambertian;

        bxdfEval = BxDF::Evaluate(hitInfo, wo, bxdfSample.Wi, LobeTag::eAll);

        float NdL = dot(hitInfo.Ns_ff, bxdfSample.Wi);
        bxdfEval.PDF = NdL / PI;
        return true;
    }

    if (FEAT_DBG(BxdfTestRevaluate) && gRunBxdfTestForPixel)
    {
        BxdfEval bxdfEvalFromSample;
        bxdfSample = BxDF::Sample(rng, hitInfo, wo, bxdfEvalFromSample);

        if (bxdfSample.IsDirac)
            bxdfEval = bxdfEvalFromSample;
        else
        {
            DBG_OUTPUT_RESET();
            bxdfEval = BxDF::Evaluate(hitInfo, wo, bxdfSample.Wi, bxdfSample.Lobe);
        }

        DBG_ASSERT_APPROX(bxdfEvalFromSample.Radiance/bxdfEvalFromSample.PDF, bxdfEval.Radiance/bxdfEval.PDF, 5, REVALUATE_TEST);
        return true;
    }

    if (FEAT_DBG(BxdfTestLobe))
    {
        float roughStore = hitInfo.Mat.Roughness;

#define ROUGH_1 0.3f
        //#define ROUGH_1 max(0.1f, hitInfo.Mat.Roughness)
#define ROUGH_2 0.1f
        if (gRunBxdfTestForPixel)
            hitInfo.Mat.Roughness = ROUGH_1;
        else
            hitInfo.Mat.Roughness = ROUGH_2;

        bxdfSample = BxDF::Sample(rng, hitInfo, wo, bxdfEval);

        if (!bxdfSample.IsDirac)
        {
            float samplingPDF = bxdfEval.PDF;

            hitInfo.Mat.Roughness = ROUGH_2;
            bxdfEval = BxDF::Evaluate(hitInfo, wo, bxdfSample.Wi, bxdfSample.Lobe);

            bxdfEval.PDF = samplingPDF;
        }

        hitInfo.Mat.Roughness = roughStore;
        return true;
    }

    return false;
}

#endif