//
// Created by fionaw on 30/05/2026.
//

#ifndef CHERRYSPROUT_IMPORTER_H
#define CHERRYSPROUT_IMPORTER_H

#pragma warning(push)
#pragma warning(disable : 4244 4305 4996 4267 4003)

#include "pxr/usd/usd/stage.h"
#include "pxr/usd/usd/primRange.h"
#include "pxr/usd/usdGeom/mesh.h"
#include "pxr/usd/usdGeom/xformCache.h"
#include "pxr/usd/usdGeom/primvarsAPI.h"
#include "pxr/usd/usdGeom/primvar.h"
#include "pxr/usd/usdGeom/pointInstancer.h"
#include "pxr/usd/usdGeom/metrics.h"
#include "pxr/usd/usdLux/lightAPI.h"
#include "pxr/usd/usdLux/distantLight.h"
#include "pxr/usd/usdShade/shader.h"
#include "pxr/usd/usdShade/tokens.h"
#include "pxr/usd/usdShade/material.h"
#include "pxr/usd/usdShade/materialBindingAPI.h"
#include "pxr/base/gf/matrix4d.h"
#include "pxr/base/gf/matrix4f.h"
#include "pxr/base/gf/rotation.h"
#include "pxr/base/gf/vec3f.h"
#include "pxr/base/tf/token.h"
#include "pxr/usd/sdf/assetPath.h"
#include <pxr/usd/usdSkel/cache.h>
#include <pxr/usd/usdSkel/root.h>
#include <pxr/usd/usdSkel/skeleton.h>
#include <pxr/usd/usdSkel/animation.h>
#include <pxr/usd/usdSkel/bindingAPI.h>

#pragma warning(pop)

#include <string>
#include <unordered_map>
#include <vector>

#include "SceneLoaderUSD.h"
#include "Scene/Animation.h"
#include "Scene/Material.h"
#include "Scene/PunctualLight.h"
#include "Scene/Vertex.h"

namespace SceneLoaderUSD
{
    struct ImporterObject
    {
        std::string Name = "Unnamed Object";

        std::vector<Vertex> Vertices;
        std::vector<VertexBoneWeights> BoneWeights;
        std::vector<uint32_t> Indices;

        float M[16];
        int MaterialIndex = -1;
        int SkeletonIndex = -1;

        float BoundingSphereRadius = -1.0f;
        pxr::GfVec3f MinBounds;
        pxr::GfVec3f MaxBounds;
    };

    struct ImporterSkeleton
    {
        uint32_t AnimationClipOffset;
        uint32_t AnimationClipCount;

        std::vector<BoneInfo> BoneInfos;
        std::vector<uint32_t> BoneRemapToSorted;
    };

    struct ImporterContext
    {
        std::vector<ImporterObject> Objects;
        std::vector<Material> Materials;
        std::vector<PunctualLight> PunctualLights;
        std::vector<KeyFrame> KeyFrames;
        std::vector<AnimationClip> AnimationClips;
        std::vector<ImporterSkeleton> Skeletons;
        std::vector<const wchar_t*> TextureFilePaths;
    };

    ImporterContext Import(SceneLoaderConfig* config);
}


#endif //CHERRYSPROUT_IMPORTER_H