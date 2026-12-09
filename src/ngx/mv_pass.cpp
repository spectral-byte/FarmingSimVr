#include "mv_pass.h"
#include "core/logger.h"
#include "core/perf_trace.h"
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <utility>
#include <vector>
#include <windows.h>

namespace fs25vr {

using Microsoft::WRL::ComPtr;

DXGI_FORMAT MvPassMotionVectorViewFormat(DXGI_FORMAT resourceFormat) {
    switch (resourceFormat) {
        case DXGI_FORMAT_R16G16_FLOAT:
        case DXGI_FORMAT_R16G16_TYPELESS:
            return DXGI_FORMAT_R16G16_FLOAT;
        case DXGI_FORMAT_R32G32_FLOAT:
        case DXGI_FORMAT_R32G32_TYPELESS:
            return DXGI_FORMAT_R32G32_FLOAT;
        default:
            return DXGI_FORMAT_UNKNOWN;
    }
}

DXGI_FORMAT MvPassDepthViewFormat(DXGI_FORMAT resourceFormat) {
    switch (resourceFormat) {
        case DXGI_FORMAT_R32_FLOAT:
        case DXGI_FORMAT_R32_TYPELESS:
        case DXGI_FORMAT_D32_FLOAT:
            return DXGI_FORMAT_R32_FLOAT;
        case DXGI_FORMAT_R32G8X24_TYPELESS:
        case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
            return DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
        case DXGI_FORMAT_R24G8_TYPELESS:
        case DXGI_FORMAT_D24_UNORM_S8_UINT:
            return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
        case DXGI_FORMAT_R16_TYPELESS:
        case DXGI_FORMAT_D16_UNORM:
            return DXGI_FORMAT_R16_UNORM;
        default:
            return DXGI_FORMAT_UNKNOWN;
    }
}

const char* MvPassShaderSource() {
    return R"hlsl(
Texture2D<float>  gDepth   : register(t0);
Texture2D<float2> gMv      : register(t1);
Texture2D<float2> gMvCorrected : register(t2);
Texture2D<float2> gResidual : register(t3);
Texture2D<float>  gCacheDepth : register(t4);
RWTexture2D<float2> gOut   : register(u0);
RWStructuredBuffer<uint4> gResults : register(u1);
RWTexture2D<float2> gResidualOut : register(u2);
RWTexture2D<float>  gCacheDepthOut : register(u3);

cbuffer Constants : register(b0)
{
    uint4  gA;  // width, height, self-check reads the corrected output (1), sequence
    float4 gB;  // mvScaleX, mvScaleY, tanHalfFovY (current), aspect
    float4 gC;  // near, far, grid dimension, tanHalfFovY (previous)
    float4 gR0; // rows of p_prev = R * p + c: xyz = R row, w = c
    float4 gR1;
    float4 gR2;
    float4 gS0; // rows of p_same = S * p + c: the same eye's previous camera
    float4 gS1;
    float4 gS2;
    float4 gD;
    float4 gE;
    uint4  gBases;
};

static const uint kRecoveryHit = 1;
static const uint kRecoveryDepthRejected = 2;
static const uint kRecoveryOutOfSubrect = 3;
static const uint kRecoveryOther = 4;

bool IsStaticConsistent(float2 enginePixels, float2 predictedPixels)
{
    return length(enginePixels - predictedPixels) <= max(gE.x, gE.y * length(predictedPixels));
}

bool IsDepthConsistent(float captured, float predicted)
{
    return captured > 0.0 && abs(predicted - captured) <= gE.w * predicted;
}

// View-space depth of a reverse-Z depth value (mirrors ReverseZToViewDepth). With an infinite far plane it
// is near / depth, and 100000 (kInfiniteSkyViewDepth) for the sky.
float ViewDepth(float depth)
{
    float n = gC.x;
    float f = gC.y;
    if (gD.z != 0.0)
        return depth > n / 100000.0 ? n / depth : 100000.0;
    return n * f / (n + depth * (f - n));
}

float3 Transform(float4 r0, float4 r1, float4 r2, float3 p)
{
    return float3(dot(r0.xyz, p) + r0.w, dot(r1.xyz, p) + r1.w, dot(r2.xyz, p) + r2.w);
}

// Pixel coordinates of a camera-space point; false when it is not in front of the camera.
bool ProjectPixel(float3 q, float tanHalfFovY, out float2 pixel)
{
    float w = (float)gA.x;
    float h = (float)gA.y;
    float zq = -q.z;
    pixel = float2(0.0, 0.0);
    if (!(zq > 1e-6))
        return false;
    pixel = float2((q.x / (zq * tanHalfFovY * gB.w) * 0.5 + 0.5) * w, (0.5 - q.y / (zq * tanHalfFovY) * 0.5) * h);
    return true;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= gA.x || id.y >= gA.y)
        return;
    gOut[id.xy + gBases.xy] = gMv.Load(int3(id.xy + gBases.xy, 0));
}

void CorrectPixel(uint3 id, uint mode)
{
    if (id.x >= gA.x || id.y >= gA.y)
        return;
    float2 mv = gMv.Load(int3(id.xy + gBases.xy, 0));
    float rawDepth = gDepth.Load(int3(id.xy + gBases.zw, 0));
    float depth = max(rawDepth, 0.0);
    float z = ViewDepth(depth);
    float cx = (float)id.x + 0.5;
    float cy = (float)id.y + 0.5;
    float w = (float)gA.x;
    float h = (float)gA.y;
    float3 p = float3((2.0 * cx / w - 1.0) * gB.z * gB.w * z, (1.0 - 2.0 * cy / h) * gB.z * z, -z);
    float3 q = Transform(gR0, gR1, gR2, p);
    float2 prevPixel = float2(0.0, 0.0);
    float2 samePixel = float2(0.0, 0.0);
    bool scaleOk = abs(gB.x) > 1e-6 && abs(gB.y) > 1e-6;
    bool prevOk = scaleOk && ProjectPixel(q, gC.w, prevPixel);
    bool ok = prevOk && ProjectPixel(Transform(gS0, gS1, gS2, p), gD.x, samePixel);
    float2 d = prevPixel - float2(cx, cy);
    bool staticOk = false;
    if (prevOk)
    {
        // Static-consistency gate (mirrors IsStaticConsistent): a pixel whose vector disagrees with the static
        // prediction toward the previous frame's camera moves on its own (or with the camera): keep its vector.
        staticOk = IsStaticConsistent(mv * gB.xy, d);
    }
    if (ok && gE.z != 0.0)
        ok = staticOk;
    float2 result = mv;
    if (ok)
    {
        // Camera part: re-aim from the previous frame's camera at the same eye's. Object part (the engine's
        // vector less the static prediction toward the previous frame's camera) is scaled by gD.y.
        float2 object = mv - d / gB.xy;
        result += (samePixel - prevPixel) / gB.xy + (gD.y - 1.0) * object;
    }
    if (mode == 1)
    {
        float2 residual = float2(0.0, 0.0);
        if (rawDepth > 0.0 && prevOk && !staticOk)
            residual = mv * gB.xy - d;
        gResidualOut[id.xy] = residual;
        gCacheDepthOut[id.xy] = rawDepth > 0.0 ? z : 0.0;
    }
    if (mode == 2 && ok && staticOk && rawDepth > 0.0)
    {
        if (prevPixel.x >= 0.0 && prevPixel.x < w && prevPixel.y >= 0.0 && prevPixel.y < h)
        {
            int3 texel = int3((int)prevPixel.x, (int)prevPixel.y, 0);
            float captured = gCacheDepth.Load(texel);
            float predicted = -q.z;
            if (IsDepthConsistent(captured, predicted))
                result += gResidual.Load(texel) * (gC.w / gB.z) / gB.xy;
        }
    }
    gOut[id.xy + gBases.xy] = result;
}

[numthreads(8, 8, 1)]
void correct(uint3 id : SV_DispatchThreadID)
{
    CorrectPixel(id, 0);
}

[numthreads(8, 8, 1)]
void correctCapture(uint3 id : SV_DispatchThreadID)
{
    CorrectPixel(id, 1);
}

[numthreads(8, 8, 1)]
void correctRecover(uint3 id : SV_DispatchThreadID)
{
    CorrectPixel(id, 2);
}

uint PackedDepth(float depth)
{
    return ((uint)min(max(depth, 0.0) * 64.0 + 0.5, 65535.0)) << 16;
}

float EngineMotionDifference(float3 p, float cx, float cy, int3 mvAt)
{
    bool toFirstEye = gE.z != 0.0;
    float3 q = toFirstEye ? Transform(gS0, gS1, gS2, p) : Transform(gR0, gR1, gR2, p);
    float2 pixel = float2(0.0, 0.0);
    bool scaleOk = abs(gB.x) > 1e-6 && abs(gB.y) > 1e-6;
    if (!(scaleOk && ProjectPixel(q, toFirstEye ? gD.x : gC.w, pixel)))
        return -1.0;
    return length(gMv.Load(mvAt) * gB.xy - (pixel - float2(cx, cy)));
}

uint MeasureRecovery(float3 p, float3 sameEyeQ, float cx, float cy, int3 mvAt, out float value)
{
    float2 prevPixel = float2(0.0, 0.0);
    float2 samePixel = float2(0.0, 0.0);
    bool scaleOk = abs(gB.x) > 1e-6 && abs(gB.y) > 1e-6;
    float3 q = Transform(gS0, gS1, gS2, p);
    value = 0.0;
    if (!(scaleOk && ProjectPixel(sameEyeQ, gC.w, samePixel) && ProjectPixel(q, gD.x, prevPixel)))
        return kRecoveryOther;
    float2 d = prevPixel - float2(cx, cy);
    if (!IsStaticConsistent(gMv.Load(mvAt) * gB.xy, d))
        return kRecoveryOther;
    if (!(prevPixel.x >= 0.0 && prevPixel.x < (float)gA.x && prevPixel.y >= 0.0 && prevPixel.y < (float)gA.y))
        return kRecoveryOutOfSubrect;
    int3 texel = int3((int)prevPixel.x, (int)prevPixel.y, 0);
    float captured = gCacheDepth.Load(texel);
    float predicted = -q.z;
    if (IsDepthConsistent(captured, predicted))
    {
        value = length(gResidual.Load(texel) * (gD.x / gB.z));
        return kRecoveryHit | PackedDepth(predicted);
    }
    value = captured > 0.0 ? (captured - predicted) / predicted : 1.0e9;
    return kRecoveryDepthRejected | PackedDepth(predicted);
}

[numthreads(8, 8, 1)]
void selfcheck(uint3 id : SV_DispatchThreadID)
{
    uint grid = (uint)gC.z;
    if (id.x >= grid || id.y >= grid)
        return;
    float w = (float)gA.x;
    float h = (float)gA.y;
    uint px = min(gA.x - 1, (uint)(((float)id.x + 0.5) * w / (float)grid));
    uint py = min(gA.y - 1, (uint)(((float)id.y + 0.5) * h / (float)grid));

    // Four uint4 per sample, mirroring mvreproj::SampleResult: errToPrevious, errToCurrent, status, sequence;
    // engine vector (scaled), predicted displacement; raw engine vector, rotation-only displacement; view depth.
    uint4 result = uint4(0, 0, 0, gA.w);
    uint4 extra0 = uint4(0, 0, 0, 0);
    uint4 extra1 = uint4(0, 0, 0, 0);
    uint4 extra2 = uint4(0, 0, 0, 0);
    uint recovery = 0;
    float recoveryValue = 0.0;
    float depth = gDepth.Load(int3(px + gBases.z, py + gBases.w, 0));
    if (!(depth > 0.0))
    {
        result.z = 1; // sky
        if (gD.w != 0.0)
            recovery = kRecoveryOther;
    }
    else
    {
        float z = ViewDepth(depth);
        float cx = (float)px + 0.5;
        float cy = (float)py + 0.5;
        float3 p = float3((2.0 * cx / w - 1.0) * gB.z * gB.w * z, (1.0 - 2.0 * cy / h) * gB.z * z, -z);
        float3 q = float3(dot(gR0.xyz, p) + gR0.w, dot(gR1.xyz, p) + gR1.w, dot(gR2.xyz, p) + gR2.w);
        float zq = -q.z;
        if (gD.w != 0.0)
            recovery = MeasureRecovery(p, q, cx, cy, int3(px + gBases.x, py + gBases.y, 0), recoveryValue);
        float ppx = 0.0;
        float ppy = 0.0;
        bool onScreen = zq > 1e-6;
        if (onScreen)
        {
            ppx = (q.x / (zq * gC.w * gB.w) * 0.5 + 0.5) * w;
            ppy = (0.5 - q.y / (zq * gC.w) * 0.5) * h;
            onScreen = ppx >= 0.0 && ppx < w && ppy >= 0.0 && ppy < h;
        }
        if (!onScreen)
        {
            result.z = 2; // off-screen or behind the previous camera
        }
        else
        {
            int3 mvAt = int3(px + gBases.x, py + gBases.y, 0);
            float2 raw = gA.z != 0 ? gMvCorrected.Load(mvAt) : gMv.Load(mvAt);
            float2 mv = raw * gB.xy;
            float2 d = float2(ppx - cx, ppy - cy);
            result.x = asuint(length(mv - d));
            result.y = asuint(length(mv + d));
            extra0 = uint4(asuint(mv.x), asuint(mv.y), asuint(d.x), asuint(d.y));
            // Rotation-only displacement (mirrors EvaluateSample): the unit direction through the rotation, no translation.
            float3 pn = normalize(p);
            float3 qr = float3(dot(gR0.xyz, pn), dot(gR1.xyz, pn), dot(gR2.xyz, pn));
            float zr = -qr.z;
            if (zr > 1e-6)
            {
                float rx = (qr.x / (zr * gC.w * gB.w) * 0.5 + 0.5) * w - cx;
                float ry = (0.5 - qr.y / (zr * gC.w) * 0.5) * h - cy;
                extra1 = uint4(asuint(raw.x), asuint(raw.y), asuint(rx), asuint(ry));
                extra2 = uint4(asuint(z), 0, asuint(EngineMotionDifference(p, cx, cy, mvAt)), 0);
            }
            else
            {
                result = uint4(0, 0, 2, gA.w); // the rotation leaves the point behind the camera
                extra0 = uint4(0, 0, 0, 0);
            }
        }
    }
    extra2.y = recovery;
    extra2.w = asuint(recoveryValue);
    uint index = (id.y * grid + id.x) * 4;
    gResults[index] = result;
    gResults[index + 1] = extra0;
    gResults[index + 2] = extra1;
    gResults[index + 3] = extra2;
}
)hlsl";
}
namespace {

using PFN_D3DCompile = HRESULT(WINAPI*)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*,
                                        LPCSTR, LPCSTR, UINT, UINT, ID3DBlob**, ID3DBlob**);

PFN_D3DCompile ResolveD3DCompile(std::string& error) {
    static std::atomic<PFN_D3DCompile> s_compile{nullptr};
    if (PFN_D3DCompile cached = s_compile.load(std::memory_order_acquire)) {
        return cached;
    }
    static std::mutex s_mutex;
    std::lock_guard<std::mutex> lock(s_mutex);
    if (PFN_D3DCompile cached = s_compile.load(std::memory_order_relaxed)) {
        return cached;
    }
    HMODULE compiler = LoadLibraryExW(L"d3dcompiler_47.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!compiler) {
        error = "d3dcompiler_47.dll could not be loaded";
        return nullptr;
    }
    auto compile = reinterpret_cast<PFN_D3DCompile>(GetProcAddress(compiler, "D3DCompile"));
    if (!compile) {
        error = "d3dcompiler_47.dll has no D3DCompile";
        FreeLibrary(compiler);
        return nullptr;
    }
    s_compile.store(compile, std::memory_order_release);
    return compile;
}

}

bool MvPassCompileShader(std::string& bytecode, std::string& error, const char* entryPoint) {
    PFN_D3DCompile compile = ResolveD3DCompile(error);
    if (!compile) {
        return false;
    }
    const char* source = MvPassShaderSource();
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> messages;
    HRESULT hr = compile(source, std::char_traits<char>::length(source), "fs25vr_mv_pass.hlsl", nullptr, nullptr,
                         entryPoint, "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &messages);
    bool ok = SUCCEEDED(hr) && code;
    if (ok) {
        bytecode.assign(static_cast<const char*>(code->GetBufferPointer()), code->GetBufferSize());
    } else {
        std::stringstream ss;
        ss << "shader compile failed (0x" << std::hex << static_cast<unsigned long>(hr) << ")";
        if (messages) ss << ": " << std::string(static_cast<const char*>(messages->GetBufferPointer()), messages->GetBufferSize());
        error = ss.str();
    }
    code.Reset();
    messages.Reset();
    return ok;
}

namespace {

constexpr UINT kSlotCount = 64;       // descriptor sets in flight: two eyes per frame, a few frames deep
constexpr UINT kDescriptorsPerSlot = 9;
constexpr DXGI_FORMAT kResidualFormat = DXGI_FORMAT_R16G16_FLOAT;
constexpr DXGI_FORMAT kSnapshotFormat = DXGI_FORMAT_R32_FLOAT;
constexpr UINT kSelfCheckGrid = 32;
constexpr UINT kSelfCheckSamples = kSelfCheckGrid * kSelfCheckGrid;
constexpr UINT kReadbackSlots = 8;      // self-checks in flight before a readback buffer is reused
constexpr uint64_t kReadbackDelayCalls = 6;   // Records after which a self-check is read back (a few frames)
constexpr uint64_t kReadbackGiveUpCalls = 64; // a readback that never shows the expected stamp is dropped
constexpr UINT kTimingSlots = 32;               // `vrPerfTrace` timestamp pairs in flight
constexpr uint64_t kTimingReadDelayCalls = 16;  // Records after which a timestamp pair is read (several frames)

struct PassConstants {
    uint32_t a[4];
    float b[4];       // mvScaleX, mvScaleY, tanHalfFovY (current), aspect
    float c[4];       // near, far, grid, tanHalfFovY (previous)
    float r[3][4];    // p_prev = R * p + c per row
    float s[3][4];    // p_same = S * p + c per row
    float d[4];       // tanHalfFovY (same eye's previous camera), object motion factor, infinite far plane
    float e[4];
    uint32_t bases[4];
};
static_assert(sizeof(PassConstants) == 48 * sizeof(uint32_t), "root constants are 48 dwords");
static_assert(sizeof(PassConstants) / sizeof(uint32_t) + 1 <= 64, "root signature allows 64 dwords");

void FillRegionConstants(PassConstants& c, const mvreproj::RenderRegion& region) {
    c.a[0] = region.width;
    c.a[1] = region.height;
    c.bases[0] = region.mvBaseX;
    c.bases[1] = region.mvBaseY;
    c.bases[2] = region.depthBaseX;
    c.bases[3] = region.depthBaseY;
}

void FillTransform(float (&rows)[3][4], const mvreproj::RelativeTransform& t) {
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 3; ++col) rows[row][col] = t.m[row][col];
        rows[row][3] = t.c[row];
    }
}
constexpr uint64_t kRetireCalls = 64; // a replaced output stays alive this many Records for in-flight frames
constexpr D3D12_RESOURCE_STATES kUpscalerInputState =
    D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;

class D3D12MotionVectorPass : public IMotionVectorPass {
public:
    MvPassResult Record(const MvPassInputs& in) override {
        MvPassResult fail;
        if (!in.cmdList || !in.depth || !in.motionVectors) {
            fail.failureReason = "missing command list, depth or motion vector resource";
            return fail;
        }
        const D3D12_RESOURCE_DESC mvDesc = in.motionVectors->GetDesc();
        const D3D12_RESOURCE_DESC depthDesc = in.depth->GetDesc();
        if (mvDesc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || mvDesc.SampleDesc.Count != 1 ||
            mvDesc.DepthOrArraySize != 1 ||
            depthDesc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || depthDesc.SampleDesc.Count != 1 ||
            depthDesc.DepthOrArraySize != 1) {
            fail.failureReason = "depth and motion vectors must be single-slice single-sample 2D textures";
            return fail;
        }
        const DXGI_FORMAT mvFormat = MvPassMotionVectorViewFormat(mvDesc.Format);
        if (mvFormat == DXGI_FORMAT_UNKNOWN) {
            fail.failureReason = "unsupported motion vector format " + std::to_string(static_cast<int>(mvDesc.Format));
            return fail;
        }
        const DXGI_FORMAT depthFormat = MvPassDepthViewFormat(depthDesc.Format);
        if (depthFormat == DXGI_FORMAT_UNKNOWN) {
            fail.failureReason = "unsupported depth format " + std::to_string(static_cast<int>(depthDesc.Format));
            return fail;
        }
        if (mvDesc.Width == 0 || mvDesc.Height == 0 || mvDesc.Width > 16384 || mvDesc.Height > 16384 ||
            depthDesc.Width == 0 || depthDesc.Height == 0 || depthDesc.Width > 16384 || depthDesc.Height > 16384) {
            fail.failureReason = "unexpected depth or motion vector dimensions";
            return fail;
        }
        if (depthDesc.Width != mvDesc.Width || depthDesc.Height != mvDesc.Height) {
            fail.failureReason = "depth and motion vector dimensions do not match (" +
                                 std::to_string(depthDesc.Width) + "x" + std::to_string(depthDesc.Height) + " vs " +
                                 std::to_string(mvDesc.Width) + "x" + std::to_string(mvDesc.Height) + ")";
            return fail;
        }
        if (!in.correction && !in.selfCheck) {
            ++m_calls;
            ReadTimings();
            ReleaseRetired();
            MvPassResult ok;
            ok.ok = true;
            ok.output = in.motionVectors;
            return ok;
        }

        ComPtr<ID3D12Device> device;
        if (FAILED(in.cmdList->GetDevice(IID_PPV_ARGS(&device))) || !device) {
            fail.failureReason = "the command list has no device";
            return fail;
        }
        if (m_device && m_device.Get() != device.Get()) {
            fail.failureReason = "the D3D12 device changed";
            return fail;
        }
        if (!m_device) {
            std::string reason;
            if (!CreatePipeline(device.Get(), reason)) {
                fail.failureReason = reason;
                return fail;
            }
            m_device = device;
        }

        const UINT width = static_cast<UINT>(mvDesc.Width);
        const UINT height = mvDesc.Height;
        const mvreproj::RenderRegion region = mvreproj::ResolveRenderRegion(
            in.correction ? in.correction->region : in.selfCheck->region, width, height,
            static_cast<UINT>(depthDesc.Width), depthDesc.Height);
        if (!m_output || m_width != width || m_height != height || m_format != mvFormat) {
            std::string reason;
            if (!CreateOutput(width, height, mvFormat, reason)) {
                fail.failureReason = reason;
                return fail;
            }
        }
        ++m_calls;
        ReadTimings();
        ReleaseRetired();

        MvPassResult ok;
        ok.regionResolved = true;
        ok.region = region;
        ID3D12PipelineState* correctPso = m_correctPso.Get();
        bool capturing = false;
        if (in.correction && in.correction->objectMotion.mode != ObjectMotionMode::Off) {
            const ObjectMotionRequest& motion = in.correction->objectMotion;
            ok.objectMotion = ObjectMotionOutcome::Skipped;
            if (motion.mode == ObjectMotionMode::Capture) {
                if (EnsureObjectMotion(width, height, ok.objectMotionFailure)) {
                    capturing = true;
                    correctPso = m_capturePso.Get();
                    ok.objectMotion = ObjectMotionOutcome::Captured;
                }
            } else if (m_cache.valid && m_cache.frame == motion.frame && m_cache.width == width &&
                       m_cache.height == height && m_cache.region == region) {
                correctPso = m_recoverPso.Get();
                ok.objectMotion = ObjectMotionOutcome::Recovered;
            }
        }

        const UINT slot = static_cast<UINT>(m_calls % kSlotCount);
        const UINT inc = m_descriptorSize;
        D3D12_CPU_DESCRIPTOR_HANDLE cpu = m_heap->GetCPUDescriptorHandleForHeapStart();
        cpu.ptr += static_cast<SIZE_T>(slot) * kDescriptorsPerSlot * inc;
        D3D12_GPU_DESCRIPTOR_HANDLE gpu = m_heap->GetGPUDescriptorHandleForHeapStart();
        gpu.ptr += static_cast<UINT64>(slot) * kDescriptorsPerSlot * inc;

        D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2D.MipLevels = 1;
        srv.Format = depthFormat;
        device->CreateShaderResourceView(in.depth, &srv, cpu);
        cpu.ptr += inc;
        srv.Format = mvFormat;
        device->CreateShaderResourceView(in.motionVectors, &srv, cpu);
        cpu.ptr += inc;
        device->CreateShaderResourceView(m_output.Get(), &srv, cpu);
        cpu.ptr += inc;
        srv.Format = kResidualFormat;
        device->CreateShaderResourceView(m_residual.Get(), &srv, cpu);
        cpu.ptr += inc;
        srv.Format = kSnapshotFormat;
        device->CreateShaderResourceView(m_snapshot.Get(), &srv, cpu);
        cpu.ptr += inc;
        D3D12_UNORDERED_ACCESS_VIEW_DESC uav = {};
        uav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
        uav.Format = mvFormat;
        device->CreateUnorderedAccessView(m_output.Get(), nullptr, &uav, cpu);
        cpu.ptr += inc;
        D3D12_UNORDERED_ACCESS_VIEW_DESC resultsUav = {};
        resultsUav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
        resultsUav.Format = DXGI_FORMAT_UNKNOWN;
        resultsUav.Buffer.NumElements = kSelfCheckSamples * 4;
        resultsUav.Buffer.StructureByteStride = 4 * sizeof(uint32_t);
        device->CreateUnorderedAccessView(m_results.Get(), nullptr, &resultsUav, cpu);
        cpu.ptr += inc;
        D3D12_UNORDERED_ACCESS_VIEW_DESC residualUav = {};
        residualUav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
        residualUav.Format = kResidualFormat;
        device->CreateUnorderedAccessView(m_residual.Get(), nullptr, &residualUav, cpu);
        cpu.ptr += inc;
        D3D12_UNORDERED_ACCESS_VIEW_DESC snapshotUav = {};
        snapshotUav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
        snapshotUav.Format = kSnapshotFormat;
        device->CreateUnorderedAccessView(m_snapshot.Get(), nullptr, &snapshotUav, cpu);

        ID3D12GraphicsCommandList* cl = in.cmdList;
        const int timingSlot = BeginTiming(cl);
        ID3D12DescriptorHeap* heaps[] = {m_heap.Get()};
        cl->SetDescriptorHeaps(1, heaps);
        cl->SetComputeRootSignature(m_rootSignature.Get());
        const bool correcting = in.correction != nullptr;
        if (correcting) {
            Transition(cl, m_output.Get(), m_outputState, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            if (capturing) {
                Transition(cl, m_residual.Get(), kUpscalerInputState, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                Transition(cl, m_snapshot.Get(), kUpscalerInputState, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            }
            cl->SetPipelineState(correctPso);
            cl->SetComputeRootDescriptorTable(0, gpu);
            PassConstants constants = {};
            FillRegionConstants(constants, region);
            FillCorrectionConstants(constants, *in.correction, region);
            cl->SetComputeRoot32BitConstants(1, sizeof(constants) / sizeof(uint32_t), &constants, 0);
            cl->Dispatch(mvreproj::DispatchGroupCount(region.width), mvreproj::DispatchGroupCount(region.height), 1);
            Transition(cl, m_output.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, kUpscalerInputState);
            m_outputState = kUpscalerInputState;
            if (capturing) {
                Transition(cl, m_residual.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, kUpscalerInputState);
                Transition(cl, m_snapshot.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, kUpscalerInputState);
                m_cache.valid = true;
                m_cache.frame = in.correction->objectMotion.frame;
                m_cache.width = width;
                m_cache.height = height;
                m_cache.region = region;
            }
        }

        if (in.selfCheck && EnsureReadbackBuffers()) {
            const bool readingCorrection = correcting && !in.selfCheck->nearEstimate;
            const bool measuringRecovery = readingCorrection && ok.objectMotion == ObjectMotionOutcome::Recovered;
            RecordSelfCheck(cl, *in.selfCheck, region, gpu, readingCorrection, mvFormat,
                            readingCorrection ? in.correction : nullptr, measuringRecovery);
        }

        EndTiming(cl, timingSlot);

        ok.ok = true;
        ok.output = correcting ? m_output.Get() : in.motionVectors;
        return ok;
    }

    void InvalidateObjectMotion() override { m_cache.valid = false; }

    std::vector<MvSelfCheckReport> PollSelfCheck() override {
        if (m_calls == m_lastPollCall) {
            ++m_calls;
            ReadTimings();
            ReleaseRetired();
        }
        m_lastPollCall = m_calls;
        std::vector<MvSelfCheckReport> reports;
        for (PendingCheck& p : m_pending) {
            if (!p.active || m_calls < p.recordedAtCall + kReadbackDelayCalls) continue;
            D3D12_RANGE readRange = {0, kSelfCheckSamples * sizeof(mvreproj::SampleResult)};
            void* mapped = nullptr;
            if (FAILED(m_readback[p.slot]->Map(0, &readRange, &mapped)) || !mapped) {
                p.active = false;
                continue;
            }
            const auto* samples = static_cast<const mvreproj::SampleResult*>(mapped);
            bool ready = true;
            for (UINT i = 0; i < kSelfCheckSamples && ready; ++i) ready = samples[i].sequence == p.sequence;
            if (ready) {
                MvSelfCheckReport report;
                report.eye = p.eye;
                report.evalIndex = p.evalIndex;
                report.stats = mvreproj::Summarize(samples, kSelfCheckSamples);
                report.mvFormat = static_cast<uint32_t>(p.mvFormat);
                if (p.nearEstimate) {
                    report.nearEstimate = true;
                    report.nearSolution = mvreproj::SolveNear(samples, kSelfCheckSamples, p.assumedNear);
                }
                reports.push_back(report);
                p.active = false;
            } else if (m_calls > p.recordedAtCall + kReadbackGiveUpCalls) {
                p.active = false;
            }
            D3D12_RANGE written = {0, 0};
            m_readback[p.slot]->Unmap(0, &written);
        }
        return reports;
    }

private:
    struct PendingCheck {
        bool active = false;
        UINT slot = 0;
        uint32_t sequence = 0;
        uint32_t eye = 0;
        uint64_t evalIndex = 0;
        uint64_t recordedAtCall = 0;
        bool nearEstimate = false;
        float assumedNear = 0.0f;
        DXGI_FORMAT mvFormat = DXGI_FORMAT_UNKNOWN;
    };

    struct TimingSlot {
        bool pending = false;
        uint64_t recordedAtCall = 0;
        uint64_t lastStart = 0;
    };

    bool EnsureTiming() {
        if (m_timingHeap && m_timingReadback) return true;
        if (m_timingFailed) return false;
        D3D12_QUERY_HEAP_DESC heapDesc = {};
        heapDesc.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
        heapDesc.Count = kTimingSlots * 2;
        D3D12_HEAP_PROPERTIES props = {};
        props.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC desc = {};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = kTimingSlots * 2 * sizeof(uint64_t);
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        HRESULT hr = m_device->CreateQueryHeap(&heapDesc, IID_PPV_ARGS(&m_timingHeap));
        if (SUCCEEDED(hr)) {
            hr = m_device->CreateCommittedResource(&props, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
                                                   nullptr, IID_PPV_ARGS(&m_timingReadback));
        }
        if (FAILED(hr)) {
            LogWarn("MvPass: GPU timestamps unavailable (" + HrString(hr) + "); vrPerfTrace logs no GPU MV pass timing");
            m_timingHeap.Reset();
            m_timingReadback.Reset();
            m_timingFailed = true;
            return false;
        }
        return true;
    }

    int BeginTiming(ID3D12GraphicsCommandList* cl) {
        if (!PerfTrace::Instance().IsActive() || !EnsureTiming()) return -1;
        const UINT slot = static_cast<UINT>(m_timedCalls++ % kTimingSlots);
        if (m_timing[slot].pending) return -1;
        cl->EndQuery(m_timingHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, slot * 2);
        return static_cast<int>(slot);
    }

    void EndTiming(ID3D12GraphicsCommandList* cl, int slot) {
        if (slot < 0) return;
        const UINT s = static_cast<UINT>(slot);
        cl->EndQuery(m_timingHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, s * 2 + 1);
        cl->ResolveQueryData(m_timingHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, s * 2, 2, m_timingReadback.Get(),
                             s * 2 * sizeof(uint64_t));
        m_timing[s].pending = true;
        m_timing[s].recordedAtCall = m_calls;
    }

    void ReadTimings() {
        if (!m_timingReadback) return;
        PerfTrace& trace = PerfTrace::Instance();
        const uint64_t frequency = trace.GetGpuTimestampFrequency();
        for (UINT s = 0; s < kTimingSlots; ++s) {
            TimingSlot& t = m_timing[s];
            if (!t.pending || m_calls < t.recordedAtCall + kTimingReadDelayCalls) continue;
            t.pending = false;
            if (!trace.IsActive() || frequency == 0) continue;
            const D3D12_RANGE readRange = {s * 2 * sizeof(uint64_t), (s * 2 + 2) * sizeof(uint64_t)};
            void* mapped = nullptr;
            if (FAILED(m_timingReadback->Map(0, &readRange, &mapped)) || !mapped) continue;
            const uint64_t* stamps = static_cast<const uint64_t*>(mapped) + s * 2;
            const uint64_t start = stamps[0];
            const uint64_t end = stamps[1];
            const D3D12_RANGE written = {0, 0};
            m_timingReadback->Unmap(0, &written);
            if (start == 0 || start == t.lastStart || end < start || end - start > frequency) continue;
            t.lastStart = start;
            trace.AddSample(PerfSection::GpuMvPass, GpuTicksToNanoseconds(end - start, frequency));
        }
    }

    bool EnsureReadbackBuffers() {
        if (m_readbackReady) return true;
        if (m_readbackFailed) return false;
        D3D12_HEAP_PROPERTIES props = {};
        props.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC desc = {};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = kSelfCheckSamples * sizeof(mvreproj::SampleResult);
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        for (UINT i = 0; i < kReadbackSlots; ++i) {
            HRESULT hr = m_device->CreateCommittedResource(&props, D3D12_HEAP_FLAG_NONE, &desc,
                                                           D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                           IID_PPV_ARGS(&m_readback[i]));
            if (FAILED(hr)) {
                LogWarn("MvPass: self-check readback buffer creation failed (" + HrString(hr) + "); the self-check is off");
                m_readbackFailed = true;
                return false;
            }
        }
        m_readbackReady = true;
        return true;
    }

    static void FillCorrectionConstants(PassConstants& c, const MvCorrectionRequest& req,
                                        const mvreproj::RenderRegion& region) {
        c.b[0] = req.mvScaleX;
        c.b[1] = req.mvScaleY;
        c.b[2] = req.current.tanHalfFovY;
        c.b[3] = mvreproj::RegionAspect(region);
        c.c[0] = req.current.nearClip;
        c.c[1] = req.current.farClip;
        c.c[3] = req.previousFrame.tanHalfFovY;
        FillTransform(c.r, req.toPreviousFrame);
        FillTransform(c.s, req.toSameEye);
        c.d[0] = req.sameEye.tanHalfFovY;
        c.d[1] = req.objectMotionFactor;
        c.d[2] = req.current.infiniteDepth ? 1.0f : 0.0f;
        c.e[0] = mvreproj::kStaticGateAbsPx;
        c.e[1] = mvreproj::kStaticGateRelative;
        c.e[2] = req.gateNonStatic ? 1.0f : 0.0f;
        c.e[3] = mvreproj::kObjectMotionDepthGate;
    }

    void RecordSelfCheck(ID3D12GraphicsCommandList* cl, const MvSelfCheckRequest& req,
                         const mvreproj::RenderRegion& region, D3D12_GPU_DESCRIPTOR_HANDLE gpu, bool readCorrected,
                         DXGI_FORMAT mvFormat, const MvCorrectionRequest* firstEye, bool measureRecovery) {
        UINT slot = kReadbackSlots;
        for (UINT offset = 0; offset < kReadbackSlots; ++offset) {
            const UINT candidate = static_cast<UINT>((m_checks + offset) % kReadbackSlots);
            if (!m_pending[candidate].active) {
                slot = candidate;
                break;
            }
        }
        if (slot == kReadbackSlots) return;
        ++m_checks;
        ++m_sequence;
        if (m_sequence == 0) ++m_sequence;
        const uint32_t sequence = m_sequence;

        PassConstants c = {};
        FillRegionConstants(c, region);
        c.a[2] = readCorrected ? 1u : 0u;
        c.a[3] = sequence;
        c.b[0] = req.mvScaleX;
        c.b[1] = req.mvScaleY;
        c.b[2] = req.current.tanHalfFovY;
        c.b[3] = mvreproj::RegionAspect(region);
        c.c[0] = req.current.nearClip;
        c.c[1] = req.current.farClip;
        c.c[2] = static_cast<float>(kSelfCheckGrid);
        c.c[3] = req.previous.tanHalfFovY;
        c.d[2] = req.current.infiniteDepth ? 1.0f : 0.0f;
        FillTransform(c.r, req.toPrevious);
        if (firstEye) {
            FillTransform(c.s, firstEye->toPreviousFrame);
            c.d[0] = firstEye->previousFrame.tanHalfFovY;
            c.e[2] = 1.0f;
        }
        if (measureRecovery) {
            c.d[3] = 1.0f;
            c.e[0] = mvreproj::kStaticGateAbsPx;
            c.e[1] = mvreproj::kStaticGateRelative;
            c.e[3] = mvreproj::kObjectMotionDepthGate;
        }

        cl->SetPipelineState(m_selfCheckPso.Get());
        cl->SetComputeRootDescriptorTable(0, gpu);
        cl->SetComputeRoot32BitConstants(1, sizeof(c) / sizeof(uint32_t), &c, 0);
        cl->Dispatch((kSelfCheckGrid + 7) / 8, (kSelfCheckGrid + 7) / 8, 1);
        Transition(cl, m_results.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
        cl->CopyResource(m_readback[slot].Get(), m_results.Get());
        Transition(cl, m_results.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

        PendingCheck& p = m_pending[slot];
        p.active = true;
        p.slot = slot;
        p.sequence = sequence;
        p.eye = req.eye;
        p.evalIndex = req.evalIndex;
        p.recordedAtCall = m_calls;
        p.nearEstimate = req.nearEstimate;
        p.assumedNear = req.current.nearClip;
        p.mvFormat = mvFormat;
    }

    static void Transition(ID3D12GraphicsCommandList* cl, ID3D12Resource* res,
                           D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
        if (from == to) return;
        D3D12_RESOURCE_BARRIER b = {};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition.pResource = res;
        b.Transition.StateBefore = from;
        b.Transition.StateAfter = to;
        b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        cl->ResourceBarrier(1, &b);
    }

    bool EnsureObjectMotion(UINT width, UINT height, std::string& failure) {
        if (m_objectMotionFailed) return false;
        std::string reason;
        if (!CreateObjectMotionResources(width, height, reason)) {
            m_objectMotionFailed = true;
            m_cache.valid = false;
            m_capturePso.Reset();
            m_recoverPso.Reset();
            RetireCacheTextures();
            failure = reason;
            return false;
        }
        return true;
    }

    void RetireCacheTextures() {
        if (m_residual) m_retired.emplace_back(std::move(m_residual), m_calls);
        if (m_snapshot) m_retired.emplace_back(std::move(m_snapshot), m_calls);
    }

    bool CreateTexture(UINT width, UINT height, DXGI_FORMAT format, const wchar_t* name,
                       ComPtr<ID3D12Resource>& out, std::string& reason) {
        D3D12_HEAP_PROPERTIES props = {};
        props.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC desc = {};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = width;
        desc.Height = height;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = format;
        desc.SampleDesc.Count = 1;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        HRESULT hr = m_device->CreateCommittedResource(&props, D3D12_HEAP_FLAG_NONE, &desc, kUpscalerInputState,
                                                       nullptr, IID_PPV_ARGS(&out));
        if (FAILED(hr)) {
            reason = "object motion texture creation failed (" + HrString(hr) + ")";
            return false;
        }
        out->SetName(name);
        return true;
    }

    bool CreateObjectMotionResources(UINT width, UINT height, std::string& reason) {
        if (!m_capturePso || !m_recoverPso) {
            std::string captureBytecode, recoverBytecode, error;
            if (!MvPassCompileShader(captureBytecode, error, "correctCapture") ||
                !MvPassCompileShader(recoverBytecode, error, "correctRecover")) {
                reason = error;
                return false;
            }
            D3D12_COMPUTE_PIPELINE_STATE_DESC pso = {};
            pso.pRootSignature = m_rootSignature.Get();
            pso.CS.pShaderBytecode = captureBytecode.data();
            pso.CS.BytecodeLength = captureBytecode.size();
            HRESULT hr = m_device->CreateComputePipelineState(&pso, IID_PPV_ARGS(&m_capturePso));
            if (FAILED(hr)) {
                reason = "object motion capture pipeline creation failed (" + HrString(hr) + ")";
                return false;
            }
            pso.CS.pShaderBytecode = recoverBytecode.data();
            pso.CS.BytecodeLength = recoverBytecode.size();
            hr = m_device->CreateComputePipelineState(&pso, IID_PPV_ARGS(&m_recoverPso));
            if (FAILED(hr)) {
                reason = "object motion recovery pipeline creation failed (" + HrString(hr) + ")";
                return false;
            }
        }
        if (!m_residual || !m_snapshot || m_cacheWidth != width || m_cacheHeight != height) {
            m_cache.valid = false;
            RetireCacheTextures();
            if (!CreateTexture(width, height, kResidualFormat, L"FS25VR object motion residual", m_residual, reason) ||
                !CreateTexture(width, height, kSnapshotFormat, L"FS25VR object motion depth", m_snapshot, reason)) {
                return false;
            }
            m_cacheWidth = width;
            m_cacheHeight = height;
        }
        return true;
    }

    bool CreatePipeline(ID3D12Device* device, std::string& reason) {
        std::string correctBytecode, error;
        if (!MvPassCompileShader(correctBytecode, error, "correct")) {
            reason = error;
            return false;
        }

        D3D12_DESCRIPTOR_RANGE ranges[2] = {};
        ranges[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        ranges[0].NumDescriptors = 5;
        ranges[0].BaseShaderRegister = 0;
        ranges[0].OffsetInDescriptorsFromTableStart = 0;
        ranges[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
        ranges[1].NumDescriptors = 4;
        ranges[1].BaseShaderRegister = 0;
        ranges[1].OffsetInDescriptorsFromTableStart = 5;
        D3D12_ROOT_PARAMETER params[2] = {};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[0].DescriptorTable.NumDescriptorRanges = 2;
        params[0].DescriptorTable.pDescriptorRanges = ranges;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[1].Constants.ShaderRegister = 0;
        params[1].Constants.Num32BitValues = sizeof(PassConstants) / sizeof(uint32_t);
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        D3D12_ROOT_SIGNATURE_DESC rsDesc = {};
        rsDesc.NumParameters = 2;
        rsDesc.pParameters = params;

        ComPtr<ID3DBlob> rsBlob, rsErrors;
        HRESULT hr = D3D12SerializeRootSignature(&rsDesc, D3D_ROOT_SIGNATURE_VERSION_1, &rsBlob, &rsErrors);
        if (FAILED(hr)) {
            reason = "root signature serialization failed (" + HrString(hr) + ")";
            return false;
        }
        hr = device->CreateRootSignature(0, rsBlob->GetBufferPointer(), rsBlob->GetBufferSize(),
                                         IID_PPV_ARGS(&m_rootSignature));
        if (FAILED(hr)) {
            reason = "root signature creation failed (" + HrString(hr) + ")";
            return false;
        }

        D3D12_COMPUTE_PIPELINE_STATE_DESC pso = {};
        pso.pRootSignature = m_rootSignature.Get();
        pso.CS.pShaderBytecode = correctBytecode.data();
        pso.CS.BytecodeLength = correctBytecode.size();
        hr = device->CreateComputePipelineState(&pso, IID_PPV_ARGS(&m_correctPso));
        if (FAILED(hr)) {
            reason = "correction pipeline creation failed (" + HrString(hr) + ")";
            return false;
        }

        std::string checkBytecode;
        if (!MvPassCompileShader(checkBytecode, error, "selfcheck")) {
            reason = error;
            return false;
        }
        pso.CS.pShaderBytecode = checkBytecode.data();
        pso.CS.BytecodeLength = checkBytecode.size();
        hr = device->CreateComputePipelineState(&pso, IID_PPV_ARGS(&m_selfCheckPso));
        if (FAILED(hr)) {
            reason = "self-check pipeline creation failed (" + HrString(hr) + ")";
            return false;
        }

        D3D12_HEAP_PROPERTIES defaultHeap = {};
        defaultHeap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC buf = {};
        buf.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        buf.Width = kSelfCheckSamples * sizeof(mvreproj::SampleResult);
        buf.Height = 1;
        buf.DepthOrArraySize = 1;
        buf.MipLevels = 1;
        buf.SampleDesc.Count = 1;
        buf.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        buf.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        hr = device->CreateCommittedResource(&defaultHeap, D3D12_HEAP_FLAG_NONE, &buf,
                                             D3D12_RESOURCE_STATE_UNORDERED_ACCESS, nullptr, IID_PPV_ARGS(&m_results));
        if (FAILED(hr)) {
            reason = "self-check results buffer creation failed (" + HrString(hr) + ")";
            return false;
        }

        D3D12_DESCRIPTOR_HEAP_DESC heap = {};
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        heap.NumDescriptors = kSlotCount * kDescriptorsPerSlot;
        heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&m_heap));
        if (FAILED(hr)) {
            reason = "descriptor heap creation failed (" + HrString(hr) + ")";
            return false;
        }
        m_descriptorSize = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        return true;
    }

    bool CreateOutput(UINT width, UINT height, DXGI_FORMAT format, std::string& reason) {
        m_cache.valid = false;
        if (m_output) m_retired.emplace_back(std::move(m_output), m_calls);

        D3D12_HEAP_PROPERTIES props = {};
        props.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC desc = {};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = width;
        desc.Height = height;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = format;
        desc.SampleDesc.Count = 1;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        HRESULT hr = m_device->CreateCommittedResource(&props, D3D12_HEAP_FLAG_NONE, &desc, kUpscalerInputState,
                                                       nullptr, IID_PPV_ARGS(&m_output));
        if (FAILED(hr)) {
            reason = "motion vector texture creation failed (" + HrString(hr) + ")";
            return false;
        }
        m_output->SetName(L"FS25VR corrected motion vectors");
        m_outputState = kUpscalerInputState;
        m_width = width;
        m_height = height;
        m_format = format;
        std::stringstream ss;
        ss << "MvPass: motion vector texture " << width << "x" << height << " format " << static_cast<int>(format);
        LogInfo(ss.str());
        return true;
    }

    void ReleaseRetired() {
        while (!m_retired.empty() && m_retired.front().second + kRetireCalls < m_calls) {
            m_retired.erase(m_retired.begin());
        }
    }

    static std::string HrString(HRESULT hr) {
        std::stringstream ss;
        ss << "0x" << std::hex << static_cast<unsigned long>(hr);
        return ss.str();
    }

    ComPtr<ID3D12Device> m_device;
    ComPtr<ID3D12RootSignature> m_rootSignature;
    ComPtr<ID3D12PipelineState> m_correctPso;
    ComPtr<ID3D12PipelineState> m_selfCheckPso;
    ComPtr<ID3D12PipelineState> m_capturePso;
    ComPtr<ID3D12PipelineState> m_recoverPso;
    ComPtr<ID3D12Resource> m_residual;
    ComPtr<ID3D12Resource> m_snapshot;
    UINT m_cacheWidth = 0;
    UINT m_cacheHeight = 0;
    bool m_objectMotionFailed = false;
    struct ObjectMotionCache {
        bool valid = false;
        uint64_t frame = 0;
        UINT width = 0;
        UINT height = 0;
        mvreproj::RenderRegion region;
    };
    ObjectMotionCache m_cache;
    ComPtr<ID3D12Resource> m_results;
    ComPtr<ID3D12Resource> m_readback[kReadbackSlots];
    PendingCheck m_pending[kReadbackSlots];
    bool m_readbackReady = false;
    bool m_readbackFailed = false;
    uint64_t m_checks = 0;
    uint32_t m_sequence = 0;
    uint64_t m_lastPollCall = 0;
    ComPtr<ID3D12DescriptorHeap> m_heap;
    UINT m_descriptorSize = 0;
    ComPtr<ID3D12Resource> m_output;
    D3D12_RESOURCE_STATES m_outputState = kUpscalerInputState;
    UINT m_width = 0;
    UINT m_height = 0;
    DXGI_FORMAT m_format = DXGI_FORMAT_UNKNOWN;
    uint64_t m_calls = 0;
    std::vector<std::pair<ComPtr<ID3D12Resource>, uint64_t>> m_retired;
    ComPtr<ID3D12QueryHeap> m_timingHeap;
    ComPtr<ID3D12Resource> m_timingReadback;
    bool m_timingFailed = false;
    TimingSlot m_timing[kTimingSlots];
    uint64_t m_timedCalls = 0;
};

}

std::unique_ptr<IMotionVectorPass> CreateD3D12MotionVectorPass() {
    return std::make_unique<D3D12MotionVectorPass>();
}

}

namespace fs25vr {

bool BuildMvSelfCheckRequest(const ResolvedCameras& resolved, uint32_t eye, uint64_t evalIndex, float mvScaleX,
                             float mvScaleY, const mvreproj::CorrectionPlan* corrected, MvSelfCheckRequest& request,
                             std::string& skipReason) {
    if (!resolved.current || !resolved.previousFrame || !resolved.previousFrameRelative) {
        skipReason = "missing camera record (" + DescribeResolvedCameras(resolved) + ")";
        return false;
    }
    if (!(resolved.current->fovY > 0.0f) || !(resolved.previousFrame->fovY > 0.0f) ||
        !(resolved.current->nearClip > 0.0f) || !(resolved.current->farClip > resolved.current->nearClip)) {
        skipReason = "unusable camera projection in the record";
        return false;
    }
    request.eye = eye;
    request.evalIndex = evalIndex;
    request.mvScaleX = mvScaleX;
    request.mvScaleY = mvScaleY;
    request.current.tanHalfFovY = std::tan(resolved.current->fovY * 0.5f);
    request.current.nearClip = resolved.current->nearClip;
    request.current.farClip = resolved.current->farClip;
    request.previous.tanHalfFovY = std::tan(resolved.previousFrame->fovY * 0.5f);
    request.previous.nearClip = resolved.previousFrame->nearClip;
    request.previous.farClip = resolved.previousFrame->farClip;
    request.toPrevious = mvreproj::MakeRelativeTransform(*resolved.previousFrameRelative);
    if (corrected && corrected->decision == mvreproj::CorrectionDecision::Correct) {
        request.previous = corrected->sameEye;
        request.toPrevious = corrected->toSameEye;
    }
    return true;
}

std::string FormatMvSelfCheckReport(const char* logPrefix, const char* unit, const MvSelfCheckReport& report) {
    const mvreproj::SelfCheckStats& s = report.stats;
    std::stringstream ss;
    ss << std::fixed << std::setprecision(3)
       << logPrefix << ": [Diag] MvCheck Eye=" << report.eye << " " << unit << " #" << report.evalIndex
       << " Samples=" << s.total << " Valid=" << s.valid
       << " skipped=" << std::setprecision(1) << s.skippedFraction * 100.0 << "% (sky or off-screen)"
       << std::setprecision(3)
       << " " << mvreproj::ConventionName(mvreproj::Convention::ToPrevious) << ": mean=" << s.meanToPrevious
       << " median=" << s.medianToPrevious << " px"
       << " " << mvreproj::ConventionName(mvreproj::Convention::ToCurrent) << ": mean=" << s.meanToCurrent
       << " median=" << s.medianToCurrent << " px"
       << " Best=" << mvreproj::ConventionName(mvreproj::BetterConvention(s))
       << " EngineMean=" << s.engineMean << " PredMean=" << s.predictedMean << " k=" << s.k
       << " RawMean=" << s.rawMean << " kRaw=" << s.kRaw
       << std::setprecision(1) << " Gated=" << s.gatedFraction * 100.0 << "% (not static-consistent with the prediction)";
    if (report.nearEstimate) {
        const mvreproj::NearSolution& n = report.nearSolution;
        ss << " NearInliers=" << n.inlierFraction * 100.0 << "% (" << n.used << " of " << n.retained
           << " informative outside the near field, " << n.informative << " informative, " << n.total << " valid) "
           << (n.valid ? "accepted" : "refused");
    }
    return ss.str();
}

namespace {

void AppendNumber(std::stringstream& ss, float v) {
    if (v >= 1e30f) ss << "max";
    else ss << v;
}

}

std::string FormatMvProjectionLine(const char* logPrefix, const char* unit, uint32_t eye, uint64_t index,
                                   const MvProjectionDiag& d) {
    std::stringstream ss;
    ss << std::fixed << std::setprecision(3)
       << logPrefix << ": [Diag] MvProjection Eye=" << eye << " " << unit << " #" << index
       << ": used=" << d.source;
    if (std::string(d.source) == "auto") ss << " estimate=" << d.autoEstimate << " record=" << d.recordNear;
    ss << " nearClip=" << d.used.nearClip << " farClip=" << d.used.farClip
       << " fovY=" << d.used.fovY << " tanHalfFovY=" << std::tan(d.used.fovY * 0.5f)
       << " projOffset=(" << d.projOffsetX << ", " << d.projOffsetY << ") aspect=" << d.aspect
       << " depthModel=" << (d.infinite ? "infinite" : "finite") << " depthSource=" << d.depthSource;
    if (d.hasRegion) {
        ss << " subrect=" << d.region.width << "x" << d.region.height;
        ss << " mvBase=(" << d.region.mvBaseX << ", " << d.region.mvBaseY << ") depthBase=(" << d.region.depthBaseX
           << ", " << d.region.depthBaseY << ")";
    }
    if (d.staticGate) {
        ss << std::setprecision(0) << " staticGate=on(" << mvreproj::kStaticGateAbsPx << " px or "
           << mvreproj::kStaticGateRelative * 100.0f << "% of the predicted motion; gated and inlier fractions are on the MvCheck lines)"
           << std::setprecision(3);
    }
    if (d.hasRecordNear && std::string(d.source) == "override" &&
        std::fabs(d.recordNear - d.used.nearClip) > 1e-4f) {
        ss << " hint{recordNearClip=" << d.recordNear << " differs from the override by "
           << (d.recordNear - d.used.nearClip) << " (record minus override)}";
    }
    if (d.hasComparison) {
        ss << " dispatch{nearClip=";
        AppendNumber(ss, d.dispatchRaw.nearClip);
        ss << " farClip=";
        AppendNumber(ss, d.dispatchRaw.farClip);
        ss << " fovY=" << d.dispatchRaw.fovY << " viewSpaceToMeters=" << d.viewSpaceToMeters << "}"
           << " record{nearClip=" << d.record.nearClip << " farClip=" << d.record.farClip
           << " fovY=" << d.record.fovY << " tanHalfFovY=" << std::tan(d.record.fovY * 0.5f) << "}";
        if (std::string(d.source) == "dispatch-desc") {
            ss << " recordMinusDispatch{nearClip=" << (d.record.nearClip - d.used.nearClip)
               << " fovY=" << (d.record.fovY - d.used.fovY) << "}";
        } else {
            ss << " recordMinusDispatch=n/a (dispatch fields unusable)";
        }
    }
    return ss.str();
}

std::string FormatMvRecoveryReport(const char* logPrefix, const char* unit, const MvSelfCheckReport& report) {
    const mvreproj::RecoveryStats& r = report.stats.recovery;
    if (!r.measured || r.samples == 0) return {};
    const double share = 100.0 / static_cast<double>(r.samples);
    std::stringstream ss;
    ss << std::fixed << std::setprecision(1)
       << logPrefix << ": [Diag] MvCheck Recovery Eye=" << report.eye << " " << unit << " #" << report.evalIndex
       << " hit=" << r.hit << " (" << r.hit * share << "%)"
       << " depthRejected=" << r.depthRejected << " (" << r.depthRejected * share << "%)"
       << " outOfSubrect=" << r.outOfSubrect << " (" << r.outOfSubrect * share << "%)"
       << " other=" << r.other << " (" << r.other * share << "%)"
       << " of " << r.samples << " measured samples (other: sky, not static-consistent or not projectable)";
    return ss.str();
}

std::string FormatMvEngineMotionReport(const char* logPrefix, const char* unit, const MvSelfCheckReport& report) {
    const mvreproj::EngineMotionStats& e = report.stats.engineMotion;
    if (e.measured == 0) return {};
    std::stringstream ss;
    ss << std::fixed << std::setprecision(1)
       << logPrefix << ": [Diag] MvCheck EngineMotion Eye=" << report.eye << " " << unit << " #" << report.evalIndex
       << " offStatic=" << e.aboveFraction * 100.0 << "% (" << e.above << " of " << e.measured << ")"
       << std::setprecision(3) << " mean=" << e.aboveMean << " px (engine vector more than "
       << std::setprecision(1) << mvreproj::kEngineMotionThresholdPx
       << " px from the static prediction toward the previous rendered frame)";
    return ss.str();
}

std::string FormatMvObjectMotionReport(const char* logPrefix, const char* unit, const MvSelfCheckReport& report) {
    const mvreproj::RecoveryStats& r = report.stats.recovery;
    if (!r.measured || r.samples == 0) return {};
    const mvreproj::RecoveryDetailStats& d = r.detail;
    std::stringstream ss;
    ss << std::fixed << std::setprecision(3)
       << logPrefix << ": [Diag] MvCheck ObjMotion Eye=" << report.eye << " " << unit << " #" << report.evalIndex
       << " added: hits=" << r.hit;
    if (r.hit > 0) {
        ss << " mean=" << d.addedMean << " px max=" << d.addedMax << " px >" << std::setprecision(1)
           << mvreproj::kAddedMotionThresholdPx << "px=" << d.addedAbove << std::setprecision(3);
    }
    ss << " | rejected=" << r.depthRejected;
    if (r.depthRejected > 0) {
        ss << " 2-5%=" << d.errorBuckets[0] << " 5-10%=" << d.errorBuckets[1] << " 10-50%=" << d.errorBuckets[2]
           << " >50%=" << d.errorBuckets[3] << " noDepth=" << d.noCapturedDepth << " nearer=" << d.nearer
           << " farther=" << d.farther;
    }
    ss << std::setprecision(1) << " | median depth hit=";
    if (r.hit > 0) ss << d.hitMedianDepth << " m";
    else ss << "n/a";
    ss << " rejected=";
    if (r.depthRejected > 0) ss << d.rejectedMedianDepth << " m";
    else ss << "n/a";
    return ss.str();
}

std::string FormatMvRawRangeReport(const char* logPrefix, const char* unit, const MvSelfCheckReport& report) {
    const mvreproj::SelfCheckStats& s = report.stats;
    std::stringstream ss;
    ss << std::fixed << std::setprecision(3)
       << logPrefix << ": [Diag] MvCheck RawMv format=" << report.mvFormat << " Eye=" << report.eye << " " << unit
       << " #" << report.evalIndex << " rawX=[" << s.rawMinX << ", " << s.rawMaxX << "] rawY=[" << s.rawMinY << ", "
       << s.rawMaxY << "] (stored values before the scale, valid grid samples)";
    return ss.str();
}

std::string FormatMvSelfCheckSkipped(const char* logPrefix, const char* unit, uint32_t eye, uint64_t index,
                                     const std::string& reason) {
    return std::string(logPrefix) + ": [Diag] MvCheck skipped " + unit + " #" + std::to_string(index) + " Eye=" +
           std::to_string(eye) + ": " + reason;
}

}
