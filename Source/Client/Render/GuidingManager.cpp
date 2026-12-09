#include "System/pch.h"
#include "Render/GuidingManager.h"

#include "Scene/Scene.h"
#include "Utils/CBVs.h"
#include "Utils/D3DUtils.h"

void GuidingManager::Init(D3D* d3d, Heap* heap)
{
    constexpr size_t sdTreeBytes = sizeof(SdTreeNode) * SD_TREE_MAX_NODES;
    m_sdTree.Init_Buffer("SD-Tree", d3d->GetDevice(), sdTreeBytes, D3D12_RESOURCE_FLAG_NONE, true);

    constexpr size_t sdTreeUpdateBytes = sizeof(SdTreeUpdate) * MAX_QUAD_TREE_COUNT;
    m_sdTreeUpdatesRW.Init_Buffer("SD-Tree Updates (RW)", d3d->GetDevice(), sdTreeUpdateBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    m_sdTreeUpdatesReadback.Init_Buffer("SD-Tree Updates (Readback)", d3d->GetDevice(), sdTreeUpdateBytes, D3D12_RESOURCE_FLAG_NONE, true);

    m_cpuSdTree.resize(SD_TREE_MAX_NODES);
    m_cpuSdTreeUpdates.resize(MAX_QUAD_TREE_COUNT);

    constexpr size_t quadTreeBytes = sizeof(QuadTreeNode) * MAX_QUAD_TREE_NODE_COUNT;
    m_quadTreeHeapPing.Init_Buffer("Quad-Tree Ping", d3d->GetDevice(), quadTreeBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    m_quadTreeHeapPong.Init_Buffer("Quad-Tree Pong", d3d->GetDevice(), quadTreeBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);

    constexpr size_t quadTreeUpdateBytes = sizeof(QuadTreeUpdate) * QUAD_TREE_MAX_UPDATES;
    m_quadTreeUpdates.Init_Buffer("Quad-Tree Updates", d3d->GetDevice(), quadTreeUpdateBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    m_quadTreeUpdatesSorted.Init_Buffer("Quad-Tree Updates Sorted", d3d->GetDevice(), quadTreeUpdateBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);

    m_sdUploadHeap.Init(d3d->GetDevice(), Align(m_sdTree.GetIntermediateSize(), 512));

    {
        m_linearAllocator.Init_Buffer("Linear Allocator", d3d->GetDevice(), sizeof(LinearAllocator), D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
        m_shaderReturnNewRootIdxRW.Init_Buffer("Shader Return (RW)", d3d->GetDevice(), sizeof(ShaderReturnTreeIdx), D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
        m_shaderReturnNewRootIdxReadback.Init_Buffer("Shader Return (Readback)", d3d->GetDevice(), sizeof(ShaderReturnTreeIdx), D3D12_RESOURCE_FLAG_NONE, true);

        m_rootConstantsCopyQuad.Init(0, 0, sizeof(CbvQuadCopy));
        m_rootSigCopyQuad.AddRootConstants(&m_rootConstantsCopyQuad);
        m_rootSigCopyQuad.AddUavRange(0, 3);
        m_rootSigCopyQuad.Init(d3d->GetDevice());

        m_setCopyQuad.Init(heap);
        m_setCopyQuad.SetHasRootConstants();

        V(m_pipelineCopyQuad.InitCompute(d3d->GetDevice(), "Compute/Guiding/CopyQuadTreeCS.hlsl", m_rootSigCopyQuad.Get()));
    }

    {
        m_rootSigBucketSort.AddSrvRange(0, 2);
        m_rootSigBucketSort.AddUavRange(0, 2);
        m_rootSigBucketSort.Init(d3d->GetDevice());

        m_setBucketSort.Init(heap);
        m_setBucketSort.SetSRV_Buffer(d3d->GetDevice(), 0, 0, &m_quadTreeUpdates, QUAD_TREE_MAX_UPDATES, sizeof(QuadTreeUpdate));
        m_setBucketSort.SetSRV_Buffer(d3d->GetDevice(), 0, 1, &m_linearAllocator, 1, sizeof(LinearAllocator));
        m_setBucketSort.SetUAV_Buffer(d3d->GetDevice(), 0, 0, &m_bucketInfo, MAX_QUAD_TREE_COUNT, sizeof(BucketInfo));
        m_setBucketSort.SetUAV_Buffer(d3d->GetDevice(), 0, 1, &m_quadTreeUpdatesSorted, QUAD_TREE_MAX_UPDATES, sizeof(QuadTreeUpdate));

        V(m_pipelineBucketCount.InitCompute(d3d->GetDevice(), "Compute/Guiding/BucketSort_CountCS.hlsl", m_rootSigBucketSort.Get()));
        V(m_pipelineBucketOffsets.InitCompute(d3d->GetDevice(), "Compute/Guiding/BucketSort_OffsetsCS.hlsl", m_rootSigBucketSort.Get()));
        V(m_pipelineBucketScatter.InitCompute(d3d->GetDevice(), "Compute/Guiding/BucketSort_ScatterCS.hlsl", m_rootSigBucketSort.Get()));
    }
}

void GuidingManager::ResetTrees(D3D* d3d, const Scene* scene, const std::vector<ObjectTransform>& transforms)
{
    const size_t maxUploadSize = m_sdTree.GetIntermediateSize() + 2 * Align(sizeof(QuadTreeNode), 256);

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
        rootQuad.IsLeafNode = true;
        rootQuad.MinBounds = XMFLOAT2(0,0);
        rootQuad.Width = 1.0f;
        m_quadTreeHeapPing.UploadBuffer(cmdList, &uploadHeap, &rootQuad, sizeof(QuadTreeNode));
        m_quadTreeHeapPong.UploadBuffer(cmdList, &uploadHeap, &rootQuad, sizeof(QuadTreeNode));
    }
    V(cmdList->Close());
    d3d->ExecuteCommandList(cmdList);
    d3d->Flush();

    m_iterationIndex = 0;
    m_sdTreeNodeCount = 1;
    m_quadTreeCount = 1;
}

void GuidingManager::updateSdTreeNode(D3D* d3d, const Heap* heap, uint32_t channel, const uint32_t nodeIdx, const float splitVertexCountThreshold)
{
    D12Resource* nextHeap = (m_iterationIndex & 1) == 0 ? &m_quadTreeHeapPong : &m_quadTreeHeapPing;

    SdTreeNode& node = m_cpuSdTree[nodeIdx];
    if (node.QuadTreeIdx != UINT_MAX)
    {
        const SdTreeUpdate update = m_cpuSdTreeUpdates[node.QuadTreeIdx];
        if (update.NumVertices > splitVertexCountThreshold)
        {
            // Copy QuadTree
            const auto cmdListPtr = d3d->GetAvailableCmdList(D3D12_COMMAND_LIST_TYPE_DIRECT);
            const auto cmdList = cmdListPtr.Get();
            {
                heap->Bind(cmdList);

                cmdList->SetComputeRootSignature(m_rootSigCopyQuad.Get());
                cmdList->SetPipelineState(m_pipelineCopyQuad.GetPSO());

                CbvQuadCopy cbv;
                cbv.QuadTreeIdx = node.QuadTreeIdx;
                m_rootConstantsCopyQuad.Bind_Compute(cmdList, &cbv);

                m_setCopyQuad.SetUAV_Buffer(d3d->GetDevice(), 0, 0, nextHeap, MAX_QUAD_TREE_NODE_COUNT, sizeof(QuadTreeNode));
                m_setCopyQuad.SetUAV_Buffer(d3d->GetDevice(), 0, 1, &m_linearAllocator, 1, sizeof(LinearAllocator));
                m_setCopyQuad.SetUAV_Buffer(d3d->GetDevice(), 0, 2, &m_shaderReturnNewRootIdxRW, 1, sizeof(ShaderReturnTreeIdx));

                m_setCopyQuad.TransitionAllSRVToShaderResource(cmdList);
                m_setCopyQuad.SetDescriptorTables_Compute(cmdList);

                cmdList->Dispatch(1, 1, 1);

                m_shaderReturnNewRootIdxRW.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_SOURCE);
                m_shaderReturnNewRootIdxReadback.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_DEST);
                cmdList->CopyBufferRegion(m_shaderReturnNewRootIdxReadback.GetResource(), 0, m_shaderReturnNewRootIdxRW.GetResource(), 0, sizeof(ShaderReturnNewRootIdx));
            }
            V(cmdList->Close());
            d3d->ExecuteCommandList(cmdList);
            d3d->Flush();

            ShaderReturnTreeIdx shaderReturn;
            m_shaderReturnNewRootIdxReadback.Readback(&shaderReturn);

            SdTreeNode child0;
            child0.QuadTreeIdx = node.QuadTreeIdx;
            child0.MinBounds = node.MinBounds;
            child0.Width = node.Width * 0.5f;
            node.ChildIdx[0] = m_sdTreeNodeCount;
            m_cpuSdTree[m_sdTreeNodeCount] = child0;
            m_sdTreeNodeCount++;

            SdTreeNode child1;
            child1.QuadTreeIdx = shaderReturn.NewTreeIdx;
            child1.MinBounds = node.MinBounds + InputChannel(channel) * node.Width * 0.5f;
            child1.Width = node.Width * 0.5f;
            node.ChildIdx[1] = m_sdTreeNodeCount;
            m_cpuSdTree[m_sdTreeNodeCount] = child1;
            m_sdTreeNodeCount++;

            m_quadTreeCount++;
        }
    }

    channel = (channel + 1) % 3;
    updateSdTreeNode(d3d, heap, channel, node.ChildIdx[0], splitVertexCountThreshold);
    updateSdTreeNode(d3d, heap, channel, node.ChildIdx[1], splitVertexCountThreshold);
}

void GuidingManager::UpdateTrees(D3D* d3d, const Heap* heap)
{
    D12Resource* currentHeap = (m_iterationIndex & 1) == 0 ? &m_quadTreeHeapPing : &m_quadTreeHeapPong;
    D12Resource* nextHeap = (m_iterationIndex & 1) == 0 ? &m_quadTreeHeapPong : &m_quadTreeHeapPing;

    // Sort updates
    {
        const auto cmdListPtr = d3d->GetAvailableCmdList(D3D12_COMMAND_LIST_TYPE_DIRECT);
        const auto cmdList = cmdListPtr.Get();
        {
            heap->Bind(cmdList);

            cmdList->SetComputeRootSignature(m_rootSigBucketSort.Get());

            m_setBucketSort.TransitionAllSRVToShaderResource(cmdList);
            m_setBucketSort.SetDescriptorTables_Compute(cmdList);

            cmdList->SetPipelineState(m_pipelineBucketCount.GetPSO());
            DispatchOverRegion(cmdList, 64, m_quadTreeCount);

            cmdList->SetPipelineState(m_pipelineBucketOffsets.GetPSO());
            DispatchOverRegion(cmdList, 1, 1);

            cmdList->SetPipelineState(m_pipelineBucketScatter.GetPSO());
            DispatchOverRegion(cmdList, 64, TODO);
        }
        V(cmdList->Close());
        d3d->ExecuteCommandList(cmdList);
        d3d->Flush();
    }

    // Update & Rebuild QuadTrees
    {

    }

    // Reset allocator (heap, update)
    {
        LinearAllocator allocator;
        allocator.CurrentHeapIdx = 0;
        allocator.CurrentUpdateIdx = 0;
        allocator.CurrentTreeIdx = m_quadTreeCount;

        UploadHeap uploadHeap;
        uploadHeap.Init(d3d->GetDevice(), Align(256, sizeof(LinearAllocator)));

        const auto cmdListPtr = d3d->GetAvailableCmdList(D3D12_COMMAND_LIST_TYPE_DIRECT);
        const auto cmdList = cmdListPtr.Get();
        {
            m_linearAllocator.UploadBuffer(cmdList, &uploadHeap, &allocator, sizeof(LinearAllocator));
        }
        V(cmdList->Close());
        d3d->ExecuteCommandList(cmdList);
        d3d->Flush();
    }

    m_sdUploadHeap.FreeAssignedData();

    // Update SD-Tree
    {
        // Readback SD-Tree Updates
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
            m_sdTreeUpdatesReadback.Readback(m_cpuSdTreeUpdates.data());
        }

        constexpr float c = 12000;
        const float splitVertexCountThreshold = c * std::sqrt(pow(2, m_iterationIndex));
        updateSdTreeNode(d3d, heap, 0, 0, splitVertexCountThreshold);

        const auto cmdListPtr = d3d->GetAvailableCmdList(D3D12_COMMAND_LIST_TYPE_DIRECT);
        const auto cmdList = cmdListPtr.Get();
        {
            m_sdTree.UploadBuffer(cmdList, &m_sdUploadHeap, m_cpuSdTree.data(), m_cpuSdTree.size() * sizeof(SdTreeNode));
        }
        V(cmdList->Close());
        d3d->ExecuteCommandList(cmdList);
        d3d->Flush();
    }

    m_iterationIndex++;
}
