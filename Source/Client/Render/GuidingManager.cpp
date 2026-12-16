#include "System/pch.h"
#include "Render/GuidingManager.h"

#include "Scene/Scene.h"
#include "Utils/CBVs.h"
#include "Utils/D3DUtils.h"

#include "PathTracing/FeatFlags/FeatFlags.hpp"
#include "PathTracing/Guiding/ErrorCodes/Processing.h"
#include "Utils/SharedUtils.h"

#if !NDEBUG
#include "Debug/Profiler.h"
#endif

void GuidingManager::Init(const D3D* d3d, Heap* heap)
{
    std::vector<std::string> compileArgs;
    const FeatFlagsCORE featFlagsCore = static_cast<FeatFlagsCORE>(eCORE_None);
    const FeatFlagsADV featFlagsAdv = static_cast<FeatFlagsADV>(eADV_PathGuiding);
    const FeatFlagsDBG featFlagsDbg = static_cast<FeatFlagsDBG>(eDBG_PathGuidingExceptions); // TODO: Need to be able to disable this for performance
    AddFeatFlagCompileArgs(compileArgs, featFlagsCore, featFlagsAdv, featFlagsDbg);

    constexpr size_t sdTreeBytes = sizeof(SdTreeNode) * SD_TREE_MAX_NODES;
    m_sdTree.Init_Buffer("SD-Tree", d3d->GetDevice(), sdTreeBytes, D3D12_RESOURCE_FLAG_NONE);

    constexpr size_t sdTreeUpdateBytes = sizeof(SdTreeUpdate) * MAX_QUAD_TREE_COUNT;
    m_sdTreeUpdatesRW.Init_Buffer("SD-Tree Updates (RW)", d3d->GetDevice(), sdTreeUpdateBytes,
                                  D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    m_sdTreeUpdatesReadback.Init_Buffer("SD-Tree Updates (Readback)", d3d->GetDevice(), sdTreeUpdateBytes,
                                        D3D12_RESOURCE_FLAG_NONE, true);

    m_cpuSdTree.resize(SD_TREE_MAX_NODES);
    m_cpuSdTreeUpdates.resize(MAX_QUAD_TREE_COUNT);

    constexpr size_t quadTreeHeapBytes = sizeof(QuadTreeNode) * QUAD_TREE_HEAP_SIZE;
    m_quadTreeHeapPing.Init_Buffer("Quad-Tree Ping", d3d->GetDevice(), quadTreeHeapBytes,
                                   D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    m_quadTreeHeapPong.Init_Buffer("Quad-Tree Pong", d3d->GetDevice(), quadTreeHeapBytes,
                                   D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);

    constexpr size_t quadTreeBytes = sizeof(QuadTree) * MAX_QUAD_TREE_COUNT;
    m_quadTrees.Init_Buffer("Quad-Trees", d3d->GetDevice(), quadTreeBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);

    constexpr size_t quadTreeUpdateBytes = sizeof(QuadTreeUpdate) * QUAD_TREE_MAX_UPDATES;
    m_quadTreeUpdates.Init_Buffer("Quad-Tree Updates", d3d->GetDevice(), quadTreeUpdateBytes,
                                  D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    m_quadTreeUpdatesSorted.Init_Buffer("Quad-Tree Updates Sorted", d3d->GetDevice(), quadTreeUpdateBytes,
                                        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);

    m_sdUploadHeap.Init(d3d->GetDevice(), Align(m_sdTree.GetIntermediateSize(), 512));

    {
        m_linearAllocatorRW.Init_Buffer("Linear Allocator (RW)", d3d->GetDevice(), sizeof(LinearAllocator),
                                        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
        m_linearAllocatorReadback.Init_Buffer("Linear Allocator (Readback)", d3d->GetDevice(), sizeof(LinearAllocator),
                                              D3D12_RESOURCE_FLAG_NONE, true);

        m_rootConstantsCopyQuad.Init(0, 0, sizeof(CbvQuadTree));
        m_rootSigCopyQuad.AddRootConstants(&m_rootConstantsCopyQuad);
        m_rootSigCopyQuad.AddUavRange(0, 3);
        m_rootSigCopyQuad.Init(d3d->GetDevice());

        m_setCopyQuad.Init(heap);
        m_setCopyQuad.SetHasRootConstants();

        V(m_pipelineCopyQuad.InitCompute(d3d->GetDevice(), "Compute/Guiding/CopyQuadTreeCS.hlsl",
                                         m_rootSigCopyQuad.Get(), compileArgs));
    }

    {
        constexpr size_t bucketInfoBytes = sizeof(BucketInfo) * MAX_QUAD_TREE_COUNT;
        m_bucketInfo.Init_Buffer("Bucket Info", d3d->GetDevice(), bucketInfoBytes,
                                 D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);

        m_rootSigBucketSort.AddSrvRange(0, 3);
        m_rootSigBucketSort.AddUavRange(0, 2);
        m_rootSigBucketSort.Init(d3d->GetDevice());

        m_setBucketSort.Init(heap);
        m_setBucketSort.SetSRV_Buffer(d3d->GetDevice(), 0, 0, &m_quadTreeUpdates, QUAD_TREE_MAX_UPDATES, sizeof(QuadTreeUpdate));
        m_setBucketSort.SetSRV_Buffer(d3d->GetDevice(), 0, 1, &m_linearAllocatorRW, 1, sizeof(LinearAllocator));
        m_setBucketSort.SetSRV_Buffer(d3d->GetDevice(), 0, 2, &m_sdTreeUpdatesRW, MAX_QUAD_TREE_COUNT, sizeof(SdTreeUpdate));
        m_setBucketSort.SetUAV_Buffer(d3d->GetDevice(), 0, 0, &m_bucketInfo, MAX_QUAD_TREE_COUNT, sizeof(BucketInfo));
        m_setBucketSort.SetUAV_Buffer(d3d->GetDevice(), 0, 1, &m_quadTreeUpdatesSorted, QUAD_TREE_MAX_UPDATES, sizeof(QuadTreeUpdate));

        V(m_pipelineBucketOffsets.InitCompute(d3d->GetDevice(), "Compute/Guiding/BucketSort_OffsetsCS.hlsl",
                                              m_rootSigBucketSort.Get(), compileArgs));
        V(m_pipelineBucketScatter.InitCompute(d3d->GetDevice(), "Compute/Guiding/BucketSort_ScatterCS.hlsl",
                                              m_rootSigBucketSort.Get(), compileArgs));
    }

    {
        m_rootConstantsPropagate.Init(0, 0, sizeof(CbvQuadTree));

        m_rootSigPropagate.AddRootConstants(&m_rootConstantsPropagate);
        m_rootSigPropagate.AddSrvRange(0, 3);
        m_rootSigPropagate.AddUavRange(0, 4);
        m_rootSigPropagate.Init(d3d->GetDevice());

        m_setPropagate.Init(heap);
        m_setPropagate.SetHasRootConstants();

        V(m_pipelineRebuild.InitCompute(d3d->GetDevice(), "Compute/Guiding/RebuildQuadTreeCS.hlsl", m_rootSigPropagate.Get(), compileArgs));
        V(m_pipelinePropagate.InitCompute(d3d->GetDevice(), "Compute/Guiding/PropagateNodeCS.hlsl", m_rootSigPropagate.Get(), compileArgs));
    }
}

void TransformBounds(
    const XMFLOAT3& minBounds,
    const XMFLOAT3& maxBounds,
    const XMMATRIX& world,
    XMFLOAT3& outMin,
    XMFLOAT3& outMax)
{
    outMin = XMFLOAT3(INFINITY, INFINITY, INFINITY);
    outMax = XMFLOAT3(-INFINITY, -INFINITY, -INFINITY);

    for (int i = 0; i < 8; ++i)
    {
        XMFLOAT3 corner(
            (i & 1) ? maxBounds.x : minBounds.x,
            (i & 2) ? maxBounds.y : minBounds.y,
            (i & 4) ? maxBounds.z : minBounds.z
        );

        XMVECTOR p = XMLoadFloat3(&corner);
        p = XMVector3TransformCoord(p, world);

        XMFLOAT3 transformed{};
        XMStoreFloat3(&transformed, p);

        outMin.x = std::min(outMin.x, transformed.x);
        outMin.y = std::min(outMin.y, transformed.y);
        outMin.z = std::min(outMin.z, transformed.z);

        outMax.x = std::max(outMax.x, transformed.x);
        outMax.y = std::max(outMax.y, transformed.y);
        outMax.z = std::max(outMax.z, transformed.z);
    }
}

void GuidingManager::ResetTrees(D3D* d3d, const Scene* scene)
{
    const size_t maxUploadSize = Align(m_sdTree.GetIntermediateSize(), 512) + 2 * Align(sizeof(QuadTreeNode), 512) + Align(m_quadTrees.GetIntermediateSize(), 512);

    UploadHeap uploadHeap;
    uploadHeap.Init(d3d->GetDevice(), maxUploadSize);

    XMFLOAT3 minBounds = XMFLOAT3(INFINITY, INFINITY, INFINITY);
    XMFLOAT3 maxBounds = XMFLOAT3(-INFINITY, -INFINITY, -INFINITY);

    for (uint32_t i = 0; i < scene->CPU.ObjectCount; i++)
    {
        XMFLOAT3 objectMin{}, objectMax{};
        TransformBounds(
            scene->CPU.Objects[i].MinBounds,
            scene->CPU.Objects[i].MaxBounds,
            scene->CPU.Objects[i].M,
            objectMin,
            objectMax
        );

        minBounds.x = std::min(objectMin.x, minBounds.x);
        minBounds.y = std::min(objectMin.y, minBounds.y);
        minBounds.z = std::min(objectMin.z, minBounds.z);
        maxBounds.x = std::max(objectMax.x, maxBounds.x);
        maxBounds.y = std::max(objectMax.y, maxBounds.y);
        maxBounds.z = std::max(objectMax.z, maxBounds.z);
    }

    constexpr float PADDING = 0.5f;
    minBounds.x -= PADDING;
    minBounds.y -= PADDING;
    minBounds.z -= PADDING;
    maxBounds.x += PADDING;
    maxBounds.y += PADDING;
    maxBounds.z += PADDING;

    const auto cmdListPtr = d3d->GetAvailableCmdList(D3D12_COMMAND_LIST_TYPE_DIRECT);
    const auto cmdList = cmdListPtr.Get();
    {
        SdTreeNode root{};
        root.QuadTreeIdx = 0;
        root.MinBounds = minBounds;
        root.MaxBounds = maxBounds;
        m_sdTree.UploadBuffer(cmdList, &uploadHeap, &root, sizeof(SdTreeNode));

        m_cpuSdTree[0] = root;

        QuadTreeNode rootQuad{};
        rootQuad.QuadTreeIdx = 0;
        rootQuad.Flux = 0.0f;
        rootQuad.IsLeafNode = true;
        rootQuad.MinBounds = XMFLOAT2(0, 0);
        rootQuad.Width = 1.0f;
        m_quadTreeHeapPing.UploadBuffer(cmdList, &uploadHeap, &rootQuad, sizeof(QuadTreeNode));
        m_quadTreeHeapPong.UploadBuffer(cmdList, &uploadHeap, &rootQuad, sizeof(QuadTreeNode));

        QuadTree quadTree{};
        quadTree.RootNodeIdx = 0;
        m_quadTrees.UploadBuffer(cmdList, &uploadHeap, &quadTree, sizeof(QuadTree));
    }
    V(cmdList->Close());
    d3d->ExecuteCommandList(cmdList);
    d3d->Flush();

    m_iterationIndex = 0;
    m_sdTreeNodeCount = 1;
    m_quadTreeCount = 1;
    m_quadHeapNodeCount = 1;
    m_spatialTreeMaxDepth = 1;

    resetCounters(d3d, true);
}

void GuidingManager::subdivideSpatialNode(D3D* d3d, const Heap* heap, const uint32_t nodeIdx, const uint32_t channel, const bool crashOnException)
{
    CherryAssert(nodeIdx < SD_TREE_MAX_NODES);

    D12Resource* nextHeap = (m_iterationIndex & 1) == 0 ? &m_quadTreeHeapPong : &m_quadTreeHeapPing;
    SdTreeNode& node = m_cpuSdTree.at(nodeIdx);

#if !NDEBUG && DBG_GUIDING_PRINTING_ENABLED
    Profiler::AddToStack("Guiding: Copy Quad-Tree");
#endif

    // TODO: Add quad-tree required copies to a list and perform them all together? (How to make sure new quad tree idx is accurate?)

    // Copy QuadTree
    const auto cmdListPtr = d3d->GetAvailableCmdList(D3D12_COMMAND_LIST_TYPE_DIRECT);
    const auto cmdList = cmdListPtr.Get();
    {
        heap->Bind(cmdList);

        cmdList->SetComputeRootSignature(m_rootSigCopyQuad.Get());
        cmdList->SetPipelineState(m_pipelineCopyQuad.GetPSO());

        CherryAssert(node.QuadTreeIdx < MAX_QUAD_TREE_COUNT);

        CbvQuadTree cbv{};
        cbv.QuadTreeIdx = node.QuadTreeIdx;
        m_rootConstantsCopyQuad.Bind_Compute(cmdList, &cbv);

        m_setCopyQuad.SetUAV_Buffer(d3d->GetDevice(), 0, 0, nextHeap, QUAD_TREE_HEAP_SIZE, sizeof(QuadTreeNode));
        m_setCopyQuad.SetUAV_Buffer(d3d->GetDevice(), 0, 1, &m_linearAllocatorRW, 1, sizeof(LinearAllocator));
        m_setCopyQuad.SetUAV_Buffer(d3d->GetDevice(), 0, 2, &m_quadTrees, MAX_QUAD_TREE_COUNT, sizeof(QuadTree));

        m_setCopyQuad.TransitionAllSRVToShaderResource(cmdList);
        m_setCopyQuad.SetDescriptorTables_Compute(cmdList);

        cmdList->Dispatch(1, 1, 1);
    }
    V(cmdList->Close());
    d3d->ExecuteCommandList(cmdList);

#if !NDEBUG && DBG_GUIDING_PRINTING_ENABLED
    Profiler::PopAndPrint();
#endif

#ifndef NDEBUG
    d3d->Flush();
    CheckForException(d3d, true, crashOnException);
#endif

    const XMFLOAT3 range = node.MaxBounds - node.MinBounds;
    const XMFLOAT3 mid = node.MinBounds + range * 0.5f;
    const XMFLOAT3 splitMin = (InputChannel(channel) * mid) + (InputAntiChannel(channel) * node.MinBounds);
    const XMFLOAT3 splitMax = (InputChannel(channel) * mid) + (InputAntiChannel(channel) * node.MaxBounds);

    CherryAssert(mid.x >= node.MinBounds.x && mid.y >= node.MinBounds.y && mid.z >= node.MinBounds.z);
    CherryAssert(node.MaxBounds.x >= mid.x && node.MaxBounds.y >= mid.y && node.MaxBounds.z >= mid.z);
    CherryAssert(node.MaxBounds.x > node.MinBounds.x && node.MaxBounds.y > node.MinBounds.y && node.MaxBounds.z > node.MinBounds.z);

    SdTreeNode child0{};
    child0.QuadTreeIdx = node.QuadTreeIdx;
    child0.MinBounds = node.MinBounds;
    child0.MaxBounds = splitMax;
    node.ChildIdx[0] = m_sdTreeNodeCount;
    m_cpuSdTree[m_sdTreeNodeCount] = child0;
    m_sdTreeNodeCount++;

    SdTreeNode child1{};
    child1.QuadTreeIdx = m_quadTreeCount;
    child1.MinBounds = splitMin;
    child1.MaxBounds = node.MaxBounds;
    node.ChildIdx[1] = m_sdTreeNodeCount;
    m_cpuSdTree[m_sdTreeNodeCount] = child1;
    m_sdTreeNodeCount++;

    m_cpuSdTreeUpdates[child0.QuadTreeIdx].NumVerticesOverIteration = m_cpuSdTreeUpdates[node.QuadTreeIdx].NumVerticesOverIteration / 2;
    m_cpuSdTreeUpdates[child1.QuadTreeIdx].NumVerticesOverIteration = m_cpuSdTreeUpdates[node.QuadTreeIdx].NumVerticesOverIteration / 2;

    node.QuadTreeIdx = UINT_MAX;
}

void GuidingManager::updateSpatialNode(D3D* d3d, const Heap* heap, const uint32_t depth, const uint32_t nodeIdx, const float splitVertexCountThreshold, const bool crashOnException)
{
    CherryAssert(depth <= QUAD_TREE_MAX_SEARCH_DEPTH);
    const uint32_t quadTreeIdx = m_cpuSdTree[nodeIdx].QuadTreeIdx;

    bool isLeafNode = quadTreeIdx != UINT_MAX;
    if (isLeafNode)
    {
        const SdTreeUpdate update = m_cpuSdTreeUpdates[quadTreeIdx];

        const bool splitSpatialNode = static_cast<float>(update.NumVerticesOverIteration) > splitVertexCountThreshold;
        if (splitSpatialNode)
        {
            const uint32_t channel = depth % 3;

            subdivideSpatialNode(d3d, heap, nodeIdx, channel, crashOnException);

            m_quadTreeCount++;
            m_spatialTreeMaxDepth = std::max(m_spatialTreeMaxDepth, depth+1);

            if (UNLIMITED_S_DIV_PER_ITER_ENABLED)
                isLeafNode = false;
        }
    }

    if (isLeafNode)
        return;

    const uint32_t childIdx0 = m_cpuSdTree[nodeIdx].ChildIdx[0];
    const uint32_t childIdx1 = m_cpuSdTree[nodeIdx].ChildIdx[1];

    updateSpatialNode(d3d, heap, depth+1, childIdx0, splitVertexCountThreshold, crashOnException);
    updateSpatialNode(d3d, heap, depth+1, childIdx1, splitVertexCountThreshold, crashOnException);
}

void GuidingManager::CheckForException(D3D* d3d, const bool verbose, const bool crash)
{
    if (!DBG_GUIDING_PRINTING_ENABLED && !crash)
        return;

#if !NDEBUG && DBG_GUIDING_PRINTING_ENABLED
    if (verbose)
        Profiler::AddToStack("Guiding: Check for exception");
#endif

    const auto cmdListPtr = d3d->GetAvailableCmdList(D3D12_COMMAND_LIST_TYPE_DIRECT);
    const auto cmdList = cmdListPtr.Get();
    {
        m_linearAllocatorRW.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_SOURCE);
        m_linearAllocatorReadback.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_DEST);
        cmdList->CopyBufferRegion(m_linearAllocatorReadback.GetResource(), 0, m_linearAllocatorRW.GetResource(), 0, sizeof(LinearAllocator));
    }
    V(cmdList->Close());
    d3d->ExecuteCommandList(cmdList);
    d3d->Flush();

    LinearAllocator allocatorData{};
    m_linearAllocatorReadback.Readback(&allocatorData);

#if !NDEBUG && DBG_GUIDING_PRINTING_ENABLED
    if (verbose)
        CherryPrint("Guiding Allocator: Heap=" << allocatorData.CurrentHeapIdx << ", Tree=" << allocatorData.CurrentTreeIdx << ", Update=" << allocatorData.CurrentUpdateIdx);

    if (verbose)
        Profiler::PopAndPrint();
#endif

    if (allocatorData.ErrorCode != static_cast<uint32_t>(AllocatorErrorCodes::eNoError))
        CherryPrint("[ERROR] Path Guiding Allocator Exception Thrown! Error Code: " << s_allocatorErrorCodeNames[static_cast<uint32_t>(allocatorData.ErrorCode)]);

    if (crash)
        CherryAssert(allocatorData.ErrorCode == static_cast<uint32_t>(AllocatorErrorCodes::eNoError));
}

void GuidingManager::resetCounters(D3D* d3d, const bool isEndOfIteration)
{
#if !NDEBUG && DBG_GUIDING_PRINTING_ENABLED
    Profiler::AddToStack("Guiding: Reset Counters");
    CherryPrint("Guiding: Resetting Counters");
#endif

#ifndef NDEBUG
    CheckForException(d3d, true, true);
#endif

    LinearAllocator allocator{};
    allocator.CurrentHeapIdx = 0;
    allocator.CurrentUpdateIdx = 0;
    allocator.CurrentTreeIdx = m_quadTreeCount;
    allocator.ErrorCode = static_cast<uint32_t>(AllocatorErrorCodes::eNoError);

    BucketInfo bucketInfo{};
    bucketInfo.Offset = 0;
    bucketInfo.Cursor = 0;
    const std::vector<BucketInfo> buckets(m_quadTreeCount, bucketInfo);

    std::vector<SdTreeUpdate> sdUpdates(m_quadTreeCount, {0, 0, 0});
    if (!isEndOfIteration) // Preserve NumVerticesOverIteration, Reset NumVerticesOverSample, NumQuadTreeUpdates
    {
        d3d->Flush();
        const auto cmdListPtr = d3d->GetAvailableCmdList(D3D12_COMMAND_LIST_TYPE_DIRECT);
        const auto cmdList = cmdListPtr.Get();
        {
            m_sdTreeUpdatesRW.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_SOURCE);
            m_sdTreeUpdatesReadback.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_DEST);
            cmdList->CopyBufferRegion(m_sdTreeUpdatesReadback.GetResource(), 0, m_sdTreeUpdatesRW.GetResource(), 0, sizeof(SdTreeUpdate) * MAX_QUAD_TREE_COUNT);
        }
        V(cmdList->Close());
        d3d->ExecuteCommandList(cmdList);
        d3d->Flush();

        m_sdTreeUpdatesReadback.Readback(m_cpuSdTreeUpdates.data());

        for (int i = 0; i < m_quadTreeCount; i++)
        {
            sdUpdates[i].NumVerticesOverIteration = m_cpuSdTreeUpdates[i].NumVerticesOverIteration;
            sdUpdates[i].NumVerticesOverSample = 0;
            sdUpdates[i].NumQuadTreeUpdates = 0;
        }
    }

    uint32_t uploadHeapSize = 0;
    uploadHeapSize += Align(m_linearAllocatorRW.GetIntermediateSize(), 512);
    uploadHeapSize += Align(m_bucketInfo.GetIntermediateSize(), 512);
    uploadHeapSize += Align(m_sdTreeUpdatesRW.GetIntermediateSize(), 512);

    UploadHeap uploadHeap;
    uploadHeap.Init(d3d->GetDevice(), uploadHeapSize);

    d3d->Flush();
    const auto cmdListPtr = d3d->GetAvailableCmdList(D3D12_COMMAND_LIST_TYPE_DIRECT);
    const auto cmdList = cmdListPtr.Get();
    {
        m_linearAllocatorRW.UploadBuffer(cmdList, &uploadHeap, &allocator, sizeof(LinearAllocator));
        m_bucketInfo.UploadBuffer(cmdList, &uploadHeap, buckets.data(), sizeof(BucketInfo) * m_quadTreeCount);
        m_sdTreeUpdatesRW.UploadBuffer(cmdList, &uploadHeap, sdUpdates.data(), sizeof(SdTreeUpdate) * m_quadTreeCount);
    }
    V(cmdList->Close());
    d3d->ExecuteCommandList(cmdList);
    d3d->Flush();

#if !NDEBUG && DBG_GUIDING_PRINTING_ENABLED
    Profiler::PopAndPrint();
#endif
}

void GuidingManager::PropagateQuadTreeFlux(D3D* d3d, const Heap* heap, const bool updateDirectional, const bool crashOnException)
{
#if !NDEBUG && DBG_GUIDING_PRINTING_ENABLED
    Profiler::AddToStack("Guiding: Propagate Flux");
    CherryPrint("Propagating Quad-Tree Flux");
#endif

    D12Resource* currentHeap = (m_iterationIndex & 1) == 0 ? &m_quadTreeHeapPing : &m_quadTreeHeapPong;
    D12Resource* nextHeap = (m_iterationIndex & 1) == 0 ? &m_quadTreeHeapPong : &m_quadTreeHeapPing;

    // Readback Updates
    {
#if !NDEBUG && DBG_GUIDING_PRINTING_ENABLED
        Profiler::AddToStack("Guiding: Readback Updates");
#endif

        d3d->Flush();
        const auto cmdListPtr = d3d->GetAvailableCmdList(D3D12_COMMAND_LIST_TYPE_DIRECT);
        const auto cmdList = cmdListPtr.Get();
        {
            m_linearAllocatorRW.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_SOURCE);
            m_linearAllocatorReadback.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_DEST);
            cmdList->CopyBufferRegion(m_linearAllocatorReadback.GetResource(), 0, m_linearAllocatorRW.GetResource(), 0,
                                      sizeof(LinearAllocator));
        }
        V(cmdList->Close());
        d3d->ExecuteCommandList(cmdList);
        d3d->Flush();

        LinearAllocator allocatorData{};
        m_linearAllocatorReadback.Readback(&allocatorData);
        m_numQuadTreeUpdates = allocatorData.CurrentUpdateIdx;

#if DBG_GUIDING_PRINTING_ENABLED
        CherryPrint("Guiding Allocator: Heap=" << allocatorData.CurrentHeapIdx << ", Tree=" << allocatorData.CurrentTreeIdx << ", Update=" << allocatorData.CurrentUpdateIdx);
#endif

        if (allocatorData.ErrorCode != static_cast<uint32_t>(AllocatorErrorCodes::eNoError))
            CherryPrint("[ERROR] Path Guiding Allocator Exception Thrown! Error Code: " << s_allocatorErrorCodeNames[static_cast<uint32_t>(allocatorData.ErrorCode)]);

        if (crashOnException)
            CherryAssert(allocatorData.ErrorCode == static_cast<uint32_t>(AllocatorErrorCodes::eNoError));

#if !NDEBUG && DBG_GUIDING_PRINTING_ENABLED
        if (m_numQuadTreeUpdates == 0)
            CherryPrint("[WARNING] No Quad Tree updates were found, is this a very difficult to sample scene?");

        Profiler::PopAndPrint();
#endif
    }

    if (updateDirectional && m_numQuadTreeUpdates > 0)
    {
        // Sort updates
        {
#if !NDEBUG && DBG_GUIDING_PRINTING_ENABLED
            Profiler::AddToStack("Guiding: Sort Updates");
            CherryPrint("Guiding: Sorting Updates");
#endif

            const auto cmdListPtr = d3d->GetAvailableCmdList(D3D12_COMMAND_LIST_TYPE_DIRECT);
            const auto cmdList = cmdListPtr.Get();
            {
                heap->Bind(cmdList);

                cmdList->SetComputeRootSignature(m_rootSigBucketSort.Get());

                m_setBucketSort.SetSRV_Buffer(d3d->GetDevice(), 0, 0, &m_quadTreeUpdates, m_numQuadTreeUpdates, sizeof(QuadTreeUpdate));
                m_setBucketSort.SetSRV_Buffer(d3d->GetDevice(), 0, 1, &m_linearAllocatorRW, 1, sizeof(LinearAllocator));
                m_setBucketSort.SetSRV_Buffer(d3d->GetDevice(), 0, 2, &m_sdTreeUpdatesRW, m_quadTreeCount, sizeof(SdTreeUpdate));
                m_setBucketSort.SetUAV_Buffer(d3d->GetDevice(), 0, 0, &m_bucketInfo, m_quadTreeCount, sizeof(BucketInfo));
                m_setBucketSort.SetUAV_Buffer(d3d->GetDevice(), 0, 1, &m_quadTreeUpdatesSorted, m_numQuadTreeUpdates, sizeof(QuadTreeUpdate));

                m_setBucketSort.TransitionAllSRVToShaderResource(cmdList);
                m_setBucketSort.SetDescriptorTables_Compute(cmdList);

                cmdList->SetPipelineState(m_pipelineBucketOffsets.GetPSO());
                DispatchOverRegion(cmdList, 1, 1);

                m_bucketInfo.UavBarrier(cmdList);

                cmdList->SetPipelineState(m_pipelineBucketScatter.GetPSO());
                DispatchOverRegion(cmdList, 64, m_numQuadTreeUpdates);

                m_quadTreeUpdatesSorted.UavBarrier(cmdList);
                m_bucketInfo.UavBarrier(cmdList);
            }
            V(cmdList->Close());
            d3d->ExecuteCommandList(cmdList);
            d3d->Flush();

#if !NDEBUG && DBG_GUIDING_PRINTING_ENABLED
            Profiler::PopAndPrint();
#endif
        }

#ifndef NDEBUG
        CheckForException(d3d, true, crashOnException);
#endif

        // Update QuadTrees (No Rebuild)
        {
#if !NDEBUG && DBG_GUIDING_PRINTING_ENABLED
            Profiler::AddToStack("Guiding: Propagate");
            CherryPrint("Guiding: Propagating Flux");
#endif

            const auto cmdListPtr = d3d->GetAvailableCmdList(D3D12_COMMAND_LIST_TYPE_DIRECT);
            const auto cmdList = cmdListPtr.Get();
            {
                heap->Bind(cmdList);

                cmdList->SetComputeRootSignature(m_rootSigPropagate.Get());

                CherryAssert(m_quadHeapNodeCount > 0);

                CbvQuadTree cbv{};
                cbv.HeapNodeCount = m_quadHeapNodeCount;
                m_rootConstantsPropagate.Bind_Compute(cmdList, &cbv);

                m_setPropagate.SetSRV_Buffer(d3d->GetDevice(), 0, 0, &m_quadTreeUpdatesSorted, m_numQuadTreeUpdates, sizeof(QuadTreeUpdate));
                m_setPropagate.SetSRV_Buffer(d3d->GetDevice(), 0, 1, &m_bucketInfo, m_quadTreeCount, sizeof(BucketInfo));
                m_setPropagate.SetSRV_Buffer(d3d->GetDevice(), 0, 2, &m_sdTreeUpdatesRW, m_quadTreeCount, sizeof(SdTreeUpdate));
                m_setPropagate.SetUAV_Buffer(d3d->GetDevice(), 0, 0, &m_linearAllocatorRW, 1, sizeof(LinearAllocator));
                m_setPropagate.SetUAV_Buffer(d3d->GetDevice(), 0, 1, currentHeap, QUAD_TREE_HEAP_SIZE, sizeof(QuadTreeNode));
                m_setPropagate.SetUAV_Buffer(d3d->GetDevice(), 0, 2, nextHeap, QUAD_TREE_HEAP_SIZE, sizeof(QuadTreeNode));
                m_setPropagate.SetUAV_Buffer(d3d->GetDevice(), 0, 3, &m_quadTrees, MAX_QUAD_TREE_COUNT, sizeof(QuadTree));

                m_setPropagate.TransitionAllSRVToShaderResource(cmdList);
                m_setPropagate.SetDescriptorTables_Compute(cmdList);

                cmdList->SetPipelineState(m_pipelinePropagate.GetPSO());
                DispatchOverRegion(cmdList, 64, m_quadHeapNodeCount);
            }
            V(cmdList->Close());
            d3d->ExecuteCommandList(cmdList);
            d3d->Flush();

#if !NDEBUG && DBG_GUIDING_PRINTING_ENABLED
            Profiler::PopAndPrint();
#endif
        }

#ifndef NDEBUG
        CheckForException(d3d, true, crashOnException);
#endif
    }

    resetCounters(d3d, false);

#if !NDEBUG && DBG_GUIDING_PRINTING_ENABLED
    Profiler::PopAndPrint();
#endif
}

void GuidingManager::UpdateAndRebuildTrees(D3D* d3d, const Heap* heap, const bool updateSpatial, const bool updateDirectional, const bool crashOnException)
{
#if !NDEBUG && DBG_GUIDING_PRINTING_ENABLED
    Profiler::AddToStack("Guiding: Update & Rebuild");
    CherryPrint("Updating Guiding Data Structure, Iteration: " << m_iterationIndex);
#endif

    D12Resource* currentHeap = (m_iterationIndex & 1) == 0 ? &m_quadTreeHeapPing : &m_quadTreeHeapPong;
    D12Resource* nextHeap = (m_iterationIndex & 1) == 0 ? &m_quadTreeHeapPong : &m_quadTreeHeapPing;

    // Readback Updates
    {
#if !NDEBUG && DBG_GUIDING_PRINTING_ENABLED
        Profiler::AddToStack("Guiding: Readback Updates");
#endif

        UploadHeap uploadHeap;
        uploadHeap.Init(d3d->GetDevice(), Align(m_sdTreeUpdatesRW.GetIntermediateSize(), 512));

        d3d->Flush();
        const auto cmdListPtr = d3d->GetAvailableCmdList(D3D12_COMMAND_LIST_TYPE_DIRECT);
        const auto cmdList = cmdListPtr.Get();
        {
            m_sdTreeUpdatesRW.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_SOURCE);
            m_sdTreeUpdatesReadback.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_DEST);
            cmdList->CopyBufferRegion(m_sdTreeUpdatesReadback.GetResource(), 0, m_sdTreeUpdatesRW.GetResource(), 0,
                                      sizeof(SdTreeUpdate) * MAX_QUAD_TREE_COUNT);

            m_linearAllocatorRW.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_SOURCE);
            m_linearAllocatorReadback.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_DEST);
            cmdList->CopyBufferRegion(m_linearAllocatorReadback.GetResource(), 0, m_linearAllocatorRW.GetResource(), 0,
                                      sizeof(LinearAllocator));
        }
        V(cmdList->Close());
        d3d->ExecuteCommandList(cmdList);
        d3d->Flush();

        m_sdTreeUpdatesReadback.Readback(m_cpuSdTreeUpdates.data());

        LinearAllocator allocatorData{};
        m_linearAllocatorReadback.Readback(&allocatorData);
        m_numQuadTreeUpdates = allocatorData.CurrentUpdateIdx;

        uint32_t totalQuadTreeUpdates = 0;
        for (uint32_t i = 0; i < m_quadTreeCount; i++)
        {
            totalQuadTreeUpdates += m_cpuSdTreeUpdates[i].NumQuadTreeUpdates;

            if (m_cpuSdTreeUpdates[i].NumQuadTreeUpdates > MAX_UPDATES_PER_TREE_SEARCHED)
                CherryPrint("[WARNING] More updates in tree " << i << " than are able to be searched! (" << m_cpuSdTreeUpdates[i].NumQuadTreeUpdates << ")");
        }
        CherryAssert(totalQuadTreeUpdates == m_numQuadTreeUpdates);
        CherryAssert(m_quadTreeCount == allocatorData.CurrentTreeIdx);

#if !NDEBUG && DBG_GUIDING_PRINTING_ENABLED
        if (m_numQuadTreeUpdates == 0)
            CherryPrint("[WARNING] No Quad Tree updates were found, is this a very difficult to sample scene?");

        CherryPrint("Guiding Allocator: Heap=" << allocatorData.CurrentHeapIdx << ", Tree=" << allocatorData.CurrentTreeIdx << ", Update=" << allocatorData.CurrentUpdateIdx);

        if (allocatorData.ErrorCode != static_cast<uint32_t>(AllocatorErrorCodes::eNoError))
            CherryPrint("[ERROR] Path Guiding Allocator Exception Thrown! Error Code: " << s_allocatorErrorCodeNames[static_cast<uint32_t>(allocatorData.ErrorCode)]);

        Profiler::PopAndPrint();
#endif

        if (crashOnException)
            CherryAssert(allocatorData.ErrorCode == static_cast<uint32_t>(AllocatorErrorCodes::eNoError));
    }

    if (updateDirectional)
    {
        // Sort updates
        if (m_numQuadTreeUpdates > 0)
        {
#if !NDEBUG && DBG_GUIDING_PRINTING_ENABLED
            Profiler::AddToStack("Guiding: Sort Updates");
            CherryPrint("Guiding: Sorting Updates");
#endif

            const auto cmdListPtr = d3d->GetAvailableCmdList(D3D12_COMMAND_LIST_TYPE_DIRECT);
            const auto cmdList = cmdListPtr.Get();
            {
                heap->Bind(cmdList);

                cmdList->SetComputeRootSignature(m_rootSigBucketSort.Get());

                m_setBucketSort.SetSRV_Buffer(d3d->GetDevice(), 0, 0, &m_quadTreeUpdates, m_numQuadTreeUpdates, sizeof(QuadTreeUpdate));
                m_setBucketSort.SetSRV_Buffer(d3d->GetDevice(), 0, 1, &m_linearAllocatorRW, 1, sizeof(LinearAllocator));
                m_setBucketSort.SetSRV_Buffer(d3d->GetDevice(), 0, 2, &m_sdTreeUpdatesRW, m_quadTreeCount, sizeof(SdTreeUpdate));
                m_setBucketSort.SetUAV_Buffer(d3d->GetDevice(), 0, 0, &m_bucketInfo, m_quadTreeCount, sizeof(BucketInfo));
                m_setBucketSort.SetUAV_Buffer(d3d->GetDevice(), 0, 1, &m_quadTreeUpdatesSorted, m_numQuadTreeUpdates, sizeof(QuadTreeUpdate));

                m_setBucketSort.TransitionAllSRVToShaderResource(cmdList);
                m_setBucketSort.SetDescriptorTables_Compute(cmdList);

                cmdList->SetPipelineState(m_pipelineBucketOffsets.GetPSO());
                DispatchOverRegion(cmdList, 1, 1);

                m_bucketInfo.UavBarrier(cmdList);

                cmdList->SetPipelineState(m_pipelineBucketScatter.GetPSO());
                DispatchOverRegion(cmdList, 64, m_numQuadTreeUpdates);

                m_quadTreeUpdatesSorted.UavBarrier(cmdList);
                m_bucketInfo.UavBarrier(cmdList);
            }
            V(cmdList->Close());
            d3d->ExecuteCommandList(cmdList); // TODO: Flushing not required here if use UAV barrier!!
            d3d->Flush();

#if !NDEBUG && DBG_GUIDING_PRINTING_ENABLED
            Profiler::PopAndPrint();
#endif
        }

#ifndef NDEBUG
        CheckForException(d3d, true, crashOnException);
#endif

        // Update QuadTrees (No Rebuild)
        if (m_numQuadTreeUpdates > 0)
        {
#if !NDEBUG && DBG_GUIDING_PRINTING_ENABLED
            Profiler::AddToStack("Guiding: Propagate");
            CherryPrint("Guiding: Propagating Flux");
#endif

            const auto cmdListPtr = d3d->GetAvailableCmdList(D3D12_COMMAND_LIST_TYPE_DIRECT);
            const auto cmdList = cmdListPtr.Get();
            {
                heap->Bind(cmdList);

                cmdList->SetComputeRootSignature(m_rootSigPropagate.Get());

                CherryAssert(m_quadHeapNodeCount > 0);

                CbvQuadTree cbv{};
                cbv.HeapNodeCount = m_quadHeapNodeCount;
                m_rootConstantsPropagate.Bind_Compute(cmdList, &cbv);

                m_setPropagate.SetSRV_Buffer(d3d->GetDevice(), 0, 0, &m_quadTreeUpdatesSorted, m_numQuadTreeUpdates, sizeof(QuadTreeUpdate));
                m_setPropagate.SetSRV_Buffer(d3d->GetDevice(), 0, 1, &m_bucketInfo, m_quadTreeCount, sizeof(BucketInfo));
                m_setPropagate.SetSRV_Buffer(d3d->GetDevice(), 0, 2, &m_sdTreeUpdatesRW, m_quadTreeCount, sizeof(SdTreeUpdate));
                m_setPropagate.SetUAV_Buffer(d3d->GetDevice(), 0, 0, &m_linearAllocatorRW, 1, sizeof(LinearAllocator));
                m_setPropagate.SetUAV_Buffer(d3d->GetDevice(), 0, 1, currentHeap, QUAD_TREE_HEAP_SIZE, sizeof(QuadTreeNode));
                m_setPropagate.SetUAV_Buffer(d3d->GetDevice(), 0, 2, nextHeap, QUAD_TREE_HEAP_SIZE, sizeof(QuadTreeNode));
                m_setPropagate.SetUAV_Buffer(d3d->GetDevice(), 0, 3, &m_quadTrees, MAX_QUAD_TREE_COUNT, sizeof(QuadTree));

                m_setPropagate.TransitionAllSRVToShaderResource(cmdList);
                m_setPropagate.SetDescriptorTables_Compute(cmdList);

                cmdList->SetPipelineState(m_pipelinePropagate.GetPSO());
                DispatchOverRegion(cmdList, 64, m_quadHeapNodeCount);
            }
            V(cmdList->Close());
            d3d->ExecuteCommandList(cmdList);
            d3d->Flush();

#if !NDEBUG && DBG_GUIDING_PRINTING_ENABLED
            Profiler::PopAndPrint();
#endif
        }

#ifndef NDEBUG
        CheckForException(d3d, true, crashOnException);
#endif

        // Update & Rebuild QuadTrees
        {
#if !NDEBUG && DBG_GUIDING_PRINTING_ENABLED
            Profiler::AddToStack("Guiding: Rebuild Quad-Trees");
            CherryPrint("Guiding: Rebuilding Trees");
#endif

            const auto cmdListPtr = d3d->GetAvailableCmdList(D3D12_COMMAND_LIST_TYPE_DIRECT);
            const auto cmdList = cmdListPtr.Get();
            {
                heap->Bind(cmdList);

                cmdList->SetComputeRootSignature(m_rootSigPropagate.Get());

                CherryAssert(m_quadTreeCount > 0);

                m_setPropagate.SetSRV_Buffer(d3d->GetDevice(), 0, 0, &m_quadTreeUpdatesSorted, std::max(1u, m_numQuadTreeUpdates), sizeof(QuadTreeUpdate));
                m_setPropagate.SetSRV_Buffer(d3d->GetDevice(), 0, 1, &m_bucketInfo, m_quadTreeCount, sizeof(BucketInfo));
                m_setPropagate.SetSRV_Buffer(d3d->GetDevice(), 0, 2, &m_sdTreeUpdatesRW, m_quadTreeCount, sizeof(SdTreeUpdate));
                m_setPropagate.SetUAV_Buffer(d3d->GetDevice(), 0, 0, &m_linearAllocatorRW, 1, sizeof(LinearAllocator));
                m_setPropagate.SetUAV_Buffer(d3d->GetDevice(), 0, 1, currentHeap, QUAD_TREE_HEAP_SIZE, sizeof(QuadTreeNode));
                m_setPropagate.SetUAV_Buffer(d3d->GetDevice(), 0, 2, nextHeap, QUAD_TREE_HEAP_SIZE, sizeof(QuadTreeNode));
                m_setPropagate.SetUAV_Buffer(d3d->GetDevice(), 0, 3, &m_quadTrees, MAX_QUAD_TREE_COUNT, sizeof(QuadTree));

                m_setPropagate.TransitionAllSRVToShaderResource(cmdList);
                m_setPropagate.SetDescriptorTables_Compute(cmdList);

                cmdList->SetPipelineState(m_pipelineRebuild.GetPSO());
                DispatchOverRegion(cmdList, 64, m_quadTreeCount);
            }
            V(cmdList->Close());
            d3d->ExecuteCommandList(cmdList);
            d3d->Flush();

#if !NDEBUG && DBG_GUIDING_PRINTING_ENABLED
            Profiler::PopAndPrint();
#endif
        }

#ifndef NDEBUG
        CheckForException(d3d, true, crashOnException);
#endif
    }

    if (updateSpatial)
    {
#if !NDEBUG && DBG_GUIDING_PRINTING_ENABLED
        Profiler::AddToStack("Guiding: Update Spatial-Tree");
        CherryPrint("Guiding: Updating SD-Tree");
#endif

        m_sdUploadHeap.FreeAssignedData();

        // Update SD-Tree
        {
            const float splitVertexCountThreshold = GUIDING_SPATIAL_SPLIT_C * std::exp2(0.5f * static_cast<float>(m_iterationIndex));
            updateSpatialNode(d3d, heap, 0, 0, splitVertexCountThreshold, crashOnException);

            d3d->Flush();
            const auto cmdListPtr = d3d->GetAvailableCmdList(D3D12_COMMAND_LIST_TYPE_DIRECT);
            const auto cmdList = cmdListPtr.Get();
            {
                m_sdTree.UploadBuffer(cmdList, &m_sdUploadHeap, m_cpuSdTree.data(), m_sdTreeNodeCount * sizeof(SdTreeNode));

                m_linearAllocatorRW.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_SOURCE);
                m_linearAllocatorReadback.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_DEST);
                cmdList->CopyBufferRegion(m_linearAllocatorReadback.GetResource(), 0, m_linearAllocatorRW.GetResource(), 0, sizeof(LinearAllocator));
            }
            V(cmdList->Close());
            d3d->ExecuteCommandList(cmdList);
            d3d->Flush();
        }

#if !NDEBUG && DBG_GUIDING_PRINTING_ENABLED
        Profiler::PopAndPrint();
#endif

#ifndef NDEBUG
        CheckForException(d3d, true, crashOnException);
#endif
    }

    // Get new total node count
    {
        LinearAllocator allocatorData{};
        m_linearAllocatorReadback.Readback(&allocatorData);
        m_quadHeapNodeCount = allocatorData.CurrentHeapIdx;

        CherryAssert(m_quadHeapNodeCount > 0);
        CherryAssert(m_quadHeapNodeCount < QUAD_TREE_HEAP_SIZE);
    }

    resetCounters(d3d, true);

    m_iterationIndex++;

#if !NDEBUG && DBG_GUIDING_PRINTING_ENABLED
    Profiler::PopAndPrint();
#endif
}
