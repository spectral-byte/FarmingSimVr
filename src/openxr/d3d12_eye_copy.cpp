#include "d3d12_eye_copy.h"
#include "core/dll_lifecycle.h"
#include "core/hresult_text.h"
#include "core/logger.h"
#include "core/perf_trace.h"
#include <algorithm>
#include <utility>

namespace fs25vr {

D3D12EyeCopy::~D3D12EyeCopy() {
    if (!IsProcessTerminating()) return;
    m_fence.Detach();
    m_clearCommandList.Detach();
    m_clearAllocator.Detach();
    m_clearRtvHeap.Detach();
    for (uint32_t r = 0; r < kRingSize; ++r) {
        m_copyCommandLists[r].Detach();
        m_copyAllocators[r].Detach();
    }
    m_timestampHeap.Detach();
    m_timestampReadback.Detach();
    m_fenceEvent.Release();
}

void D3D12EyeCopy::SetDeviceAndQueue(ID3D12Device* device, ID3D12CommandQueue* queue) {
    if (m_device != device || m_queue != queue) {
        Release();
        m_deviceLostLogged = false;
    }
    m_device = device;
    m_queue = queue;
}

void D3D12EyeCopy::LogDeviceLost() {
    if (m_deviceLostLogged) return;
    m_deviceLostLogged = true;
    const HRESULT reason = m_device ? m_device->GetDeviceRemovedReason() : S_OK;
    LogError("D3D12EyeCopy: The copy fence reads as lost; the D3D12 device's removed reason is " + HresultHex(reason) + ".");
}

bool D3D12EyeCopy::WaitForFenceValue(uint64_t fenceValue) {
    if (!m_fence || fenceValue == 0) return true;
    if (fenceValue == UINT64_MAX) return false;
    const UINT64 completed = m_fence->GetCompletedValue();
    if (completed == UINT64_MAX) {
        LogDeviceLost();
        return false;
    }
    m_deviceLostLogged = false;
    if (completed >= fenceValue) return true;
    if (!m_fenceEvent.IsValid()) return false;
    if (FAILED(m_fence->SetEventOnCompletion(fenceValue, m_fenceEvent.Get()))) {
        return false;
    }
    return WaitForSingleObject(m_fenceEvent.Get(), kFenceWaitTimeoutMs) == WAIT_OBJECT_0;
}

void D3D12EyeCopy::Release() {
    const bool fenceWaited = !m_signalFailed && WaitForFenceValue(m_currentFenceValue);
    m_signalFailed = false;
    m_currentFenceValue = 0;
    m_clearFenceValue = 0;
    if (fenceWaited) {
        m_fence.Reset();
        m_clearCommandList.Reset();
        m_clearAllocator.Reset();
        m_clearRtvHeap.Reset();
        for (uint32_t r = 0; r < kRingSize; ++r) {
            m_copyFenceValues[r] = 0;
            m_copyCommandLists[r].Reset();
            m_copyAllocators[r].Reset();
            m_timestampPending[r] = false;
            m_copySubmitNs[r] = 0;
        }
        if (m_timestampReadback && m_timestampReadbackMapped) {
            const D3D12_RANGE written{0, 0};
            m_timestampReadback->Unmap(0, &written);
        }
        m_timestampReadbackMapped = nullptr;
        m_timestampHeap.Reset();
        m_timestampReadback.Reset();
        m_fenceEvent.Close();
    } else {
        m_fence.Detach();
        m_clearCommandList.Detach();
        m_clearAllocator.Detach();
        m_clearRtvHeap.Detach();
        for (uint32_t r = 0; r < kRingSize; ++r) {
            m_copyFenceValues[r] = 0;
            m_copyCommandLists[r].Detach();
            m_copyAllocators[r].Detach();
            m_timestampPending[r] = false;
            m_copySubmitNs[r] = 0;
        }
        m_timestampReadbackMapped = nullptr;
        m_timestampHeap.Detach();
        m_timestampReadback.Detach();
        m_fenceEvent.Release();
    }
    m_timestampsFailed = false;
    m_gpuTimestampFrequency = 0;
    m_gpuCalibrationTicks = 0;
    m_gpuCalibrationCpuNs = 0;
    m_copiesSinceCalibration = 0;
    m_ringIndex = 0;
}

bool D3D12EyeCopy::EnsureFence() {
    if (!m_device) return false;
    if (!m_fence) {
        if (FAILED(m_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_fence))) || !m_fence) {
            return false;
        }
        m_currentFenceValue = 0;
        m_clearFenceValue = 0;
        for (uint32_t r = 0; r < kRingSize; ++r) {
            m_copyFenceValues[r] = 0;
        }
    }
    if (!m_fenceEvent.IsValid()) {
        m_fenceEvent = ScopedEventHandle::Create(nullptr, FALSE, FALSE, nullptr);
        if (!m_fenceEvent.IsValid()) {
            return false;
        }
    }
    return true;
}

bool D3D12EyeCopy::EnsureTimestamps() {
    if (m_timestampHeap && m_timestampReadback && m_timestampReadbackMapped) return true;
    if (m_timestampsFailed || !m_device || !m_queue || !m_fence) return false;

    D3D12_QUERY_HEAP_DESC heapDesc{};
    heapDesc.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    heapDesc.Count = kRingSize * 2;
    D3D12_HEAP_PROPERTIES props{};
    props.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = kRingSize * 2 * sizeof(uint64_t);
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    UINT64 frequency = 0;
    void* mapped = nullptr;
    const D3D12_RANGE readRange{0, 0};
    if (FAILED(m_device->CreateQueryHeap(&heapDesc, IID_PPV_ARGS(&m_timestampHeap))) ||
        FAILED(m_device->CreateCommittedResource(&props, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
                                                 nullptr, IID_PPV_ARGS(&m_timestampReadback))) ||
        FAILED(m_timestampReadback->Map(0, &readRange, &mapped)) || !mapped ||
        FAILED(m_queue->GetTimestampFrequency(&frequency)) || frequency == 0) {
        LogWarn("OpenXrManager: GPU timestamps unavailable; vrPerfTrace logs no GPU eye copy timing");
        if (m_timestampReadback && mapped) {
            const D3D12_RANGE written{0, 0};
            m_timestampReadback->Unmap(0, &written);
        }
        m_timestampReadbackMapped = nullptr;
        m_timestampHeap.Reset();
        m_timestampReadback.Reset();
        m_timestampsFailed = true;
        return false;
    }
    m_timestampReadbackMapped = mapped;
    m_gpuTimestampFrequency = frequency;
    m_copiesSinceCalibration = 0;
    PerfTrace::Instance().SetGpuTimestampFrequency(frequency);
    return true;
}

void D3D12EyeCopy::ReportTimestamps(uint32_t ringSlot) {
    if (!m_timestampPending[ringSlot]) return;
    m_timestampPending[ringSlot] = false;
    if (!m_timestampReadbackMapped || !PerfTrace::Instance().IsActive()) return;

    const uint64_t* stamps = static_cast<const uint64_t*>(m_timestampReadbackMapped) + ringSlot * 2;
    const uint64_t start = stamps[0];
    const uint64_t end = stamps[1];
    if (end < start) return;

    if (m_copiesSinceCalibration++ % 64 == 0) {
        UINT64 gpuTicks = 0;
        UINT64 cpuQpc = 0;
        if (SUCCEEDED(m_queue->GetClockCalibration(&gpuTicks, &cpuQpc))) {
            m_gpuCalibrationTicks = gpuTicks;
            m_gpuCalibrationCpuNs = QpcTicksToNanoseconds(static_cast<int64_t>(cpuQpc), QpcFrequency());
        }
    }
    PerfTrace& trace = PerfTrace::Instance();
    trace.AddSample(PerfSection::GpuEyeCopy, GpuTicksToNanoseconds(end - start, m_gpuTimestampFrequency));
    if (m_gpuCalibrationTicks != 0) {
        const int64_t startNs = GpuTimestampToCpuNanoseconds(start, m_gpuTimestampFrequency, m_gpuCalibrationTicks,
                                                             m_gpuCalibrationCpuNs);
        trace.AddSample(PerfSection::GpuQueueLag, startNs - m_copySubmitNs[ringSlot]);
    }
}

void D3D12EyeCopy::Copy(ID3D12Resource* backBuffer, ID3D12Resource* destTexture, uint32_t scWidth, uint32_t scHeight) {
    if (!backBuffer || !m_device || !m_queue) {
        return;
    }
    if (!EnsureFence()) {
        return;
    }

    uint32_t ringSlot = m_ringIndex;
    m_ringIndex = (m_ringIndex + 1) % kRingSize;

    if (!m_copyAllocators[ringSlot]) {
        m_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&m_copyAllocators[ringSlot]));
    }
    if (!m_copyCommandLists[ringSlot] && m_copyAllocators[ringSlot]) {
        if (SUCCEEDED(m_device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, m_copyAllocators[ringSlot].Get(), nullptr, IID_PPV_ARGS(&m_copyCommandLists[ringSlot])))) {
            if (FAILED(m_copyCommandLists[ringSlot]->Close())) {
                m_copyCommandLists[ringSlot].Reset();
            }
        }
    }

    auto& curAllocator = m_copyAllocators[ringSlot];
    auto& curCommandList = m_copyCommandLists[ringSlot];

    if (!(curCommandList && curAllocator && destTexture)) {
        return;
    }

    uint64_t waitVal = m_copyFenceValues[ringSlot];
    {
        PerfScope fenceTiming(PerfSection::CopyFenceWait);
        if (!WaitForFenceValue(waitVal)) {
            return;
        }
    }
    ReportTimestamps(ringSlot);
    const bool timed = PerfTrace::Instance().IsActive() && EnsureTimestamps();

    if (FAILED(curAllocator->Reset())) {
        return;
    }
    if (FAILED(curCommandList->Reset(curAllocator.Get(), nullptr))) {
        return;
    }

    D3D12_RESOURCE_BARRIER barriers[2]{};
    barriers[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barriers[0].Transition.pResource = backBuffer;
    barriers[0].Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    barriers[0].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    barriers[0].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;

    barriers[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barriers[1].Transition.pResource = destTexture;
    barriers[1].Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    barriers[1].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
    barriers[1].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;

    if (timed) {
        curCommandList->EndQuery(m_timestampHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, ringSlot * 2);
    }
    curCommandList->ResourceBarrier(2, barriers);

    D3D12_RESOURCE_DESC srcDesc = backBuffer->GetDesc();
    if (srcDesc.Width == scWidth && srcDesc.Height == scHeight) {
        curCommandList->CopyResource(destTexture, backBuffer);
    } else {
        D3D12_RESOURCE_DESC dstDesc = destTexture->GetDesc();
        if (m_sizeMismatchHandler) {
            m_sizeMismatchHandler(srcDesc.Width, srcDesc.Height, dstDesc.Width, dstDesc.Height);
        }
        D3D12_TEXTURE_COPY_LOCATION dstLoc{};
        dstLoc.pResource = destTexture;
        dstLoc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dstLoc.SubresourceIndex = 0;

        D3D12_TEXTURE_COPY_LOCATION srcLoc{};
        srcLoc.pResource = backBuffer;
        srcLoc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        srcLoc.SubresourceIndex = 0;

        D3D12_BOX box{};
        box.left = 0;
        box.top = 0;
        box.front = 0;
        box.right = static_cast<UINT>(std::min(srcDesc.Width, static_cast<UINT64>(dstDesc.Width)));
        box.bottom = static_cast<UINT>(std::min(srcDesc.Height, dstDesc.Height));
        box.back = 1;

        curCommandList->CopyTextureRegion(&dstLoc, 0, 0, 0, &srcLoc, &box);
    }

    std::swap(barriers[0].Transition.StateBefore, barriers[0].Transition.StateAfter);
    std::swap(barriers[1].Transition.StateBefore, barriers[1].Transition.StateAfter);
    curCommandList->ResourceBarrier(2, barriers);
    if (timed) {
        curCommandList->EndQuery(m_timestampHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, ringSlot * 2 + 1);
        curCommandList->ResolveQueryData(m_timestampHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, ringSlot * 2, 2,
                                         m_timestampReadback.Get(), ringSlot * 2 * sizeof(uint64_t));
    }

    if (FAILED(curCommandList->Close())) {
        curCommandList.Reset();
        return;
    }
    ID3D12CommandList* lists[] = { curCommandList.Get() };
    if (timed) {
        m_copySubmitNs[ringSlot] = PerfTrace::Instance().Now();
    }
    m_queue->ExecuteCommandLists(1, lists);

    const uint64_t nextFence = m_currentFenceValue + 1;
    if (FAILED(m_queue->Signal(m_fence.Get(), nextFence))) {
        m_copyFenceValues[ringSlot] = UINT64_MAX;
        m_signalFailed = true;
        return;
    }
    m_currentFenceValue = nextFence;
    m_copyFenceValues[ringSlot] = nextFence;
    m_timestampPending[ringSlot] = timed;
}

bool D3D12EyeCopy::ClearToBlack(ID3D12Resource* backBuffer) {
    if (!backBuffer || !m_device || !m_queue) {
        return false;
    }
    if (!EnsureFence()) {
        return false;
    }

    if (!m_clearAllocator) {
        m_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&m_clearAllocator));
    }
    if (!m_clearCommandList && m_clearAllocator) {
        if (SUCCEEDED(m_device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, m_clearAllocator.Get(), nullptr, IID_PPV_ARGS(&m_clearCommandList)))) {
            if (FAILED(m_clearCommandList->Close())) {
                m_clearCommandList.Reset();
            }
        }
    }
    if (!m_clearRtvHeap) {
        D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
        heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        heapDesc.NumDescriptors = 1;
        heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        m_device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&m_clearRtvHeap));
    }
    if (!m_clearAllocator || !m_clearCommandList || !m_clearRtvHeap) {
        return false;
    }

    if (!WaitForFenceValue(m_clearFenceValue)) {
        return false;
    }
    if (FAILED(m_clearAllocator->Reset())) {
        return false;
    }
    if (FAILED(m_clearCommandList->Reset(m_clearAllocator.Get(), nullptr))) {
        return false;
    }

    D3D12_CPU_DESCRIPTOR_HANDLE rtv = m_clearRtvHeap->GetCPUDescriptorHandleForHeapStart();
    m_device->CreateRenderTargetView(backBuffer, nullptr, rtv);

    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = backBuffer;
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    m_clearCommandList->ResourceBarrier(1, &barrier);
    const float black[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    m_clearCommandList->ClearRenderTargetView(rtv, black, 0, nullptr);
    std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
    m_clearCommandList->ResourceBarrier(1, &barrier);
    if (FAILED(m_clearCommandList->Close())) {
        m_clearCommandList.Reset();
        return false;
    }

    ID3D12CommandList* lists[] = { m_clearCommandList.Get() };
    m_queue->ExecuteCommandLists(1, lists);
    const uint64_t nextFence = m_currentFenceValue + 1;
    if (FAILED(m_queue->Signal(m_fence.Get(), nextFence))) {
        m_clearFenceValue = UINT64_MAX;
        m_signalFailed = true;
        return false;
    }
    m_currentFenceValue = nextFence;
    m_clearFenceValue = nextFence;
    return true;
}

}
