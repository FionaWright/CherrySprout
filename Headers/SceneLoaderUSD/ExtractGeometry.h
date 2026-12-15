#ifndef H_EXTRACT_GEOMETRY_H
#define H_EXTRACT_GEOMETRY_H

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

#include "Importer.h"
#include "SceneLoaderUSD.h"
#include "ExtractAnimation.h"

#define VERTEX_DEDUPLICATION_ENABLED 1

namespace SceneLoaderUSD
{
    struct VertexHasher
    {
        size_t operator()(const Vertex& v) const
        {
            size_t h = 0;

            auto hashCombine = [&](const size_t value)
            {
                h ^= value + 0x9e3779b9 + (h << 6) + (h >> 2);
            };

            hashCombine(std::hash<float>{}(v.Position.x));
            hashCombine(std::hash<float>{}(v.Position.y));
            hashCombine(std::hash<float>{}(v.Position.z));

            hashCombine(std::hash<float>{}(v.Normal.x));
            hashCombine(std::hash<float>{}(v.Normal.y));
            hashCombine(std::hash<float>{}(v.Normal.z));

            hashCombine(std::hash<float>{}(v.UV.x));
            hashCombine(std::hash<float>{}(v.UV.y));

            return h;
        }
    };

    struct FaceInfo
    {
        size_t faceIdx = 0;
        std::vector<uint32_t> faceIndices;
    };

    inline void ExtractSubMeshIndices(const pxr::UsdGeomSubset& subset, const std::vector<FaceInfo>& faceInfos, std::vector<uint32_t>& indices)
    {
        pxr::VtIntArray faces;
        subset.GetIndicesAttr().Get(&faces);

        const std::unordered_set subsetFaces(faces.begin(), faces.end());

        for (const auto& faceInfo : faceInfos)
        {
            const size_t vertexCount = faceInfo.faceIndices.size();

            if (!subsetFaces.contains(static_cast<int>(faceInfo.faceIdx)))
                continue;

            for (int i = 0; i < vertexCount; ++i)
            {
                indices.emplace_back(faceInfo.faceIndices[i]);
            }
        }
    }

    #define DEFAULT_FALLBACK_MATERIAL_IDX 0

    static bool TryExtractBoundMaterialIdx(const pxr::UsdPrim& prim,
                                           const std::unordered_map<std::string, size_t>& matPathToIdxMap, int& matIdx, std::string& materialDebugName)
    {
        pxr::UsdShadeMaterial boundMat;

        if (prim.HasAPI<pxr::UsdShadeMaterialBindingAPI>())
        {
            boundMat = pxr::UsdShadeMaterialBindingAPI(prim).ComputeBoundMaterial(pxr::UsdShadeTokens->full);
        }

        if (!boundMat)
        {
            const pxr::UsdRelationship relationship = prim.GetRelationship(pxr::TfToken("material:binding"));

            if (relationship)
            {
                pxr::SdfPathVector targets;
                relationship.GetTargets(&targets);
                if (!targets.empty())
                {
                    const pxr::UsdPrim primMat = prim.GetStage()->GetPrimAtPath(targets[0]);
                    if (primMat)
                        boundMat = pxr::UsdShadeMaterial(primMat);
                }
            }
        }

        if (boundMat)
        {
            const std::string& path = boundMat.GetPrim().GetPath().GetString();
            const auto it = matPathToIdxMap.find(path);
            if (it != matPathToIdxMap.end())
            {
                materialDebugName = path.substr(path.find_last_of("/\\") + 1);
                matIdx = static_cast<int>(it->second);
                return true;
            }
        }

        matIdx = DEFAULT_FALLBACK_MATERIAL_IDX;
        return false;
    }

    struct ExtractedBuffers
    {
        std::vector<Vertex> Vertices;
        std::vector<std::vector<uint32_t>> Indices2D;
        std::vector<int> MaterialIndices;
        std::vector<VertexBoneWeights> BoneWeights;
        float BoundingSphereRadius;
        pxr::GfVec3f MinBounds;
        pxr::GfVec3f MaxBounds;
    };

    inline ExtractedBuffers ExtractGeometry(const pxr::UsdPrim& prim, const std::unordered_map<std::string, size_t>& matPathToIdxMap, const bool flip, std::string& materialDebugName)
    {
        ExtractedBuffers buffers;

        std::vector<VertexBoneWeights> extractedBoneWeights;
        ExtractBoneWeights(prim, extractedBoneWeights);
        const bool isAnimated = extractedBoneWeights.size() > 0;

        pxr::UsdGeomMesh mesh(prim);

        std::vector<pxr::UsdGeomSubset> subsets = pxr::UsdGeomSubset::GetGeomSubsets(mesh, pxr::UsdGeomTokens->face);
        const bool containsSubmeshes = !subsets.empty();

        pxr::VtArray<pxr::GfVec3f> points;
        mesh.GetPointsAttr().Get(&points);

        pxr::VtArray<int> faceVertexCounts;
        mesh.GetFaceVertexCountsAttr().Get(&faceVertexCounts);

        pxr::VtArray<int> faceVertexIndices;
        mesh.GetFaceVertexIndicesAttr().Get(&faceVertexIndices);

        pxr::VtArray<pxr::GfVec3f> normals;
        mesh.GetNormalsAttr().Get(&normals);
        pxr::TfToken normalsInterp = mesh.GetNormalsInterpolation();

        pxr::UsdGeomPrimvarsAPI primvarsAPI(prim);
        pxr::UsdGeomPrimvar stPrimvar = primvarsAPI.GetPrimvar(pxr::TfToken("st"));

        pxr::VtArray<pxr::GfVec2f> uvs;
        pxr::VtArray<int> uvIndices;
        pxr::TfToken uvInterp;
        bool hasUV = false;

        if (stPrimvar && stPrimvar.IsDefined())
        {
            stPrimvar.Get(&uvs, pxr::UsdTimeCode::Default());
            stPrimvar.GetIndices(&uvIndices, pxr::UsdTimeCode::Default());
            if (uvIndices.empty())
            {
                pxr::UsdTimeCode timeCode(0.0);
                stPrimvar.GetIndices(&uvIndices, timeCode);
            }
            uvInterp = stPrimvar.GetInterpolation();
            hasUV = !uvs.empty();
        }

        buffers.BoundingSphereRadius = -1.0f;
        buffers.MinBounds = pxr::GfVec3f(INFINITY);
        buffers.MaxBounds = pxr::GfVec3f(-INFINITY);

        struct PxrVertex
        {
            pxr::GfVec3f Position;
            pxr::GfVec3f Normal;
            pxr::GfVec2f UV;
        };

        std::vector<pxr::GfVec3d> sumNormals(points.size(), pxr::GfVec3d(0, 0, 0));
        std::vector<bool> hasExplicitNormals(points.size(), false);

        const size_t maxVertexCount = faceVertexIndices.size(); // Assuming all faces are quads
        std::vector<PxrVertex> pxrVertices(maxVertexCount);

        std::vector<uint32_t> indices;
        indices.reserve(maxVertexCount);

        std::vector<FaceInfo> faceInfos;
        faceInfos.reserve(faceVertexCounts.size() * 3);

        const int normalsCount = static_cast<int>(normals.size());

        int currVertexIndex = 0;

        for (size_t faceIdx = 0; faceIdx < faceVertexCounts.size(); ++faceIdx)
        {
            const int verticesInFace = faceVertexCounts[faceIdx];

            for (int v = 0; v < verticesInFace; ++v)
            {
                const int pvIdx = currVertexIndex + v;
                const int ptIdx = faceVertexIndices[pvIdx];

                pxrVertices.at(pvIdx).Position = points[ptIdx];

                if (hasUV)
                {
                    int uvIdx = -1;
                    if (uvInterp == pxr::UsdGeomTokens->faceVarying)
                    {
                        uvIdx = uvIndices.empty() ? pvIdx : uvIndices[pvIdx];
                    }
                    else if (uvInterp == pxr::UsdGeomTokens->vertex ||
                             uvInterp == pxr::UsdGeomTokens->varying)
                    {
                        uvIdx = uvIndices.empty() ? ptIdx : uvIndices[ptIdx];
                    }
                    else if (uvInterp == pxr::UsdGeomTokens->uniform)
                    {
                        uvIdx = uvIndices.empty() ? faceIdx : uvIndices[faceIdx];
                    }
                    else if (uvInterp == pxr::UsdGeomTokens->constant)
                    {
                        uvIdx = uvIndices.empty() ? 0 : uvIndices[0];
                    }

                    if (uvIdx >= 0 && uvIdx < uvs.size())
                        pxrVertices.at(pvIdx).UV = uvs[uvIdx];
                }

                if (!normals.empty() && normalsInterp == pxr::UsdGeomTokens->faceVarying)
                {
                    if (pvIdx < normalsCount)
                    {
                        pxrVertices.at(pvIdx).Normal = normals[pvIdx];
                        hasExplicitNormals.at(ptIdx) = true;
                    }
                }
                else if (!normals.empty() && (normalsInterp == pxr::UsdGeomTokens->vertex || normalsInterp ==
                    pxr::UsdGeomTokens->varying))
                {
                    if (ptIdx < normalsCount)
                    {
                        pxrVertices.at(pvIdx).Normal = normals[ptIdx];
                        hasExplicitNormals.at(ptIdx) = true;
                    }
                }
            }

            const int v0 = currVertexIndex + 0;
            const int v1 = currVertexIndex + 1;
            const int v2 = currVertexIndex + 2;

            pxr::GfVec3f e1 = pxrVertices[v1].Position - pxrVertices[v0].Position;
            pxr::GfVec3f e2 = pxrVertices[v2].Position - pxrVertices[v0].Position;
            pxr::GfVec3d faceN = pxr::GfCross(e1, e2);

            if (flip)
                faceN = -faceN;

            for (int v = 0; v < verticesInFace; ++v)
            {
                const int pvIdx = currVertexIndex + v;
                const int ptIdx = faceVertexIndices[pvIdx];
                if (!hasExplicitNormals.at(ptIdx))
                {
                    sumNormals.at(ptIdx) += faceN;
                }
            }

            currVertexIndex += verticesInFace;
        }

        currVertexIndex = 0;

        std::unordered_map<Vertex, uint32_t, VertexHasher> vertexLookup;
        vertexLookup.reserve(maxVertexCount);

        size_t faceIdx = 0;

        for (const int& verticesInFace : faceVertexCounts)
        {
            for (int v = 1; v + 1 < verticesInFace; ++v)
            {
                bool flipWinding = !flip; // TODO
                int v1 = flipWinding ? v + 1 : v;
                int v2 = flipWinding ? v : v + 1;

                FaceInfo faceInfo;
                faceInfo.faceIdx = faceIdx;

                for (int vi : {0, v1, v2})
                {
                    const int pvIdx = currVertexIndex + vi;
                    const int ptIdx = faceVertexIndices[pvIdx];

                    const PxrVertex pxrv = pxrVertices.at(pvIdx);

                    float radius = pxrv.Position.GetLength();
                    buffers.BoundingSphereRadius = std::max(buffers.BoundingSphereRadius, radius);
                    for (uint32_t c = 0; c < 3; ++c)
                    {
                        buffers.MinBounds[c] = std::min(buffers.MinBounds[c], pxrv.Position[c]);
                        buffers.MaxBounds[c] = std::max(buffers.MaxBounds[c], pxrv.Position[c]);
                    }

                    Vertex vertex;
                    memcpy(&vertex.Position, &pxrv.Position, sizeof(float) * 3);
                    memcpy(&vertex.UV, &pxrv.UV, sizeof(float) * 2);

                    pxr::GfVec3d N;
                    if (hasExplicitNormals.at(ptIdx))
                    {
                        N = pxrv.Normal;
                    }
                    else
                    {
                        N = sumNormals.at(ptIdx);
                    }
                    N.Normalize();

                    vertex.Normal = {(float)N[0], (float)N[1], (float)N[2]};

#if VERTEX_DEDUPLICATION_ENABLED
                    auto it = vertexLookup.find(vertex);
                    if (it != vertexLookup.end())
                    {
                        if (containsSubmeshes)
                            faceInfo.faceIndices.emplace_back(it->second);
                        else
                            indices.emplace_back(it->second);
                        continue;
                    }
#endif

                    const uint32_t newIndex = static_cast<uint32_t>(buffers.Vertices.size());

                    buffers.Vertices.emplace_back(vertex);
                    vertexLookup.emplace(vertex, newIndex);

                    if (isAnimated)
                    {
                        if (ptIdx >= extractedBoneWeights.size())
                        {
                            VertexBoneWeights dummyWeights;
                            for (uint32_t bw = 0; bw < MAX_BONE_WEIGHTS_PER_VERTEX; bw++)
                            {
                                dummyWeights.BoneIndices[bw] = UINT_MAX;
                                dummyWeights.BoneWeights[bw] = -1;
                            }
                            buffers.BoneWeights.emplace_back(dummyWeights);
                        }
                        else
                            buffers.BoneWeights.emplace_back(extractedBoneWeights[ptIdx]);
                    }

                    if (containsSubmeshes)
                        faceInfo.faceIndices.emplace_back(newIndex);
                    else
                        indices.emplace_back(newIndex);
                }

                if (containsSubmeshes)
                    faceInfos.emplace_back(std::move(faceInfo));
            }

            faceIdx++;
            currVertexIndex += verticesInFace;
        }

        if (containsSubmeshes)
        {
            for (const auto& subset : subsets)
            {
                buffers.Indices2D.emplace_back();
                ExtractSubMeshIndices(subset, faceInfos, buffers.Indices2D.back());

                int matIdx;
                TryExtractBoundMaterialIdx(subset.GetPrim(), matPathToIdxMap, matIdx, materialDebugName);
                buffers.MaterialIndices.emplace_back(matIdx);
            }
        }
        else
        {
            buffers.Indices2D.emplace_back(indices);

            int matIdx;
            TryExtractBoundMaterialIdx(prim, matPathToIdxMap, matIdx, materialDebugName);
            buffers.MaterialIndices.emplace_back(matIdx);
        }

        return buffers;
    }
}

#endif