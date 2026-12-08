#include "System/pch.h"
#include "Render/GuidingManager.h"

#include "Scene/Scene.h"
#include "Utils/D3DUtils.h"

void GuidingManager::Init(D3D* d3d)
{
    constexpr size_t sdTreeBytes = sizeof(SdTreeNode) * SD_TREE_MAX_NODES;
    m_sdTree.Init_Buffer("SD-Tree", d3d->GetDevice(), sdTreeBytes, D3D12_RESOURCE_FLAG_NONE, true);

    constexpr size_t sdTreeUpdateBytes = sizeof(SdTreeUpdate) * MAX_QUAD_TREE_COUNT;
    m_sdTreeUpdatesRW.Init_Buffer("SD-Tree Updates (RW)", d3d->GetDevice(), sdTreeUpdateBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    m_sdTreeUpdatesReadback.Init_Buffer("SD-Tree Updates (Readback)", d3d->GetDevice(), sdTreeUpdateBytes, D3D12_RESOURCE_FLAG_NONE, true);

    m_cpuSdTree.resize(SD_TREE_MAX_NODES);

    for (uint32_t i = 0; i < MAX_QUAD_TREE_COUNT; i++)
    {
        constexpr size_t quadTreeBytes = sizeof(QuadTreeNode) * QUAD_TREE_MAX_NODES;
        m_quadTrees[i].Init_Buffer("Quad-Tree", d3d->GetDevice(), quadTreeBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    }

    constexpr size_t quadTreeUpdateBytes = sizeof(QuadTreeUpdate) * QUAD_TREE_MAX_UPDATES;
    m_quadTreeUpdates.Init_Buffer("Quad-Tree Updates", d3d->GetDevice(), quadTreeUpdateBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
}

void GuidingManager::ResetTrees(D3D* d3d, const Scene* scene, const std::vector<ObjectTransform>& transforms)
{
    const size_t maxUploadSize = m_sdTree.GetIntermediateSize() + Align(sizeof(QuadTreeNode), 256) * MAX_QUAD_TREE_COUNT;

    UploadHeap uploadHeap;
    uploadHeap.Init(d3d->GetDevice(), maxUploadSize);

    XMFLOAT3 minBounds = XMFLOAT3(INFINITY, INFINITY, INFINITY);
    XMFLOAT3 maxBounds = XMFLOAT3(-INFINITY, -INFINITY, -INFINITY);

    for (uint32_t i = 0; i < scene->CPU.ObjectCount; i++)
    {
        const float radiusMag = scene->CPU.Objects[i].BoundingSphereRadius * std::sqrt(3);
        XMFLOAT3 min = transforms[i].Position - XMFLOAT3(radiusMag, radiusMag, radiusMag);
        XMFLOAT3 max = transforms[i].Position + XMFLOAT3(radiusMag, radiusMag, radiusMag);

        minBounds.x = std::min(min.x, minBounds.x);
        minBounds.y = std::min(min.y, minBounds.y);
        minBounds.z = std::min(min.z, minBounds.z);
        maxBounds.x = std::max(max.x, maxBounds.x);
        maxBounds.y = std::max(max.y, maxBounds.y);
        maxBounds.z = std::max(max.z, maxBounds.z);
    }

    const XMFLOAT3 range = maxBounds - minBounds;
    const float sceneWidth = std::max(range.x, std::max(range.y, range.z));

    const auto cmdListPtr = d3d->GetAvailableCmdList(D3D12_COMMAND_LIST_TYPE_DIRECT);
    const auto cmdList = cmdListPtr.Get();
    {
        SdTreeNode root;
        root.QuadTreeIdx = 0;
        root.MinBounds = minBounds;
        root.Width = sceneWidth;
        m_sdTree.UploadBuffer(cmdList, &uploadHeap, &root, sizeof(SdTreeNode));

        QuadTreeNode rootQuad;
        rootQuad.Flux = 0.0f;
        rootQuad.SampleCount = 0;
        rootQuad.IsLeafNode = true;
        rootQuad.MinBounds = XMFLOAT2(0,0);
        rootQuad.Width = 1.0f;

        for (uint32_t i = 0; i < MAX_QUAD_TREE_COUNT; i++)
        {
            m_quadTrees[i].UploadBuffer(cmdList, &uploadHeap, &rootQuad, sizeof(QuadTreeNode));
        }
    }
    V(cmdList->Close());
    d3d->ExecuteCommandList(cmdList);
    d3d->Flush();

    m_iterationIndex = 0;
}

void GuidingManager::UpdateTrees(D3D* d3d)
{
    const auto cmdListPtr = d3d->GetAvailableCmdList(D3D12_COMMAND_LIST_TYPE_DIRECT);
    const auto cmdList = cmdListPtr.Get();
    {
        cmdList->CopyBufferRegion(m_sdTreeUpdatesReadback.GetResource(), 0, m_sdTreeUpdatesRW.GetResource(), 0, sizeof(SdTreeUpdate) * MAX_QUAD_TREE_COUNT);
    }
    V(cmdList->Close());
    d3d->ExecuteCommandList(cmdList);
    d3d->Flush();

    m_sdTree.Readback(m_cpuSdTree.data());

    std::vector<SdTreeUpdate> sdUpdates;
    sdUpdates.resize(MAX_QUAD_TREE_COUNT);
    m_sdTreeUpdatesReadback.Readback(sdUpdates.data());

    constexpr float c = 12000;
    const float splitVertexCountThreshold = c * std::sqrt(pow(2, m_iterationIndex));

    auto funcUpdateNode = [&](uint32_t channelIdx, uint32_t nodeIdx)
    {
        SdTreeNode& node = m_cpuSdTree[nodeIdx];
        if (node.QuadTreeIdx != UINT_MAX)
        {
            const SdTreeUpdate update = sdUpdates[node.QuadTreeIdx];
            if (update.NumVertices > splitVertexCountThreshold)
            {

            }
        }
    };

    funcUpdateNode(0, 0);

    m_iterationIndex++;
}
