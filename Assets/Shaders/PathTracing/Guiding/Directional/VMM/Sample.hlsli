#ifndef H_GUIDING_VMM_SAMPLE_H
#define H_GUIDING_VMM_SAMPLE_H

#include "Utils/Math/ShadingFrame.h"
#include "Utils/RandomDirection.h"

#include "PathTracing/Debug/Assert.hlsli"

// https://dlwhittenbury.github.io/ds-2-sampling-and-visualising-the-von-mises-fisher-distribution-in-p-dimensions.html
// https://github.com/cgtuebingen/robust-vmm-guiding/blob/c46fae290f94970843fcafcb4764d07d28fa21f5/include/pmm/VMFKernel.h

/*
#define VMF_SAMPLE_MAX_ITERATIONS 500
#define BETA_1_1 1.0f

    float t = NAN;
    {
        float p_1 = 2; // Note: Number of dimensions (3) minus 1
        float p_1Sqr = 4;

        float k = vmf.Kappa;
        float k2 = k * k;

        float b = p_1 / (2 * k + sqrt(4 * k2 + p_1Sqr));
        float x0 = (1 - b) / (1 + b);
        float x0Sqr = x0 * x0;
        float c = k * x0 + p_1 * log(1 - x0Sqr);

        for (uint i = 0; i < VMF_SAMPLE_MAX_ITERATIONS; i++) // TODO: Exception if goes over max
        {
            float Z = BETA_1_1;
            float U = Rand01(rngInfo);

            t = (1.0f - (1.0f + b) * Z) / (1.0f - (1.0f - b) * Z);

            if (k * t + p_1 * log(1.0f - x0 * t) - c >= log(U))
                break;
        }
    }

    float2 xi = RandDirectionUniformCircle(rngInfo.IndependentRngState);
    float3 Eps = xi.x * T + xi.y * B;

    return t * mu + sqrt(1 - t * t) * Eps;
*/

float3 SampleVMF(VMF vmf, float2 leafRng)
{
    DBG_ASSERT_GE(vmf.Kappa, 0.0f, INVALID_KAPPA);

    float3 mu = normalize(vmf.Mu);
    ShadingFrame frame = CreateShadingFrame(mu);

    if (vmf.Kappa <= 0.0f)
        return RandDirectionUniformSphere(leafRng.x, leafRng.y);

    float expMin2Kappa = exp(-2.0f * vmf.Kappa); // TODO: Could precompute

    float U = leafRng.x;
    float phi = leafRng.y * 2.0f * PI;

    float cosT = 1.0f + log(1.0f + expMin2Kappa * U - U) / vmf.Kappa;
    cosT = clamp(cosT, -1.0f, 1.0f);

    float cosT2 = cosT * cosT;
    float sinT = (1.0f - cosT2) <= 0.0f ? 0.0f : sqrt(1.0f - cosT2);

    float3 xi = float3(
        sinT * cos(phi),
        sinT * sin(phi),
        cosT
    );

    return frame.ToWorld(xi);
}

float EvaluateVMF(VMF vmf, float3 dir)
{
    float k = vmf.Kappa;
    float cosT = dot(normalize(vmf.Mu), normalize(dir));
    float t = min(0.0f, cosT - 1.0f);
    float e = exp(k * t);

    if (k < 1e-4f)
        return 1.0f / (4.0f * PI);

    float expMin2Kappa = exp(-2.0f * k); // TODO: Could precompute
    float C_3 = k / (2.0f * PI * (1.0f - expMin2Kappa));

    return C_3 * e;
}

void GuidingDirectional_VMM_Evaluate(VMM vmm, float3 wi, out float flux, out float pdf)
{
    flux = 1; // TODO

    pdf = 0.0f;

    for (uint i = 0; i < vmm.NumComponents; i++)
    {
        pdf += vmm.Vmfs[i].Weight * EvaluateVMF(vmm.Vmfs[i], wi);
    }
}

void GuidingDirectional_VMM_Sample(
    VMM vmm,

    inout RngInfo rngInfo,
    float2 leafRng,

    out float3 wi,
    out float flux,
    out float pdf)
{
    wi = NAN;
    flux = 1; // TODO
    pdf = NAN;

    float cdf = 0.0f;
    float randSelect = Rand01(rngInfo);

    for (uint i = 0; i < vmm.NumComponents; i++)
    {
        cdf += vmm.Vmfs[i].Weight;
        if (i == vmm.NumComponents - 1 || randSelect <= cdf)
        {
            wi = SampleVMF(vmm.Vmfs[i], leafRng);
            GuidingDirectional_VMM_Evaluate(vmm, wi, flux, pdf);

            DBG_OUTPUT1(vmm.NumComponents, GUIDING_DirNumComponents);
            DBG_OUTPUT1(i, GUIDING_DirSelComponent);
            DBG_OUTPUT1(vmm.Vmfs[i].Weight, GUIDING_DirWeight);
            DBG_OUTPUT3(vmm.Vmfs[i].Mu, GUIDING_DirMu);
            DBG_OUTPUT1(vmm.Vmfs[i].Kappa, GUIDING_DirKappa);
            return;
        }
    }

    {
        ThrowException(gLinearAllocator, AllocatorErrorCodes::eFAILED_VMM_SAMPLE);
        return;
    }
}

#endif