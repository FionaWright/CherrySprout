# von Mises Fisher 

## vMF Distribution

Will only consider the 3D sphere in 4D space, but can be any d-1 dimensional sphere in d space

A probability distribution over the sphere 

$f_p(x | \mu, \kappa) = C_p(\kappa) exp(\kappa \mu^T \cdot x)$ 

$\mu^T \cdot x = cos(\theta)$

$p = 3$ for 3D sphere
$\kappa \geq 0$ 
$||\mu|| = 1$ (Unit sphere vector, mean direction)
$||x|| = 1$ (Unit sphere vector)
$C_p(\kappa)$ is the normalization constant 

$C_p(\kappa) = \dfrac{\kappa^{p/2-1}}{(2 \pi)^{p/2} I_{p/2-1}(\kappa)}$ 

$I_v$ is the modified bessel function

$C_3(\kappa) = \dfrac{\kappa}{4 \pi sinh(\kappa)} = \dfrac{\kappa}{2 \pi (e^\kappa - e^{-\kappa})}$ 

$\mu$ and $\kappa$ are the mean direction and concentration parameter
Higher $\kappa$ means higher concentration of the distribution around the mean
    Also called "sharpness" for this reason

vMF for $p=3$ is also called the Fisher Distribution

Has a similar shape to a gaussian but in euclidean space on a sphere

## VMM Distribution

Allows the sphere to contain multiple modes / directions of varying sharpness / weights

$\pi_i$ are the different weights for each distribution

$p(x) = \sum \pi_i f(x | \mu_i, k_i)$ 

## The EM Algorithm

Involves an expectation step and a maximization step

An iterative method to find local MLE or MAP estimates of parameters where the model depends on unobserved latent variables 

Latent variables are those that can only be inferred indirectly through a mathematical model from other observed variables 

The E step creates a function for the expectation of the log-likelihood evaluated using the current parameter estimates
The M step computes parameters maximizing this function 
This cycle repeats until a threshold is reached (?)

Useful for estimating parameters for mixtures (Such as VMMs)
Or when missing values in the data
A mixture model can be described by assuming that each observed data point has a corresponding unobserved data point or latent variable

The algorithm is not concave in parameter space, can only reach global maxima by chance. The number of components also needs to be estimated in advance and cannot be changed

E: Define $Q(\theta | \theta^{(t)})$ as the expected value of the log likelihood function of $\theta$  
M: Find the parameters that maximize $Q$ 

## EM on VMM

Given observations $X = \{x_1, x_2, \dots, x_N \}$ 

Want to estimate:
$\Theta = \{ \pi_i, \mu_i, k_i \}^N_{i=0}$ 

E-Step:
    Estimate the probability that each observation belongs to each mixture component  
    This is called the responsibility  
    $r_{ij} = P(z_i = j | x_i)$   
    $r_{ij} = \dfrac{\pi_j C_3(k_j) e^{k_j \mu_j \cdot x_i}}{\sum_h \pi_h C_3(k_h) e^{k_h \mu_h \cdot x_i}}$ 

$r_{ij}$ close to 1 means observation strongly belongs to cluster $j$   
Each observation can have non-zero membership probability in multiple clusters, this is called soft clustering 

M-Step:
    $N_j = \sum_i r_{ij}$  
        Compute the effective number of observations in cluster $j$  
    $\pi_j = N_j / N$   
    $R_j = \sum_i r_{ij} x_i$  
    $\mu_j = R_j / ||R_j ||$  
    $\bar R_j = ||R_j|| / N_k$  
    $coth(k_j) - k_j^{-1} = \bar R_j$  
        This does not have a closed form solution  
        Use this approximation:  
        $k_j \approx \dfrac{\bar R_j(3 - \bar R_j^2)}{1 - \bar R_j^2}$   

Repeat E and M until log-likelihood converges 
$\mathcal{L}(\Theta) = \sum log \sum \pi_j C_3(k_j) e^{k_j \mu_j \cdot x_i}$ 

## Weighted-EM

Assign weight $w_i$ to each observation (flux or probability)

$r_{ik} = \dfrac{\pi_k C_3(\kappa_k) e^{\kappa_k \mu_k \cdot x_i}}{\sum \pi_j C_3(\kappa_j) e^{\kappa_j \mu_j \cdot x_i}}$   
Exact same equation

The observation weight multiplies the entire contribution of that observation rather than changing its relative probability (responsibility)

$N_k^{(w)} = \sum_i w_i r_{ik}$   
$\pi_k = \dfrac{N_k^{(w)}}{\sum_i w_i}$   
$R_k^{(w)} = \sum_i w_i r_{ik} x_i$   
$\mu_k = R_k^{(w)} / ||R_k^{(w)}||$   
$\bar R_k^{(w)} = || R_k^{(w)}|| / N_k^{(w)}$   
$\kappa_k$ approximation same as before   

## vMF in Path-Guiding

Note that the concentration can be stored as the magnitude of the mean direction when in a buffer, will reduce memory costs  
Split when performing computations

In search of the best fit, the EM-Algorithm can be restarted sufficiently many times while the number of components can be determined using some information criteria (BIC, AIC) that balance goodness of fit against model complexity

Uses an alternative formulation of the vMF distribution:  
$v(\omega | \mu, \kappa) = \dfrac{\kappa}{2 \pi (1 - exp(-2\kappa))} exp(\kappa(\mu^T \omega - 1))$ 

$\mathcal{V}(\omega | \Theta) = \sum_k \pi_k v(\omega | \Theta_k)$ 

Will use a variant of weighted-EM in a batch-EM setting. The number of samples is doubled each iteration and distributions are fitted from scratch 

$\mathbb{V}(\dfrac{\langle \Phi(x) \rangle}{\Phi(x)}) = \dfrac{1}{\Phi^2(x)} (\mathbb{E}(\langle \Phi(x) \rangle^2) - \mathbb{E}(\langle \Phi (x) \rangle)^2)$ 

$\langle \Phi (x) \rangle = \dfrac{L_i(x, \omega_i)}{\mathcal{V}(\omega_i | \Theta(x))} \approx \int_\Omega L_i(x, \omega_i) \ d \omega_i$ 

E-Step:  
    $\Upsilon_k(\omega_n) = \dfrac{\pi_k v(\omega_n | \Theta_k)}{\mathcal{V}(\omega_n | \Theta)}$   

M-Step:  
    $r_k = \sum_n w_n \Upsilon_k (\omega_n) \omega_n$   
    $\bar r_k = \dfrac{||r_k||}{\sum_n w_n \Upsilon_k(\omega_n)}$   

$\hat \mu_k = \dfrac{r_k}{||r_k||}$   
$\hat \kappa_k \approx \dfrac{3 \bar r_k - \bar r_k^3}{1 - \bar r_k^2}$   
$\hat \pi_k = \dfrac{\sum_n w_n \Upsilon_k (\omega_n)}{\sum_j \sum_n w_n \Upsilon_j(\omega_n)}$   
Where:  
    $w_n = \dfrac{\tilde L_i (x_n, \omega_n)}{\bar \Phi(x) p(\omega_n | x_n)}$  
    $\bar \Phi(x) = \dfrac{1}{N} \sum_n \dfrac{\tilde L_i(x_n, \omega_n)}{p(\omega_n | x_n)}$   

Resetting the EM algorithm multiple times is too costly so the splitting/merging method is used to determine how many components to use

### Variance-based split and merge

Helps to escape local optima and select a suitable number of components

$C_m$ measures the loss in approximation quality incurred by merging two components
$C_s$ measures how well the component's distribution model matches the observed data, to detect underfitting

Start with a wEM fit, then a merging step and a splitting step (which includes a partial wEM fit)

$p_{L_i, k}(\omega) = \dfrac{v(\omega | \Theta_k) L_i(x, \omega)}{\mathcal{V}(\omega | \Theta) \Phi(x)}$   
$C_s(k | \Theta) = \pi_k D_{\Chi^2}(p_{L_i, k} || q_{v, k})$  

$\langle C_s(k | \Theta) \rangle = \pi_k ( \dfrac{1}{N \Phi^2} \sum_n \dfrac{v(\omega_n) \tilde L_i^2(x_n, \omega_n)}{\mathcal{V}^2(\omega_n) p(\omega_n)} - 1)$   
$-1$ is inside the $\sum$  

Split the component if $C_s > t_s$ 

$t_s = 0.5$  
$t_m = 0.025$  

After splitting, need to use PCA to initialize 2 new mean directions  
Multiple recursive splits can happen in a single iteration  

$\mathcal{V}(\Theta)$ is current parameters   
$\mathcal{V}(\Theta')$ is parameters after merging    

$v^{-1}(\omega | \mu, \kappa) = \dfrac{1}{v(\omega | \mu, \kappa)} = \dfrac{4 \pi^2 (1 - exp(-2 \kappa))^2}{\kappa^2 exp(-2 \kappa)} v(\omega | -\mu, \kappa)$  

$\pi_k' = \pi_i + \pi_j$

$\kappa_{ij} = || \kappa_i \mu_i + \kappa_j \mu_j ||$   
$\mu_{ij} = \dfrac{\kappa_i \mu_i + \kappa_j \mu_j}{\kappa_{ij}}$  

$v(\Theta_i) \otimes v(\Theta_j) = s_{ij} = \dfrac{\kappa_i \kappa_j (1 - exp(-2 \kappa_{ij})) exp(\kappa_i (\mu_i \cdot \mu_{ij} - 1) + \kappa_j (\mu_j \cdot \mu_{ij} - 1))}{2 \pi \kappa_{ij} (1 - exp(-2 \kappa_i)) (1 - exp(- 2 \kappa_j))}$  

$C_m(i, j | \Theta) = \dfrac{\pi^2_i s_{ii}}{\pi_k'} v(\Theta_{ii}) \otimes v^{-1}(\Theta_k') + \dfrac{2 \pi_i \pi_j s_{ij}}{\pi_k'} v(\Theta_{ij}) \otimes v^{-1}(\Theta_k') + \dfrac{\pi_j^2 s_{jj}}{\pi_k'} v(\Theta_{jj}) \otimes v^{-1}(\Theta_k') - \pi_k'$  

### Batching

No longer are the number of samples doubled between iterations

Use incremental approach that updates the dir dists from small batches of samples  

Uses MAP estimation

$r_k'' = r_k + r_k'$  
$N'' = N + N'$  

## Code

```cpp
#define VMM_MAX_COMPONENTS 32
#define VMM_SPLIT_THRESHOLD 0.5
#define VMM_MERGE_THRESHOLD 0.025

struct VMF
{
    float3 Mu;
    float Kappa; // TODO: Can be compressed into mu
    float Weight;

    float3 SampleMeanDirection;
    float SampleLength;
    float C_split;
}

struct VMM
{
    VMF Vmf[VMM_MAX_COMPONENTS];

    uint NumComponents;
    float TotalFlux;
    uint TotalSampleCount;
};

struct VmmUpdate // Note: Basically equivalent to QuadTreeUpdate, can use same for both
{
    uint VmmIndex; // Gotten from position

    float Flux;
    float2 UV; // Wi compressed

    float3 v[MAX_VMM_COMPONENTS]; // TODO: Might need scratch data buffer
    float V;
};

// wEM Fit
void PropagateFluxIntoVMM(uint vmmIdx)
{
    uint start = PC_GetUpdateStart();
    uint end = PC_GetUpdateEnd();
    float N = end - start;

    VMM vmm = gVmmHeap[vmmIdx];

    // TODO: Currently ignoring all previous data (Maybe that's fine? Flux samples are not preserved like in QuadTrees but maybe quadtrees are wrong?)

    // Store v and V for each update (omega_n)
    for (uint u = start; u < end; u++)
    {
        VmmUpdate update = gUpdates[u];

        vmm.TotalFlux += update.Flux;
        vmm.TotalSampleCount++;

        float v[MAX_VMM_COMPONENTS];
        float V = 0.0f;
        for (uint k = 0; k < vmm.NumComponents; k++)
        {
            float kappa = vmm.Vmf[k].Kappa;
            float3 mu = vmm.Vmf[k].Mu;

            float MdW = dot(mu, update.Wi);
            v[k] = kappa * exp(kappa * (MdW - 1)) / (2 * PI * (1 - exp(-2 * kappa)));

            V += vmm.Vmf[k].Weight * v[k];
        }

        gUpdates[u].v = v;
        gUpdates[u].V = V;
    }

    for (uint k = 0; k < vmm.NumComponents; k++)
    {
        float3 r_k = 0.0f;
        float r_sum = 0.0f;
        float C_split = 0.0f;

        for (uint u = start; u < end; u++)
        {
            VmmUpdate update = gUpdates[u];

            float v = gUpdates[u].v; // TODO: Better variables names than v and V
            float V = gUpdates[u].V;
            float upsilon_k = vmm.Vmf[k].Weight * v / V;

            r_k += update.Flux * upsilon_k * update.Wi;
            r_sum += update.Flux * upsilon_k;

            // TODO: Need (flux * flux) / pdf. Separate PDF from flux? Only should be divided once
            if (FEAT_ADV(GuidingSplit))
                C_split += (v * update.Flux * update.Flux / (V * V)) - 1.0f;
        }

        vmm.Vmf[k].SampleMeanDirection += r_k;
        vmm.Vmf[k].SampleLength += r_sum;
        vmm.Vmf[k].C_split += C_split;
    }

    gVmmHeap[vmmIdx] = vmm;
};

void RebuildVMM(uint vmmIdx)
{
    VMM vmm = gVmmHeap[vmmIdx];

    float r_sums[MAX_VMM_COMPONENTS];
    float r_totalSum = 0.0f;

    for (int k = 0; k < vmm.NumComponents; k++)
    {
        float phi = vmm.TotalFlux / float(vmm.TotalSampleCount);

        float3 r_k = vmm.Vmf[k].SampleMeanDirection / phi;
        float r_sum = vmm.Vmf[k].SampleLength / phi;

        r_sums[k] = r_sum;
        r_totalSum += r_sum;

        float r_bar = length(r_k) / r_sum;
        float r_bar2 = r_bar * r_bar;
        float r_bar3 = r_bar2 * r_bar;

        vmm.Vmf[k].Mu = normalize(r_k);
        vmm.Vmf[k].Kappa = (3 * r_bar - r_bar3) / (1 - r_bar2);
    }

    for (uint k = 0; k < vmm.MaxComponents; k++)
    {
        vmm.Vmf[k].Weight = r_sums[k] / r_totalSum;
    }

    gVmmHeap[vmmIdx] = vmm;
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

void MergeVMM(uint vmmIdx)
{
    VMM vmm = gVmmHeap[vmmIdx];

    uint failsafeIterationIdx = 0;

    for (int i = 0; i < vmm.NumComponents; i++)
    {
        float3 mu_i = vmm.Vmf[i].Mu;
        float kappa_i = vmm.Vmf[i].Kappa;
        float pi_i = vmm.Vmf[i].Weight;

        for (int j = i+1; j < vmm.NumComponents; j++)
        {
            if (failsafeIterationIdx > MAX_VMM_MERGE_ITERATIONS)
                return; // TODO: Throw exception
            failsafeIterationIdx++;

            float3 mu_j = vmm.Vmf[j].Mu;
            float kappa_j = vmm.Vmf[j].Kappa;
            float pi_j = vmm.Vmf[j].Weight;
            float pi_k = pi_i + pi_j;

            float3 mu_k = ?;
            float kappa_k = ?;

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
                vmm.Vmf[i].Mu = mu_k;
                vmm.Vmf[i].Kappa = kappa_k;
                vmm.Vmf[i].Weight = pi_k;
                vmm.Vmf[i].C_split = 0.0f; // If it just merged, it should never need to split anyways

                for (int shift = j+1; shift < vmm.NumComponents; shift++)
                {
                    vmm.Vmf[shift-1] = vmm.Vmf[shift];
                }
                vmm.NumComponents--;

                i = 0;
                j = 0;
            }
        }
    }

    gVmmHeap[vmmIdx] = vmm;
}

void SplitVMM(uint vmmIdx)
{
    VMM vmm = gVmmHeap[vmmIdx];

    for (int k = 0; k < vmm.NumComponents; k++)
    {
        float phi = vmm.TotalFlux / float(vmm.TotalSampleCount);

        float C_split = vmm.Vmf[k].Weight * vmm.Vmf[k].C_split / (phi * vmm.TotalFlux);

        if (C_split > VMM_SPLIT_THRESHOLD)
        {
            // TODO: Use PCA to determine new mean directions
            // See Appendix A.4

            // TODO: Should be doing something regarding partial wEM ? (Maybe need to recompute C_split after each split using all updates (NOT POSSIBLE))
            
            k--; // Iterate through both children again for further splits (How do I split up C_split?)
            continue;
        }
    }

    gVmmHeap[vmmIdx] = vmm;
}

float3 SampleVMF(float3 mu, float kappa)
{
    // TODO: Find code
}

float3 SampleVMM(VMM vmm)
{
    // Build CDF over components, importance sample, SampleVMF()
}

? MultiplyVmfLobes(?)
{
    // See code in volume appendix
}

void SubdivideVmmSpatially(uint vmmIdx)
{
    // Whenever spatial leaf is subdivided into children
    // New VMM has 1/4 the amount of r_k and TotalSampleCount 
    // TODO: Also reduce r_sum and TotalFlux? Probably
}

// TODO: Parallax
// TODO: NEE support (Burn in phase?)
// TODO: Incremental system (No longer needs exponentially more samples each iteration)
```

## vMF in ReSTIR-PG