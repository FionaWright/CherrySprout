#ifndef H_CBVS_H
#define H_CBVS_H

#include "Utils/HlslGlue.h"

#include "Scene/Animation.h"

struct CbvPathTracingSettings
{
    hlsl::float4x4 InvP;

    hlsl::float4x4 InvV;

    hlsl::float3 CameraPositionWorld;
    hlsl::uint MaxRayDepth;

    hlsl::uint RussianRouletteMinBounces;
    hlsl::uint SPP;
    hlsl::uint FrameIdx;
    hlsl::uint IsPathGuidingUpdatesEnabled;

    float DofFocalDist;
    float DofLensRadius;
    hlsl::float2 TexelSize;

    hlsl::float3 DirLightDirection;
    float DirLightCosAngularRadius;

    hlsl::float3 DirLightColor;
    float DirLightIntensity;

    hlsl::uint2 FrameDimensions;
    float FireflyThreshold;
    hlsl::uint MaxShadowRayDepth;

    int TransientLightIdx;
    float TransientDistanceSinceStart;
    float TransientPulseDistance;
    hlsl::uint DirectNumSamples;

    hlsl::uint Seed;
    hlsl::uint LsdBasePunctuals;
    hlsl::uint LsdBaseEmissives;
    hlsl::uint LsdCount;

    float NearPlane;
    float FarPlane;
    hlsl::float2 JitterPerFrame;

    float GuidingAlpha;
};

struct CbvRestirSettings
{
    hlsl::uint SpatialEnabled;
    hlsl::uint GenCandidatesCount;
    hlsl::uint SpatialNumSamples;
    float SpatialRadius;

    hlsl::uint TemporalConfidenceCapDI;
    hlsl::uint TemporalConfidenceCapGI;
    hlsl::uint TemporalConfidenceCapPT;

    hlsl::uint SpatialConfidenceCapDI;
    hlsl::uint SpatialConfidenceCapGI;
    hlsl::uint SpatialConfidenceCapPT;

    float TemporalNormalDivThreshold;
    float SpatialNormalDivThreshold;
    float TemporalDepthDivThreshold;
    float SpatialDepthDivThreshold;

    hlsl::uint TemporalEnabled; // TODO: Could be flags
    hlsl::float3 p;
};

struct CbvPanoToEA
{
    hlsl::uint2 OutputDimensions;
    hlsl::uint2 InputDimensions;

    float Rotation;
    float p[3];
};

struct CbvPanoToCM
{
    hlsl::uint OutputWidth;
    hlsl::uint2 InputDimensions;
    float Rotation;
};

struct CbvGammaCorrect
{
    hlsl::uint2 Dimensions;
    hlsl::uint IsToSrgb;
    float p;
};

struct CbvMatrices_MVP
{
    hlsl::float4x4 M, MTI, V, P;
};

struct CbvMatrices_MVP_Lean
{
    hlsl::float4x4 M, V, P;
};

struct CbvMatrices_M
{
    hlsl::float4x4 M, MTI;
};

struct CbvMatrices_VP
{
    hlsl::float4x4 V, P, PrevV;
};

struct CbvColor
{
    hlsl::float4 Color;
};

enum class RasterFlags : hlsl::uint
{
    eNone = 0,

    eEnvironmentMap = 1 << 0,
    ePunctualLights = 1 << 1,
    eDirectionalLight = 1 << 2,
    eShadowMaps = 1 << 3,
    eAmbient = 1 << 4,
    eAmbientOcclusion = 1 << 5,
    eRayTracedDI = 1 << 6,
    eRayTracedGI = 1 << 7,
};

inline bool RasterFlagGet(const RasterFlags flags, const RasterFlags flag)
{
    return (hlsl::uint)flags & (hlsl::uint)flag;
}

inline void RasterFlagSet(GLUE_INOUT(RasterFlags) flags, const RasterFlags flag, const bool state)
{
    hlsl::uint flagsU = (hlsl::uint)flags;

    if (state)
        flagsU |= ((hlsl::uint)flag);
    else if (RasterFlagGet(flags, flag))
        flagsU &= ~((hlsl::uint)flag);

    flags = (RasterFlags)flagsU;
}

struct CbvForward
{
    hlsl::float4x4 InvP;
    hlsl::float4x4 InvV;

    hlsl::float3 DirLightDir;
    hlsl::uint MaxCubemapMipMaps;

    hlsl::uint FrameIdx;
    hlsl::float3 CameraPosition;

    RasterFlags Flags;
    hlsl::float2 TexelSize;
    float NearPlane;

    float FarPlane;
    hlsl::float2 JitterPerFrame;
    float p;
};

struct CbvMipMapCubemap
{
    hlsl::uint2 FaceResolution;
    float Roughness;
    float p;
};

struct CbvForward_PerInstance
{
    hlsl::float4x4 M, MTI;

    hlsl::uint MaterialIdx;
    float ScaleY;
    hlsl::float2 p;
};

struct CbvShadowMap_PerInstance
{
    hlsl::float4x4 M, V, P;

    hlsl::uint MaterialIdx;
    hlsl::float3 PointLightPosition;

    float FarPlane;
    hlsl::float3 p;
};

#define SHADOW_MAP_MAX_CASCADES 1 // TODO
struct CbvShadowMapSample
{
    hlsl::float4x4 ShadowMatrices[SHADOW_MAP_MAX_CASCADES];

    hlsl::float2 TexelSize;
    hlsl::uint CascadeCount;
    float PcfRadius;

    hlsl::float4 CascadeDistances;

    float NormalBiasDistant;
    float NormalBiasPoint;
    float BiasDepthDistant;
    float BiasDepthPoint;

    hlsl::uint PcfSampleCount;
    hlsl::float3 p;

#define POISSON_DISC_COUNT 8
    hlsl::float4 PoissonDisc[POISSON_DISC_COUNT];
};

struct CbvGBufferPrePass_PerInstance
{
    hlsl::uint InstanceIdx;
    hlsl::float2 TexelSize;
    float p;
};

struct CbvLSD
{
    float EnvMapTotalLuminance;
    float PunctualTotalLuminance;
    float EmissiveTotalLuminance;
    hlsl::uint PunctualCount;

    hlsl::uint EmissiveCount;
    hlsl::float3 p;
};

struct CbvPathTracingDebugSettings
{
    hlsl::uint2 ChosenPixelCoords;
    hlsl::uint OutputColorIdx;
    hlsl::uint OutputColorRemapIdx;

    int ChosenRayDepth;
    float ScaleIntensityGlobal;

    float ScaleIntensityDirect;
    float ScaleIntensityIndirect;

    float ScaleIntensityPunctual;
    float ScaleIntensityEnvMap;
    float ScaleIntensityEmission;

    float ScaleIntensityPoint;
    float ScaleIntensityDistant;
    float ScaleIntensitySpot;
    float ScaleIntensityRect;
    float ScalePointLightRadius;

    float ScaleF;
    float ScaleD;
    float ScaleG;
    float ScaleDiffuse;

    float ScaleSpecular;
    float ScaleReflect;
    float ScaleRefract;
    int ForcedLightIndex;

    hlsl::uint FeatFlagsCoreQS;
    hlsl::uint FeatFlagsAdvQS;
    hlsl::uint FeatFlagsDbgQS;
    float FixedMisNee;
};

struct CbvSprJacobi
{
    hlsl::uint PrimalWidth;
    hlsl::uint PrimalHeight;
    float Alpha;
};

enum TextureConvertMode : hlsl::uint
{
    eNormalChannels2To3,
    eOgmSplit,
    eOrmSplit
};

struct CbvTextureConvert
{
    TextureConvertMode Mode;
    hlsl::float3 p;
};

struct CbvEmissivePdf
{
    hlsl::uint NumEmissiveInstances;
    float p[3];
};

struct CbvPostProcessing
{
    float ToneMapWhitePoint;
    float Exposure;
    float BloomBlendFraction;
    hlsl::uint PostProcessingEnabled;
};

struct CbvSkinning
{
    AnimationType AnimType;
    hlsl::uint MegaBufferVertexOffset;
    hlsl::uint MegaBufferVertexCount;
    hlsl::uint MegaBufferBonesOffset;
};

struct CbvFilterBoxAndGauss
{
    hlsl::float2 TexelSize;
    int Radius;      // box radius (e.g. 1 = 3x3, 2 = 5x5)
    float p;
};

struct CbvFilterATrous
{
    hlsl::float4x4 InvV;
    hlsl::float4x4 InvP;

    hlsl::uint StepWidth;
    float PhiC;
    float PhiN;
    float PhiP;
};

struct CbvFilterBloom
{
    float Radius;
    hlsl::float3 p;
};

struct CbvAO
{
    hlsl::float4x4 InvP;
    hlsl::float4x4 InvV;
    hlsl::float4x4 P;
    hlsl::float4x4 V;

    hlsl::uint NumPhiSamples;
    hlsl::uint NumHemiSamples;
    float HemiRadius;
    hlsl::uint FrameIdx;
};

struct CbvQuadTree
{
    hlsl::uint QuadTreeIdx;
    hlsl::uint HeapNodeCount;
    hlsl::float2 p;
};

#endif