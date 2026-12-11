#ifndef H_GET_HIT_INFO_H
#define H_GET_HIT_INFO_H

#include "Utils/Math/ShadingFrame.h"
#include "Utils/HlslUtils.hlsli"
#include "PathTracing/FeatFlags/FeatFlags.hlsli"
#include "PathTracing/Debug/Internal/OutputColorMacros.hlsli"
#include "PathTracing/Utils.hlsli"

#include "Utils/Debug/Palette.h"

#include "PathTracing/Structs.h"
#include "PathTracing/HitInfo/ExtractUtils.hlsli"
#include "PathTracing/HitInfo/ApplyMaterialTextures.hlsli"

void GetHitInfo(inout RayQuery<RAY_FLAGS> q, out HitInfo hitInfo)
{
    hitInfo.IsEntering = q.CommittedTriangleFrontFace() == 0;
    hitInfo.RayT = q.CommittedRayT();
    hitInfo.HitPos = q.WorldRayOrigin() + q.WorldRayDirection() * hitInfo.RayT;

    uint instanceIdx = q.CommittedInstanceIndex();

    InstanceData instance = gMegaBufferInstanceData[instanceIdx];

    if (FEAT_DBG(NaNTests))
    {
        if (instance.MaterialIndex == -1)
        {
            hitInfo.Ns_ff = NAN;
            hitInfo.Mat.Albedo = NAN;
            return;
        }
    }

    hitInfo.Mat = gMegaBufferMaterials[instance.MaterialIndex];

    float3 Ng, Ns;
    float2 uv;
    float triangleArea = NAN;
    ExtractInterpolatedAttributes(q, instance, Ns, Ng, uv, triangleArea);

    if (FEAT_DBG(GeometricNormalOnly))
        Ns = Ng;

    hitInfo.UV = uv;

    ApplyNormalMap(hitInfo.UV, hitInfo.Mat.TexIdxNormal, Ns);

    hitInfo.Ng = Ng;
    hitInfo.Ng_ff = hitInfo.IsEntering ? Ng : -Ng;
    hitInfo.Ns_ff = hitInfo.IsEntering ? Ns : -Ns;
    hitInfo.SFrame = CreateShadingFrame(hitInfo.Ns_ff);

    hitInfo.HitPosBiased = hitInfo.HitPos + hitInfo.Ng_ff * EPSILON;

    ApplyMaterialTextures(hitInfo);

    if (FEAT_CORE(NEE))
    {
        hitInfo.InstanceIdx = instanceIdx;
        hitInfo.PrimitiveCount = instance.MegaBufferCountIndex / 3;
        hitInfo.TriangleArea = triangleArea;
    }

    // Debug
    {
        if (FEAT_DBG(Checkerboard))
        {
            uint2 uvQuant = uint2(uv * 100);
            hitInfo.Mat.Albedo.xyz = ((uvQuant.x + uvQuant.y) % 2 == 0) ? 1.0f : 0.0f;
        }

        if (FEAT_DBG(FurnaceTestHHE))
        {
            hitInfo.Mat.Albedo.xyz = 1.0f;
            hitInfo.Emission = 0.0f;
        }

        if (FEAT_DBG(FurnaceTestHDR))
        {
            hitInfo.Mat.Albedo.xyz = 0.0f;
            hitInfo.Emission = 1.0f;
        }

        DBG_OUTPUT3(hitInfo.HitPos,                                                           Hit_Position);
        DBG_OUTPUT3(Palette(instanceIdx),                                                     Hit_InstanceIdx);
        DBG_OUTPUT3(Palette(instance.MaterialIndex),                                          Hit_MaterialIdx);
        DBG_OUTPUT3(Ns,                                                                       Hit_Normals);
        DBG_OUTPUT3(hitInfo.Ns_ff,                                                            Hit_NormalShadedFF);
        DBG_OUTPUT3(Ng,                                                                       Hit_NormalGeometric);
        DBG_OUTPUT3(hitInfo.Ng_ff,                                                            Hit_NormalGeometricFF);
        DBG_OUTPUT3(hitInfo.SFrame.T,                                                         Hit_Tangent);
        DBG_OUTPUT3(hitInfo.SFrame.B,                                                         Hit_Bitangent);
        DBG_OUTPUT2(hitInfo.UV,                                                               Hit_UV);
        DBG_OUTPUT1(hitInfo.IsEntering,                                                       Hit_IsEntering);
        DBG_OUTPUT1(hitInfo.RayT,                                                             Hit_RayT);

        DBG_OUTPUT3(SampleSceneTexture3(hitInfo.UV, hitInfo.Mat.TexIdxAlbedo, NAN),                     Tex_Albedo);
        DBG_OUTPUT3(SampleSceneTexture3(hitInfo.UV, hitInfo.Mat.TexIdxNormal, NAN),                     Tex_Normal);
        DBG_OUTPUT3(SampleSceneTexture3(hitInfo.UV, hitInfo.Mat.TexIdxEmissive, NAN),                   Tex_Emissive);
        DBG_OUTPUT1(SampleSceneTexture1(hitInfo.UV, hitInfo.Mat.TexIdxRoughness, NAN),                  Tex_Roughness);
        DBG_OUTPUT1(SampleSceneTexture1(hitInfo.UV, hitInfo.Mat.TexIdxMetallic, NAN),                   Tex_Metallic);

        DBG_OUTPUT3(hitInfo.Mat.Albedo.rgb,                                                   Mat_Albedo);
        DBG_OUTPUT1(hitInfo.Mat.Albedo.a,                                                     Mat_Opacity);
        DBG_OUTPUT1(hitInfo.Mat.EmissiveStrength,                                             Mat_EmissiveStrength);
        DBG_OUTPUT3(hitInfo.Mat.EmissiveColor,                                                Mat_EmissiveColor);
        DBG_OUTPUT3(hitInfo.Emission,                                                         Mat_Emission);
        DBG_OUTPUT1(hitInfo.Mat.TransmissionFactor,                                           Mat_TransmissionFactor);
        DBG_OUTPUT3(hitInfo.Mat.TransmissionColor,                                            Mat_TransmissionColor);
        DBG_OUTPUT1(hitInfo.Mat.Roughness,                                                    Mat_Roughness);
        DBG_OUTPUT1(hitInfo.Mat.Metallic,                                                     Mat_Metallic);
        DBG_OUTPUT1(hitInfo.Mat.SpecularFactor,                                               Mat_SpecularFactor);
        DBG_OUTPUT1(hitInfo.Mat.AnisoStrength,                                                Mat_AnisoStrength);
        DBG_OUTPUT1(hitInfo.Mat.IOR_N,                                                        Mat_IorN);
    }
}

#endif