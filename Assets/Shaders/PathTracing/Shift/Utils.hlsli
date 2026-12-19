#ifndef H_GDPT_UTILS_H
#define H_GDPT_UTILS_H

#include "PathTracing/Shift/Structs.h"

void AddVertex(
    inout PathVertexList vList,
    PathVertexInfo vInfo)
{
    DBG_ASSERT_LT(vList.NumVertices, MAX_RAY_DEPTH_SHIFT-1, MAX_RAY_DEPTH_SHIFT_ID);
    if (vList.NumVertices >= MAX_RAY_DEPTH_SHIFT-1)
        return;

    vList.Array[vList.NumVertices] = vInfo;
    vList.NumVertices++;

    DBG_PATH_DUMP_PATH_VERTEX_INFO(vInfo);
}

void AddVertexEnvMap(
    inout PathVertexList vList,
    float3 beta,
    float3 contrib,
    float mis_nee,
    float pdf_nee)
{
    DBG_ASSERT_LT(vList.NumVertices, MAX_RAY_DEPTH_SHIFT-1, MAX_RAY_DEPTH_SHIFT_ID);
    if (vList.NumVertices >= MAX_RAY_DEPTH_SHIFT-1)
        return;

    PathVertexInfo vInfo = (PathVertexInfo)0;
    vInfo.Type = VertexType::eEnvironment;
    vInfo.DirectContribution = contrib;
    vInfo.MIS_NEE = mis_nee;
    vInfo.PDF_NEE = pdf_nee;
    vInfo.InitialBeta = beta;

    AddVertex(vList, vInfo);
}

void AddVertexEmissive(
    inout PathVertexList vList,
    float3 beta,
    float3 emission,
    float pdf_nee,
    float mis_nee,
    float3 hitPos,
    float3 Ng_ff,
    float roughness)
{
    DBG_ASSERT_LT(vList.NumVertices, MAX_RAY_DEPTH_SHIFT-1, MAX_RAY_DEPTH_SHIFT_ID);
    if (vList.NumVertices >= MAX_RAY_DEPTH_SHIFT-1)
        return;

    PathVertexInfo vInfo = (PathVertexInfo)0;
    vInfo.Type = VertexType::eEmission;
    vInfo.DirectContribution = emission;
    vInfo.PDF_NEE = pdf_nee;
    vInfo.MIS_NEE = mis_nee;
    vInfo.Position = hitPos;
    vInfo.Ng_ff = Ng_ff;
    vInfo.Roughness = roughness;
    vInfo.InitialBeta = beta;

    AddVertex(vList, vInfo);
}

#endif