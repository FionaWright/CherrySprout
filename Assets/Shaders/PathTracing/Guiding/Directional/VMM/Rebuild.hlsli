#ifndef H_GUIDING_VMM_REBUILD_H
#define H_GUIDING_VMM_REBUILD_H

#include "PathTracing/Guiding/Directional/VMM/PCA.hlsli"

void RebuildVMM(RWStructuredBuffer<VMM> vmms, uint vmmIdx)
{
    VMM vmm = vmms[vmmIdx];

    float r_sums[VMM_MAX_COMPONENTS];
    float r_totalSum = 0.0f;

    for (int k = 0; k < vmm.NumComponents; k++)
    {
        float phi = vmm.TotalFlux / float(vmm.TotalSampleCount);

        float3 r_k = vmm.Vmfs[k].SampleMeanDirection / phi;
        float r_sum = vmm.Vmfs[k].SampleLength / phi;

        r_sums[k] = r_sum;
        r_totalSum += r_sum;

        float r_bar = length(r_k) / r_sum;
        float r_bar2 = r_bar * r_bar;
        float r_bar3 = r_bar2 * r_bar;

        vmm.Vmfs[k].Mu = normalize(r_k);
        vmm.Vmfs[k].Kappa = (3 * r_bar - r_bar3) / (1 - r_bar2);
    }

    for (uint k = 0; k < vmm.NumComponents; k++)
    {
        vmm.Vmfs[k].Weight = r_sums[k] / r_totalSum;
    }

    vmms[vmmIdx] = vmm;
};

void VmfProductDistribution(float3 mu_i, float kappa_i, float3 mu_j, float kappa_j, out float3 mu_ij, out float kappa_ij)
{
    kappa_ij = length(kappa_i * mu_i + kappa_j * mu_j);
    mu_ij = (kappa_i * mu_i + kappa_j * mu_j) / kappa_ij;
}

float GetScalingFactor(float3 mu_i, float kappa_i, float3 mu_j, float kappa_j, out float3 mu_ij, out float kappa_ij)
{
    VmfProductDistribution(mu_i, kappa_i, mu_j, kappa_j, mu_ij, kappa_ij);

    float s_ij = kappa_i * kappa_j * (1 - exp(-2 * kappa_ij));
    s_ij *= exp(kappa_i * (dot(mu_i, mu_ij) - 1) + kappa_j * (dot(mu_j, mu_ij) - 1));
    s_ij /= 2 * PI * kappa_ij * (1 - exp(-2 * kappa_i)) * (1 - exp(-2 * kappa_j));
    return s_ij;
}

float GetScalingFactor(float3 mu_i, float kappa_i, float3 mu_j, float kappa_j)
{
    float3 _1;
    float _2;
    return GetScalingFactor(mu_i, kappa_i, mu_j, kappa_j, _1, _2);
}

float GetInverseFactor(float3 mu, float kappa)
{
    float kappaExp2 = exp(-2 * kappa);
    float inv = 2 * PI * (1 - kappaExp2) / kappa;
    return inv * inv / kappaExp2;
}

void MergeVMM(RWStructuredBuffer<VMM> vmms, uint vmmIdx)
{
    VMM vmm = vmms[vmmIdx];

    if (vmm.NumComponents <= 1)
        return;

    uint failsafeIterationIdx = 0;

    for (int i = 0; i < vmm.NumComponents; i++)
    {
        float3 mu_i = vmm.Vmfs[i].Mu;
        float kappa_i = vmm.Vmfs[i].Kappa;
        float pi_i = vmm.Vmfs[i].Weight;

        for (int j = i+1; j < vmm.NumComponents; j++)
        {
            if (failsafeIterationIdx > MAX_VMM_MERGE_ITERATIONS)
                return; // TODO: Throw exception
            failsafeIterationIdx++;

            float3 mu_j = vmm.Vmfs[j].Mu;
            float kappa_j = vmm.Vmfs[j].Kappa;
            float pi_j = vmm.Vmfs[j].Weight;
            float pi_k = pi_i + pi_j;

            // TODO
            //float3 mu_k = ?;
            //float kappa_k = ?;
            float3 mu_k = NAN;
            float kappa_k = NAN;

            float3 mu_ii;
            float kappa_ii;
            float s_ii = GetScalingFactor(mu_i, kappa_i, mu_i, kappa_i, mu_ii, kappa_ii);

            float3 mu_ij;
            float kappa_ij;
            float s_ij = GetScalingFactor(mu_i, kappa_i, mu_j, kappa_j, mu_ij, kappa_ij);

            float3 mu_jj;
            float kappa_jj;
            float s_jj = GetScalingFactor(mu_j, kappa_j, mu_j, kappa_j, mu_jj, kappa_jj);

            float inv_k = GetInverseFactor(mu_k, kappa_k);

            float v_cross_ii = inv_k * GetScalingFactor(mu_ii, kappa_ii, -mu_k, kappa_k);
            float v_cross_ij = inv_k * GetScalingFactor(mu_ij, kappa_ij, -mu_k, kappa_k);
            float v_cross_jj = inv_k * GetScalingFactor(mu_jj, kappa_jj, -mu_k, kappa_k);

            float term_ii = pi_i * pi_i * s_ii * v_cross_ii;
            float term_ij = 2 * pi_i * pi_j * s_ij * v_cross_ij;
            float term_jj = pi_j * pi_j * s_jj * v_cross_jj;

            float C_merge = ((term_ii + term_ij + term_jj) / pi_k) - pi_k;

            if (C_merge < VMM_MERGE_THRESHOLD)
            {
                vmm.Vmfs[i].Mu = mu_k;
                vmm.Vmfs[i].Kappa = kappa_k;
                vmm.Vmfs[i].Weight = pi_k;
                vmm.Vmfs[i].SampleMeanDirection += vmm.Vmfs[j].SampleMeanDirection;
                vmm.Vmfs[i].SampleLength += vmm.Vmfs[j].SampleLength;
                vmm.Vmfs[i].C_split += vmm.Vmfs[j].C_split;

                // Note: Shift all forward components back to cover empty space
                for (int shift = j+1; shift < vmm.NumComponents; shift++)
                {
                    vmm.Vmfs[shift-1] = vmm.Vmfs[shift];
                }
                vmm.NumComponents--;

                i = 0;
                j = 0;
            }
        }
    }

    vmms[vmmIdx] = vmm;
}

void SplitVMM(
    StructuredBuffer<DirDistUpdate> dirDistUpdateListSorted,
    StructuredBuffer<BucketInfo> bucketInfo,
    StructuredBuffer<SdTreeUpdate> sdUpdateList,
    RWStructuredBuffer<VMM> vmms,
    uint vmmIdx)
{
    VMM vmm = vmms[vmmIdx];

    if (vmm.NumComponents >= VMM_MAX_COMPONENTS)
        return;

    for (int k = 0; k < vmm.NumComponents; k++)
    {
        float phi = vmm.TotalFlux / float(vmm.TotalSampleCount);

        float C_split = vmm.Vmfs[k].Weight * vmm.Vmfs[k].C_split / (phi * vmm.TotalFlux);

        if (C_split > VMM_SPLIT_THRESHOLD)
        {
            // TODO: Use PCA to determine new mean directions
            // See Appendix A.4

            float3 v1;
            float lambda1;
            PrincipalComponentAnalysis(dirDistUpdateListSorted, bucketInfo, sdUpdateList, vmm.Vmfs[k], k, v1, lambda1);

            float3 pca = v1 * sqrt(lambda1) * 0.5f;

            // TODO: Should be doing something regarding partial wEM ? (Maybe need to recompute C_split after each split using all updates (NOT POSSIBLE))

            VMF vmfA = vmm.Vmfs[k];
            VMF vmfB = vmm.Vmfs[k];

            vmfA.Mu = normalize(vmm.Vmfs[k].Mu + pca); // TODO: Wrong, idk what to do here
            vmfB.Mu = normalize(vmm.Vmfs[k].Mu - pca);

            vmfA.Weight = vmm.Vmfs[k].Weight * 0.5f;
            vmfB.Weight = vmm.Vmfs[k].Weight * 0.5f;

            k--; // Iterate through both children again for further splits (How do I split up C_split?)
            continue;
        }
    }

    vmms[vmmIdx] = vmm;
}

#endif