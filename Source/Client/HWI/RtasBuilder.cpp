//
// Created by fionaw on 01/06/2026.
//

#include "System/pch.h"
#include "HWI/RtasBuilder.h"

#include "HWI/D3D.h"
#include "Scene/InstanceData.h"
#include "Utils/D3DUtils.h"
#include "Utils/Helper.h"

void RtasBuilder::FlushAndBuild(D3D* d3d, Scene* scene, const bool isAnimationEnabled, const std::vector<ObjectInstance>& objectInstances)
{
    // Note: Direct queue is required as you can't transition from D3D12_RESOURCE_STATE_INDEX_BUFFER in a compute queue. Buffer may be left in that state from previous rasterization passes
    d3d->Flush();
    const auto cmdListPtr = d3d->GetAvailableCmdList(D3D12_COMMAND_LIST_TYPE_DIRECT);
    const auto cmdList = cmdListPtr.Get();
    {
        ComPtr<ID3D12Device5> device5;
        V(d3d->GetDevice()->QueryInterface(IID_PPV_ARGS(&device5)));
        ComPtr<ID3D12GraphicsCommandList4> cmdList4;
        V(cmdList->QueryInterface(IID_PPV_ARGS(&cmdList4)));

        Build(device5.Get(), cmdList4.Get(), scene, isAnimationEnabled, objectInstances);
    }
    V(cmdList->Close());
    d3d->ExecuteCommandList(cmdList);
    d3d->Flush();
}

void RtasBuilder::Build(ID3D12Device5* device, ID3D12GraphicsCommandList4* cmdList, Scene* scene, const bool isAnimationEnabled, const std::vector<ObjectInstance>& objectInstances)
{
    CherryPrint("Building RTAS...");

    D12Resource* vertexBuffer = isAnimationEnabled ? &scene->GPU.MegaBufferVertexSkinned : &scene->GPU.MegaBufferVertexBind;

    vertexBuffer->Transition(cmdList, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    scene->GPU.MegaBufferIndex.Transition(cmdList, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

    m_blasList.clear();

    m_uploadHeap = {};
    const size_t instanceSizeInternal = sizeof(D3D12_RAYTRACING_INSTANCE_DESC) * objectInstances.size();
    m_uploadHeap.Init(device, Align(instanceSizeInternal, 512));

    for (int i = 0; i < scene->CPU.ObjectCount; i++)
    {
        const Object& obj = scene->CPU.Objects[i];
        buildBlas(device, cmdList, vertexBuffer->GetResource(), scene->GPU.MegaBufferIndex.GetResource(), &obj, isAnimationEnabled);
    }

    std::vector<D3D12_RAYTRACING_INSTANCE_DESC> blasInstances;
    for (int i = 0; i < objectInstances.size(); i++)
    {
        const uint32_t objIdx = objectInstances[i].ObjectIndex;
        CherryAssert(objIdx < m_blasList.size());
        const D12Resource& blasResult = m_blasList[objIdx].Result;

        XMFLOAT3X4 M3x4{};
        XMStoreFloat3x4(&M3x4, objectInstances[i].M);

        D3D12_RAYTRACING_INSTANCE_DESC blasInstance = {};
        for (int c = 0; c < 3; c++)
            for (int r = 0; r < 4; r++)
                blasInstance.Transform[c][r] = M3x4.m[c][r];
        blasInstance.InstanceID = i;
        blasInstance.InstanceContributionToHitGroupIndex = 0;
        blasInstance.InstanceMask = 0xFF;
        blasInstance.AccelerationStructure = blasResult.GetResource()->GetGPUVirtualAddress();
        blasInstance.Flags = D3D12_RAYTRACING_INSTANCE_FLAG_NONE;
        blasInstances.emplace_back(blasInstance);
    }

    buildTlas(device, cmdList, blasInstances);

    CherryPrint("RTAS Built.");
}

void RtasBuilder::buildBlas(ID3D12Device5* device, ID3D12GraphicsCommandList4* cmdList, ID3D12Resource* vertexBuffer, ID3D12Resource* indexBuffer, const Object* object, bool isAnimationEnabled)
{
    BlasEntry entry = {};
    entry.GeomDesc = {};
    
    entry.GeomDesc.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
    entry.GeomDesc.Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;

    const size_t vertexByteOffset = object->MegaBufferVertexOffset * sizeof(Vertex);
    const size_t indexByteOffset = object->MegaBufferIndexOffset * sizeof(uint32_t);

    CherryAssert(vertexBuffer);
    CherryAssert(vertexBuffer->GetGPUVirtualAddress());
    CherryAssert(vertexByteOffset < vertexBuffer->GetDesc().Width);
    CherryAssert(indexByteOffset < indexBuffer->GetDesc().Width);

    entry.GeomDesc.Triangles.VertexBuffer.StartAddress = vertexBuffer->GetGPUVirtualAddress() + vertexByteOffset;
    entry.GeomDesc.Triangles.VertexBuffer.StrideInBytes = sizeof(Vertex);
    entry.GeomDesc.Triangles.VertexCount = object->VertexCount;
    entry.GeomDesc.Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;

    entry.GeomDesc.Triangles.IndexBuffer = indexBuffer->GetGPUVirtualAddress() + indexByteOffset;
    entry.GeomDesc.Triangles.IndexFormat = DXGI_FORMAT_R32_UINT;
    entry.GeomDesc.Triangles.IndexCount = object->IndexCount;

    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs = {};
    inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
    if (isAnimationEnabled)
        inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_UPDATE | D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD;
    else
        inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
    inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
    inputs.NumDescs = 1;
    inputs.pGeometryDescs = &entry.GeomDesc;

    // Compute GPU memory size needed
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO prebuildInfo = {};
    device->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &prebuildInfo);

    CherryAssert(prebuildInfo.ScratchDataSizeInBytes > 0);
    CherryAssert(prebuildInfo.ResultDataMaxSizeInBytes > 0);

    entry.Scratch.Init_Buffer("BLAS Scratch", device, prebuildInfo.ScratchDataSizeInBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    entry.Result.Init_Buffer("BLAS Result", device, prebuildInfo.ResultDataMaxSizeInBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, false, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);

    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC buildDesc = {};
    buildDesc.Inputs = inputs;
    buildDesc.ScratchAccelerationStructureData = entry.Scratch.GetResource()->GetGPUVirtualAddress();
    buildDesc.DestAccelerationStructureData = entry.Result.GetResource()->GetGPUVirtualAddress();

    cmdList->BuildRaytracingAccelerationStructure(&buildDesc, 0, nullptr);

    D3D12_RESOURCE_BARRIER barrier = {};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    barrier.UAV.pResource = nullptr;
    cmdList->ResourceBarrier(1, &barrier);

    m_blasList.emplace_back(std::move(entry));
}

void RtasBuilder::buildTlas(ID3D12Device5* device, ID3D12GraphicsCommandList4* cmdList, const std::vector<D3D12_RAYTRACING_INSTANCE_DESC>& blasInstances)
{
    const UINT64 bufferSize = sizeof(D3D12_RAYTRACING_INSTANCE_DESC) * blasInstances.size();

    m_tlasInstanceBuffer.Release();
    m_tlasInstanceBuffer.Init_Buffer("TLAS Instance Upload Buffer", device, bufferSize);
    m_tlasInstanceBuffer.UploadBuffer(cmdList, &m_uploadHeap, blasInstances.data(), bufferSize);
    m_tlasInstanceBuffer.Transition(cmdList, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

    // Note: Rigid body animation not supported, so TLAS never needs to be rebuilt

    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs = {};
    inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
    inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
    inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
    inputs.NumDescs = static_cast<UINT>(blasInstances.size());
    inputs.InstanceDescs = m_tlasInstanceBuffer.GetResource()->GetGPUVirtualAddress();

    // Compute GPU memory size needed
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO prebuildInfo = {};
    device->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &prebuildInfo);

    m_tlasScratch.Release();
    m_tlasScratch.Init_Buffer("TLAS Scratch", device, prebuildInfo.ScratchDataSizeInBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);

    m_tlasResult.Release();
    m_tlasResult.Init_Buffer("TLAS Result", device, prebuildInfo.ResultDataMaxSizeInBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, false, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);

    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC buildDesc = {};
    buildDesc.Inputs = inputs;
    buildDesc.ScratchAccelerationStructureData = m_tlasScratch.GetResource()->GetGPUVirtualAddress();
    buildDesc.DestAccelerationStructureData = m_tlasResult.GetResource()->GetGPUVirtualAddress();

    cmdList->BuildRaytracingAccelerationStructure(&buildDesc, 0, nullptr);

    D3D12_RESOURCE_BARRIER barrier = {};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    barrier.UAV.pResource = nullptr;
    cmdList->ResourceBarrier(1, &barrier);
}

void RtasBuilder::updateBlas(ID3D12GraphicsCommandList4* cmdList, const BlasEntry& entry)
{
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs = {};
    inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
    inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_UPDATE | D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PERFORM_UPDATE | D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD;
    inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
    inputs.NumDescs = 1;
    inputs.pGeometryDescs = &entry.GeomDesc;

    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC buildDesc = {};
    buildDesc.Inputs = inputs;

    buildDesc.SourceAccelerationStructureData = entry.Result.GetResource()->GetGPUVirtualAddress();
    buildDesc.DestAccelerationStructureData = entry.Result.GetResource()->GetGPUVirtualAddress();

    buildDesc.ScratchAccelerationStructureData = entry.Scratch.GetResource()->GetGPUVirtualAddress();

    cmdList->BuildRaytracingAccelerationStructure(&buildDesc, 0, nullptr);

    D3D12_RESOURCE_BARRIER barrier = {};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    barrier.UAV.pResource = nullptr;
    cmdList->ResourceBarrier(1, &barrier);
}

void RtasBuilder::Update(ID3D12GraphicsCommandList4* cmdList, Scene* scene)
{
    scene->GPU.MegaBufferVertexSkinned.Transition(cmdList, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    scene->GPU.MegaBufferIndex.Transition(cmdList, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

    for (int i = 0; i < m_blasList.size(); i++)
    {
        updateBlas(cmdList, m_blasList[i]);
    }

    D3D12_RESOURCE_BARRIER barrier = {};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    barrier.UAV.pResource = nullptr;
    cmdList->ResourceBarrier(1, &barrier);
}
