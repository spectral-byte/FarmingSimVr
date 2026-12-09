#include <gtest/gtest.h>
#include "fidelityfx/ffx_defs.h"
#include "fidelityfx/ffx_mv_conventions.h"
#include "fidelityfx/fidelityfx_interceptor.h"
#include "luau/vr_bridge.h"
#include "ngx/mv_pass.h"
#include "ngx/ngx_interceptor.h"
#include "core/logger.h"
#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <iterator>
#include <limits>
#include <memory>
#include <thread>
#include <vector>

namespace fs25vr {
namespace {

constexpr ffxStructType_t kFrameGenerationCreateType = 0x00020000u;
constexpr ffxStructType_t kFrameGenerationDispatchType = 0x00020001u;
constexpr ffxStructType_t kBackendCreateType = 0x00000002u;

struct FakeContext {
    uint32_t id;
};

int s_nextContextId = 0;
std::vector<ffxContext> s_createdContexts;
std::vector<ffxCreateContextDescHeader*> s_createDescs;
std::vector<uint32_t> s_createFlags;
std::vector<ffxContext> s_destroyed;
std::vector<ffxContext> s_configured;
std::vector<ffxContext> s_queried;
std::vector<ffxContext> s_dispatched;
std::vector<bool> s_dispatchReset;
std::vector<const ffxDispatchDescHeader*> s_dispatchDescs;
std::vector<void*> s_dispatchMotionVectors;       // the motion vector resource each upscale dispatch received
std::vector<uint32_t> s_dispatchMotionVectorStates;
int s_failCreateNumber = 0; // 1-based create call that fails, 0 for none
int s_createCalls = 0;
std::atomic<bool> s_dispatchInFlight{false};
std::atomic<bool> s_destroyedDuringInFlightDispatch{false};
std::function<void()> s_onDispatch;

__declspec(noinline) ffxReturnCode_t MockCreate(ffxContext* context, ffxCreateContextDescHeader* desc,
                                                const ffxAllocationCallbacks*) {
    ++s_createCalls;
    if (s_failCreateNumber != 0 && s_createCalls == s_failCreateNumber) return FFX_API_RETURN_ERROR_RUNTIME_ERROR;
    s_createDescs.push_back(desc);
    for (ffxApiHeader* h = desc; h; h = h->pNext) {
        if (h->type == FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE) {
            s_createFlags.push_back(reinterpret_cast<ffxCreateContextDescUpscale*>(h)->flags);
        }
    }
    *context = new FakeContext{static_cast<uint32_t>(++s_nextContextId)};
    s_createdContexts.push_back(*context);
    return FFX_API_RETURN_OK;
}

__declspec(noinline) ffxReturnCode_t MockDestroy(ffxContext* context, const ffxAllocationCallbacks*) {
    if (s_dispatchInFlight.load()) {
        s_destroyedDuringInFlightDispatch.store(true);
    }
    s_destroyed.push_back(*context);
    delete static_cast<FakeContext*>(*context);
    *context = nullptr;
    return FFX_API_RETURN_OK;
}

__declspec(noinline) ffxReturnCode_t MockConfigure(ffxContext* context, const ffxConfigureDescHeader*) {
    s_configured.push_back(context ? *context : nullptr);
    return FFX_API_RETURN_OK;
}

__declspec(noinline) ffxReturnCode_t MockQuery(ffxContext* context, ffxQueryDescHeader*) {
    s_queried.push_back(context ? *context : nullptr);
    return FFX_API_RETURN_OK;
}

__declspec(noinline) ffxReturnCode_t MockDispatch(ffxContext* context, const ffxDispatchDescHeader* desc) {
    s_dispatchInFlight.store(true);
    if (s_onDispatch) {
        s_onDispatch();
    }
    s_dispatched.push_back(*context);
    s_dispatchDescs.push_back(desc);
    bool reset = false;
    if (desc->type == FFX_API_DISPATCH_DESC_TYPE_UPSCALE) {
        const auto* upscale = reinterpret_cast<const ffxDispatchDescUpscale*>(desc);
        reset = upscale->reset;
        s_dispatchMotionVectors.push_back(upscale->motionVectors.resource);
        s_dispatchMotionVectorStates.push_back(upscale->motionVectors.state);
    }
    s_dispatchReset.push_back(reset);
    s_dispatchInFlight.store(false);
    return FFX_API_RETURN_OK;
}

ffxCreateContextDescUpscale MakeUpscaleCreateDesc(uint32_t flags = FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE |
                                                                   FFX_UPSCALE_ENABLE_DEPTH_INVERTED) {
    ffxCreateContextDescUpscale desc{};
    desc.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
    desc.flags = flags;
    desc.maxRenderSize = {1280, 1440};
    desc.maxUpscaleSize = {2560, 2880};
    return desc;
}

ffxDispatchDescUpscale MakeUpscaleDispatchDesc(float jitterX = 0.0f, float jitterY = 0.0f) {
    ffxDispatchDescUpscale desc{};
    desc.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
    desc.jitterOffset = {jitterX, jitterY};
    desc.motionVectorScale = {1.0f, 1.0f};
    desc.renderSize = {1280, 1440};
    return desc;
}

class FidelityFxInterceptorTest : public ::testing::Test {
protected:
    std::shared_ptr<NgxInterceptor> m_ngxShared = std::make_shared<NgxInterceptor>();
    std::shared_ptr<VRBridge> m_bridgeShared = std::make_shared<VRBridge>(
        std::make_shared<OpenXrManager>(std::make_shared<NativeOpenXrDispatch>()), m_ngxShared);
    VRBridge& m_bridge = *m_bridgeShared;
    FidelityFxInterceptor m_ffx;

    void SetUp() override {
        s_nextContextId = 0;
        s_createdContexts.clear();
        s_createDescs.clear();
        s_createFlags.clear();
        s_destroyed.clear();
        s_configured.clear();
        s_queried.clear();
        s_dispatched.clear();
        s_dispatchReset.clear();
        s_dispatchDescs.clear();
        s_failCreateNumber = 0;
        s_createCalls = 0;
        s_dispatchInFlight.store(false);
        s_destroyedDuringInFlightDispatch.store(false);
        s_onDispatch = nullptr;
        m_ffx.DetachAll();
        ResetBridge();
    }

    void TearDown() override {
        s_onDispatch = nullptr;
        s_dispatchInFlight.store(false);
        m_ffx.DetachAll();
        ResetBridge();
    }

    void ResetBridge() {
        m_bridge.SetRenderingMode(VRRenderingMode::AFR);
        m_bridge.SetSubPassIndex(0);
        m_bridge.SetFrameParity(0);
        m_bridge.Set2DViewActive(false);
        m_bridge.SetMenuVisible(false);
    }

    void AttachAll() {
        ASSERT_TRUE(m_ffx.AttachDirect(&MockCreate, &MockDestroy, &MockConfigure, &MockQuery, &MockDispatch));
        m_ffx.SetVRBridge(&m_bridge);
    }

    ffxContext CreateUpscaler() {
        ffxContext context = nullptr;
        auto desc = MakeUpscaleCreateDesc();
        EXPECT_EQ(MockCreate(&context, &desc.header, nullptr), FFX_API_RETURN_OK);
        return context;
    }

    ffxReturnCode_t Dispatch(ffxContext context, const ffxDispatchDescUpscale& desc) {
        return MockDispatch(&context, &desc.header);
    }
};

TEST_F(FidelityFxInterceptorTest, CreatingAnUpscalerCreatesTwoContextsWithTheSameDescriptionBehindOneVirtualHandle) {
    AttachAll();
    ffxContext context = nullptr;
    auto desc = MakeUpscaleCreateDesc(FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE | FFX_UPSCALE_ENABLE_AUTO_EXPOSURE);
    ASSERT_EQ(MockCreate(&context, &desc.header, nullptr), FFX_API_RETURN_OK);

    ASSERT_EQ(s_createdContexts.size(), 2u);
    ASSERT_EQ(s_createFlags.size(), 2u);
    EXPECT_EQ(s_createFlags[0], s_createFlags[1]);
    EXPECT_EQ(s_createFlags[0], FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE | FFX_UPSCALE_ENABLE_AUTO_EXPOSURE);
    EXPECT_EQ(s_createDescs[0], s_createDescs[1]);

    ASSERT_NE(context, nullptr);
    EXPECT_TRUE(m_ffx.IsVirtualContext(context));
    EXPECT_EQ(m_ffx.GetActiveVirtualContextCount(), 1u);
    VirtualFfxContext* virtualContext = m_ffx.GetVirtualContext(context);
    ASSERT_NE(virtualContext, nullptr);
    EXPECT_EQ(virtualContext->left, s_createdContexts[0]);
    EXPECT_EQ(virtualContext->right, s_createdContexts[1]);
    EXPECT_NE(context, s_createdContexts[0]);
    EXPECT_NE(context, s_createdContexts[1]);
}

TEST_F(FidelityFxInterceptorTest, FailingToCreateTheSecondContextRollsBackTheFirst) {
    AttachAll();
    s_failCreateNumber = 2;
    ffxContext context = nullptr;
    auto desc = MakeUpscaleCreateDesc();
    EXPECT_EQ(MockCreate(&context, &desc.header, nullptr), FFX_API_RETURN_ERROR_RUNTIME_ERROR);

    EXPECT_EQ(m_ffx.GetActiveVirtualContextCount(), 0u);
    ASSERT_EQ(s_destroyed.size(), 1u);
    EXPECT_EQ(s_destroyed[0], s_createdContexts[0]);
    EXPECT_EQ(context, nullptr);
}

TEST_F(FidelityFxInterceptorTest, FailingToCreateTheFirstContextReturnsTheErrorWithoutAVirtualContext) {
    AttachAll();
    s_failCreateNumber = 1;
    ffxContext context = nullptr;
    auto desc = MakeUpscaleCreateDesc();
    EXPECT_EQ(MockCreate(&context, &desc.header, nullptr), FFX_API_RETURN_ERROR_RUNTIME_ERROR);
    EXPECT_EQ(m_ffx.GetActiveVirtualContextCount(), 0u);
    EXPECT_TRUE(s_destroyed.empty());
}

TEST_F(FidelityFxInterceptorTest, UnknownContextTypesPassThroughUntouched) {
    AttachAll();
    ffxApiHeader frameGeneration{kFrameGenerationCreateType, nullptr};
    ffxContext context = nullptr;
    ASSERT_EQ(MockCreate(&context, &frameGeneration, nullptr), FFX_API_RETURN_OK);

    ASSERT_EQ(s_createdContexts.size(), 1u);
    EXPECT_EQ(context, s_createdContexts[0]);
    EXPECT_FALSE(m_ffx.IsVirtualContext(context));
    EXPECT_EQ(m_ffx.GetActiveVirtualContextCount(), 0u);

    ffxApiHeader dispatchDesc{kFrameGenerationDispatchType, nullptr};
    EXPECT_EQ(MockDispatch(&context, &dispatchDesc), FFX_API_RETURN_OK);
    ASSERT_EQ(s_dispatched.size(), 1u);
    EXPECT_EQ(s_dispatched[0], s_createdContexts[0]);
    EXPECT_EQ(s_dispatchDescs[0], &dispatchDesc);

    EXPECT_EQ(MockConfigure(&context, &dispatchDesc), FFX_API_RETURN_OK);
    EXPECT_EQ(s_configured, std::vector<ffxContext>{s_createdContexts[0]});
    EXPECT_EQ(MockQuery(&context, &dispatchDesc), FFX_API_RETURN_OK);
    EXPECT_EQ(s_queried, std::vector<ffxContext>{s_createdContexts[0]});

    ffxContext created = context;
    EXPECT_EQ(MockDestroy(&context, nullptr), FFX_API_RETURN_OK);
    EXPECT_EQ(s_destroyed, std::vector<ffxContext>{created});
}

TEST_F(FidelityFxInterceptorTest, AnUpscaleDescriptorFoundLaterInTheChainStillVirtualizes) {
    AttachAll();
    auto upscale = MakeUpscaleCreateDesc();
    ffxApiHeader backend{kBackendCreateType, &upscale.header};
    ffxContext context = nullptr;
    ASSERT_EQ(MockCreate(&context, &backend, nullptr), FFX_API_RETURN_OK);
    EXPECT_TRUE(m_ffx.IsVirtualContext(context));
    EXPECT_EQ(s_createdContexts.size(), 2u);
}

TEST_F(FidelityFxInterceptorTest, DispatchesRouteToTheEyeContextBySubPassUnderSequentialDualPass) {
    AttachAll();
    ffxContext context = CreateUpscaler();
    m_bridge.SetRenderingMode(VRRenderingMode::SequentialDualPass);
    auto desc = MakeUpscaleDispatchDesc();

    m_bridge.SetSubPassIndex(0);
    EXPECT_EQ(Dispatch(context, desc), FFX_API_RETURN_OK);
    m_bridge.SetSubPassIndex(1);
    EXPECT_EQ(Dispatch(context, desc), FFX_API_RETURN_OK);
    m_bridge.SetSubPassIndex(0);
    EXPECT_EQ(Dispatch(context, desc), FFX_API_RETURN_OK);

    ASSERT_EQ(s_dispatched.size(), 3u);
    EXPECT_EQ(s_dispatched[0], s_createdContexts[0]);
    EXPECT_EQ(s_dispatched[1], s_createdContexts[1]);
    EXPECT_EQ(s_dispatched[2], s_createdContexts[0]);
}

TEST_F(FidelityFxInterceptorTest, DispatchesRouteByFrameParityUnderAlternateFrameRendering) {
    AttachAll();
    ffxContext context = CreateUpscaler();
    auto desc = MakeUpscaleDispatchDesc();

    m_bridge.SetFrameParity(0);
    Dispatch(context, desc);
    m_bridge.SetFrameParity(1);
    Dispatch(context, desc);

    ASSERT_EQ(s_dispatched.size(), 2u);
    EXPECT_EQ(s_dispatched[0], s_createdContexts[0]);
    EXPECT_EQ(s_dispatched[1], s_createdContexts[1]);
}

TEST_F(FidelityFxInterceptorTest, MenusAndTwoDimensionalModeUseOneContext) {
    AttachAll();
    ffxContext context = CreateUpscaler();
    m_bridge.SetRenderingMode(VRRenderingMode::SequentialDualPass);
    auto desc = MakeUpscaleDispatchDesc();

    m_bridge.SetMenuVisible(true);
    m_bridge.SetSubPassIndex(1);
    Dispatch(context, desc);
    m_bridge.SetMenuVisible(false);
    m_bridge.Set2DViewActive(true);
    Dispatch(context, desc);

    ASSERT_EQ(s_dispatched.size(), 2u);
    EXPECT_EQ(s_dispatched[0], s_createdContexts[0]);
    EXPECT_EQ(s_dispatched[1], s_createdContexts[0]);
}

TEST_F(FidelityFxInterceptorTest, WithoutABridgeDispatchesGoToTheLeftContext) {
    ASSERT_TRUE(m_ffx.AttachDirect(&MockCreate, &MockDestroy, &MockConfigure, &MockQuery, &MockDispatch));
    ffxContext context = CreateUpscaler();
    auto desc = MakeUpscaleDispatchDesc();
    EXPECT_EQ(Dispatch(context, desc), FFX_API_RETURN_OK);
    ASSERT_EQ(s_dispatched.size(), 1u);
    EXPECT_EQ(s_dispatched[0], s_createdContexts[0]);
}

TEST_F(FidelityFxInterceptorTest, ADiscontinuityFlushSetsTheResetFlagForBothContextsOnceAndRestoresTheDescriptor) {
    AttachAll();
    ffxContext context = CreateUpscaler();
    m_bridge.SetRenderingMode(VRRenderingMode::SequentialDualPass);
    auto desc = MakeUpscaleDispatchDesc();
    m_bridge.SetSubPassIndex(0);
    Dispatch(context, desc);
    m_bridge.SetSubPassIndex(1);
    Dispatch(context, desc);
    s_dispatchReset.clear();
    s_dispatched.clear();

    m_ffx.TriggerDiscontinuityFlush();

    m_bridge.SetSubPassIndex(0);
    Dispatch(context, desc);
    m_bridge.SetSubPassIndex(1);
    Dispatch(context, desc);
    m_bridge.SetSubPassIndex(0);
    Dispatch(context, desc);
    m_bridge.SetSubPassIndex(1);
    Dispatch(context, desc);

    ASSERT_EQ(s_dispatchReset.size(), 4u);
    EXPECT_TRUE(s_dispatchReset[0]);
    EXPECT_TRUE(s_dispatchReset[1]);
    EXPECT_FALSE(s_dispatchReset[2]);
    EXPECT_FALSE(s_dispatchReset[3]);
    EXPECT_FALSE(desc.reset) << "the game's descriptor must not keep our reset";
}

TEST_F(FidelityFxInterceptorTest, AnEngineRequestedResetSurvivesTheFlushRestore) {
    AttachAll();
    ffxContext context = CreateUpscaler();
    auto desc = MakeUpscaleDispatchDesc();
    desc.reset = true;
    Dispatch(context, desc);
    ASSERT_EQ(s_dispatchReset.size(), 1u);
    EXPECT_TRUE(s_dispatchReset[0]);
    EXPECT_TRUE(desc.reset);
}

TEST_F(FidelityFxInterceptorTest, SwitchingTheStereoPresentationModeResetsBothContexts) {
    AttachAll();
    ffxContext context = CreateUpscaler();
    auto desc = MakeUpscaleDispatchDesc();

    m_bridge.SetRenderingMode(VRRenderingMode::AFR);
    m_bridge.SetFrameParity(0);
    Dispatch(context, desc);
    m_bridge.SetFrameParity(1);
    Dispatch(context, desc);
    s_dispatchReset.clear();

    m_bridge.SetRenderingMode(VRRenderingMode::SequentialDualPass);
    m_bridge.SetSubPassIndex(0);
    Dispatch(context, desc);
    m_bridge.SetSubPassIndex(1);
    Dispatch(context, desc);
    m_bridge.SetSubPassIndex(0);
    Dispatch(context, desc);

    ASSERT_EQ(s_dispatchReset.size(), 3u);
    EXPECT_TRUE(s_dispatchReset[0]);
    EXPECT_TRUE(s_dispatchReset[1]);
    EXPECT_FALSE(s_dispatchReset[2]);
}

TEST_F(FidelityFxInterceptorTest, DestroyingAVirtualContextDestroysBothAndClearsTheHandle) {
    AttachAll();
    ffxContext context = CreateUpscaler();
    ASSERT_EQ(m_ffx.GetActiveVirtualContextCount(), 1u);

    EXPECT_EQ(MockDestroy(&context, nullptr), FFX_API_RETURN_OK);

    EXPECT_EQ(context, nullptr);
    EXPECT_EQ(m_ffx.GetActiveVirtualContextCount(), 0u);
    ASSERT_EQ(s_destroyed.size(), 2u);
    EXPECT_NE(s_destroyed[0], s_destroyed[1]);
}

TEST_F(FidelityFxInterceptorTest, ConfigureReachesBothContextsAndQueryTheLeftOne) {
    AttachAll();
    ffxContext context = CreateUpscaler();
    ffxApiHeader desc{0x00010006u, nullptr};

    EXPECT_EQ(MockConfigure(&context, &desc), FFX_API_RETURN_OK);
    ASSERT_EQ(s_configured.size(), 2u);
    EXPECT_EQ(s_configured[0], s_createdContexts[0]);
    EXPECT_EQ(s_configured[1], s_createdContexts[1]);

    EXPECT_EQ(MockQuery(&context, &desc), FFX_API_RETURN_OK);
    ASSERT_EQ(s_queried.size(), 1u);
    EXPECT_EQ(s_queried[0], s_createdContexts[0]);
}

TEST_F(FidelityFxInterceptorTest, ConfigureAndQueryWithoutAContextPassThrough) {
    AttachAll();
    ffxApiHeader desc{0x00010002u, nullptr};
    EXPECT_EQ(MockQuery(nullptr, &desc), FFX_API_RETURN_OK);
    EXPECT_EQ(MockConfigure(nullptr, &desc), FFX_API_RETURN_OK);
    EXPECT_EQ(s_queried, std::vector<ffxContext>{nullptr});
    EXPECT_EQ(s_configured, std::vector<ffxContext>{nullptr});
}

TEST_F(FidelityFxInterceptorTest, DiagnosticsShowStrictAlternationAndPerEyeJitter) {
    AttachAll();
    ffxContext context = CreateUpscaler();
    m_bridge.SetRenderingMode(VRRenderingMode::SequentialDualPass);
    m_ffx.ArmDiagnostics(8);

    for (int frame = 0; frame < 4; ++frame) {
        auto left = MakeUpscaleDispatchDesc(0.25f, -0.5f);
        auto right = MakeUpscaleDispatchDesc(-0.25f, 0.5f);
        m_bridge.SetSubPassIndex(0);
        Dispatch(context, left);
        m_bridge.SetSubPassIndex(1);
        Dispatch(context, right);
    }

    EXPECT_EQ(m_ffx.GetDiagDispatchesRemaining(), 0u);
    EXPECT_EQ(m_ffx.GetDiagLongestContextRun(), 1u);
    auto leftSummary = m_ffx.GetDiagJitterSummary(0);
    auto rightSummary = m_ffx.GetDiagJitterSummary(1);
    EXPECT_EQ(leftSummary.dispatches, 4u);
    EXPECT_EQ(rightSummary.dispatches, 4u);
    EXPECT_EQ(leftSummary.distinctOffsets, 1u);
    EXPECT_FLOAT_EQ(leftSummary.minX, 0.25f);
    EXPECT_FLOAT_EQ(rightSummary.maxY, 0.5f);
}

TEST_F(FidelityFxInterceptorTest, VirtualizingAContextArmsDiagnostics) {
    AttachAll();
    EXPECT_EQ(m_ffx.GetDiagDispatchesRemaining(), 0u);
    CreateUpscaler();
    EXPECT_EQ(m_ffx.GetDiagDispatchesRemaining(), FidelityFxInterceptor::kDefaultDiagDispatches);
}

TEST_F(FidelityFxInterceptorTest, DispatchesOfOtherTypesOnAVirtualContextGoToTheLeftContextUntouched) {
    AttachAll();
    ffxContext context = CreateUpscaler();
    m_bridge.SetFrameParity(1);
    ffxApiHeader other{kFrameGenerationDispatchType, nullptr};
    EXPECT_EQ(MockDispatch(&context, &other), FFX_API_RETURN_OK);
    ASSERT_EQ(s_dispatched.size(), 1u);
    EXPECT_EQ(s_dispatched[0], s_createdContexts[0]);
    EXPECT_EQ(s_dispatchDescs[0], &other);
}

// ---- Reading the dispatch's conventions ----

constexpr uint32_t kSupportedCreateFlags = FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE | FFX_UPSCALE_ENABLE_DEPTH_INVERTED;

TEST(FfxDefsTest, ResourceStatesCarryTheSdkValues) {
    EXPECT_EQ(FFX_API_RESOURCE_STATE_COMPUTE_READ, 4u);
    EXPECT_EQ(FFX_API_RESOURCE_STATE_PIXEL_READ, 8u);
    EXPECT_EQ(FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ, 12u);
}

TEST(FfxMvConventionsTest, ReadsTheMotionVectorScaleAndJitterFromTheDispatchDescription) {
    auto desc = MakeUpscaleDispatchDesc(0.25f, -0.125f);
    desc.motionVectorScale = {-2.0f, 3.0f};
    FfxMvConventions c = ReadFfxMvConventions(kSupportedCreateFlags, desc);
    EXPECT_EQ(c.unsupportedReason, nullptr);
    EXPECT_FLOAT_EQ(c.mvScaleX, -2.0f);
    EXPECT_FLOAT_EQ(c.mvScaleY, 3.0f);
    EXPECT_FLOAT_EQ(c.jitterX, 0.25f);
    EXPECT_FLOAT_EQ(c.jitterY, -0.125f);
    EXPECT_TRUE(c.depthInverted);
}

TEST(FfxMvConventionsTest, ReadsTheProjectionFromTheDispatchCameraFields) {
    auto desc = MakeUpscaleDispatchDesc();
    desc.cameraNear = 0.1f;
    desc.cameraFar = 1000.0f;
    desc.cameraFovAngleVertical = 1.0f;
    FfxMvConventions c = ReadFfxMvConventions(kSupportedCreateFlags, desc);
    ASSERT_TRUE(c.hasProjection);
    EXPECT_NEAR(c.tanHalfFovY, 0.5463025f, 1e-6f);
    EXPECT_FLOAT_EQ(c.nearClip, 0.1f);
    EXPECT_FLOAT_EQ(c.farClip, 1000.0f);
}

TEST(FfxMvConventionsTest, ViewSpaceToMetersFactorScalesNearAndFar) {
    auto desc = MakeUpscaleDispatchDesc();
    desc.cameraNear = 0.1f;
    desc.cameraFar = 1000.0f;
    desc.cameraFovAngleVertical = 1.0f;
    desc.viewSpaceToMetersFactor = 2.0f;
    FfxMvConventions c = ReadFfxMvConventions(kSupportedCreateFlags, desc);
    ASSERT_TRUE(c.hasProjection);
    EXPECT_FLOAT_EQ(c.nearClip, 0.2f);
    EXPECT_FLOAT_EQ(c.farClip, 2000.0f);
}

TEST(FfxMvConventionsTest, NearAndFarGivenSwappedForReverseDepthAreNormalised) {
    auto desc = MakeUpscaleDispatchDesc();
    desc.cameraNear = 1000.0f;
    desc.cameraFar = 0.1f;
    desc.cameraFovAngleVertical = 1.0f;
    FfxMvConventions c = ReadFfxMvConventions(kSupportedCreateFlags, desc);
    ASSERT_TRUE(c.hasProjection);
    EXPECT_FLOAT_EQ(c.nearClip, 0.1f);
    EXPECT_FLOAT_EQ(c.farClip, 1000.0f);
}

TEST(FfxMvConventionsTest, UnusableCameraFieldsLeaveTheProjectionToTheCameraRecord) {
    auto desc = MakeUpscaleDispatchDesc();
    EXPECT_FALSE(ReadFfxMvConventions(kSupportedCreateFlags, desc).hasProjection);
    desc.cameraNear = 0.1f;
    desc.cameraFar = std::numeric_limits<float>::max(); // an infinite far plane
    desc.cameraFovAngleVertical = 1.0f;
    EXPECT_FALSE(ReadFfxMvConventions(kSupportedCreateFlags, desc).hasProjection);
    desc.cameraFar = 1000.0f;
    desc.cameraFovAngleVertical = 0.0f;
    EXPECT_FALSE(ReadFfxMvConventions(kSupportedCreateFlags, desc).hasProjection);
}

TEST(FfxMvConventionsTest, NonFiniteViewSpaceToMetersAndFovInputsAreRejected) {
    auto base = MakeUpscaleDispatchDesc();
    base.cameraNear = 0.1f;
    base.cameraFar = 1000.0f;
    base.cameraFovAngleVertical = 1.0f;

    auto infFactor = base;
    infFactor.viewSpaceToMetersFactor = std::numeric_limits<float>::infinity();
    EXPECT_FALSE(ReadFfxMvConventions(kSupportedCreateFlags, infFactor).hasProjection);

    auto nanFactor = base;
    nanFactor.viewSpaceToMetersFactor = std::numeric_limits<float>::quiet_NaN();
    EXPECT_FALSE(ReadFfxMvConventions(kSupportedCreateFlags, nanFactor).hasProjection);

    auto negFactor = base;
    negFactor.viewSpaceToMetersFactor = -1.0f;
    EXPECT_FALSE(ReadFfxMvConventions(kSupportedCreateFlags, negFactor).hasProjection);

    auto infDepthFactor = base;
    infDepthFactor.cameraFar = std::numeric_limits<float>::max();
    infDepthFactor.viewSpaceToMetersFactor = std::numeric_limits<float>::infinity();
    EXPECT_FALSE(ReadFfxMvConventions(kSupportedCreateFlags | FFX_UPSCALE_ENABLE_DEPTH_INFINITE, infDepthFactor).hasProjection);

    auto nanFov = base;
    nanFov.cameraFovAngleVertical = std::numeric_limits<float>::quiet_NaN();
    EXPECT_FALSE(ReadFfxMvConventions(kSupportedCreateFlags, nanFov).hasProjection);

    auto infFov = base;
    infFov.cameraFovAngleVertical = std::numeric_limits<float>::infinity();
    EXPECT_FALSE(ReadFfxMvConventions(kSupportedCreateFlags, infFov).hasProjection);
}

TEST(FfxMvConventionsTest, InfiniteDepthTakesTheNearPlaneWhicheverFieldCarriesIt) {
    constexpr uint32_t kInfiniteFlags = kSupportedCreateFlags | FFX_UPSCALE_ENABLE_DEPTH_INFINITE;
    auto desc = MakeUpscaleDispatchDesc();
    desc.cameraFovAngleVertical = 1.0f;
    desc.viewSpaceToMetersFactor = 2.0f;
    desc.cameraNear = 0.1f;
    desc.cameraFar = std::numeric_limits<float>::max();
    FfxMvConventions c = ReadFfxMvConventions(kInfiniteFlags, desc);
    EXPECT_TRUE(c.depthInfinite);
    ASSERT_TRUE(c.hasProjection);
    EXPECT_FLOAT_EQ(c.nearClip, 0.2f);
    desc.cameraFar = 0.0f;
    c = ReadFfxMvConventions(kInfiniteFlags, desc);
    ASSERT_TRUE(c.hasProjection);
    EXPECT_FLOAT_EQ(c.nearClip, 0.2f);
    desc.cameraNear = std::numeric_limits<float>::max();
    desc.cameraFar = 0.1f;
    c = ReadFfxMvConventions(kInfiniteFlags, desc);
    ASSERT_TRUE(c.hasProjection);
    EXPECT_FLOAT_EQ(c.nearClip, 0.2f);
    desc.cameraNear = desc.cameraFar = 0.0f;
    EXPECT_FALSE(ReadFfxMvConventions(kInfiniteFlags, desc).hasProjection);
}

TEST(FfxMvConventionsTest, ANegativeXMotionVectorScaleIsReadWithItsSign) {
    auto desc = MakeUpscaleDispatchDesc();
    desc.motionVectorScale = {-3004.0f, 1690.0f};
    FfxMvConventions c = ReadFfxMvConventions(kSupportedCreateFlags | FFX_UPSCALE_ENABLE_DEPTH_INFINITE, desc);
    EXPECT_EQ(c.unsupportedReason, nullptr);
    EXPECT_FLOAT_EQ(c.mvScaleX, -3004.0f);
    EXPECT_FLOAT_EQ(c.mvScaleY, 1690.0f);
}

TEST(FfxMvConventionsTest, ConventionsTheCorrectionCannotHonourAreReportedAsUnsupported) {
    auto desc = MakeUpscaleDispatchDesc();
    EXPECT_NE(ReadFfxMvConventions(FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE, desc).unsupportedReason, nullptr)
        << "forward-Z depth";
    EXPECT_EQ(ReadFfxMvConventions(kSupportedCreateFlags | FFX_UPSCALE_ENABLE_DEPTH_INFINITE, desc).unsupportedReason, nullptr)
        << "reverse-Z with an infinite far plane is supported";
    EXPECT_NE(ReadFfxMvConventions(FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE | FFX_UPSCALE_ENABLE_DEPTH_INFINITE, desc)
                  .unsupportedReason, nullptr) << "forward-Z with an infinite far plane";
    EXPECT_NE(ReadFfxMvConventions(kSupportedCreateFlags | FFX_UPSCALE_ENABLE_DISPLAY_RESOLUTION_MOTION_VECTORS, desc)
                  .unsupportedReason, nullptr);
    EXPECT_NE(ReadFfxMvConventions(kSupportedCreateFlags | FFX_UPSCALE_ENABLE_MOTION_VECTORS_JITTER_CANCELLATION, desc)
                  .unsupportedReason, nullptr);
    EXPECT_EQ(ReadFfxMvConventions(kSupportedCreateFlags | FFX_UPSCALE_ENABLE_AUTO_EXPOSURE, desc).unsupportedReason, nullptr);
}

class FfxFakeMvPass : public IMotionVectorPass {
public:
    int recordCount = 0;
    int pollCount = 0;
    MvPassInputs lastInputs;
    ID3D12Resource* output = reinterpret_cast<ID3D12Resource*>(0xBEEF);
    bool fail = false;
    uint32_t textureWidth = 1920;
    uint32_t textureHeight = 1080;
    int invalidateCount = 0;
    std::string objectMotionFailure;
    bool reportEveryCheck = false;
    mvreproj::RecoveryStats recoveryWhenRecovering;
    mvreproj::EngineMotionStats engineMotionWhenChecking;
    std::vector<MvCorrectionRequest> corrections;
    std::vector<MvSelfCheckRequest> selfChecks;
    std::vector<MvSelfCheckReport> pendingReports;
    void InvalidateObjectMotion() override { ++invalidateCount; }
    std::vector<MvSelfCheckReport> PollSelfCheck() override {
        ++pollCount;
        std::vector<MvSelfCheckReport> out;
        out.swap(pendingReports);
        return out;
    }
    MvPassResult Record(const MvPassInputs& inputs) override {
        ++recordCount;
        lastInputs = inputs;
        if (inputs.correction) corrections.push_back(*inputs.correction);
        if (inputs.selfCheck) selfChecks.push_back(*inputs.selfCheck);
        MvPassResult r;
        if (fail) { r.failureReason = "unsupported motion vector format"; return r; }
        r.ok = true;
        r.output = output;
        const mvreproj::RenderRegion* requested =
            inputs.correction ? &inputs.correction->region : (inputs.selfCheck ? &inputs.selfCheck->region : nullptr);
        if (requested) {
            r.regionResolved = true;
            r.region = mvreproj::ResolveRenderRegion(*requested, textureWidth, textureHeight, textureWidth,
                                                     textureHeight);
        }
        if (inputs.correction && inputs.correction->objectMotion.mode != ObjectMotionMode::Off) {
            r.objectMotionFailure = objectMotionFailure;
        }
        if (reportEveryCheck && inputs.selfCheck) {
            MvSelfCheckReport report;
            report.eye = inputs.selfCheck->eye;
            report.evalIndex = inputs.selfCheck->evalIndex;
            report.stats.engineMotion = engineMotionWhenChecking;
            if (inputs.correction && inputs.correction->objectMotion.mode == ObjectMotionMode::Recover) {
                report.stats.recovery = recoveryWhenRecovering;
            }
            pendingReports.push_back(report);
        }
        return r;
    }
};

volatile int s_dummyNgxCalls = 0;
struct DummyNgx {
    __declspec(noinline) static NVSDK_NGX_Result Create(ID3D12GraphicsCommandList*, NVSDK_NGX_Feature,
                                                       NVSDK_NGX_Parameter*, NVSDK_NGX_Handle** out) {
        static unsigned int nextId = 1;
        s_dummyNgxCalls = s_dummyNgxCalls + 1;
        auto* h = new NVSDK_NGX_Handle();
        h->Id = nextId++;
        *out = h;
        return NVSDK_NGX_Result_Success;
    }
    __declspec(noinline) static NVSDK_NGX_Result Release(NVSDK_NGX_Handle* h) {
        s_dummyNgxCalls = s_dummyNgxCalls + 2;
        delete h;
        return NVSDK_NGX_Result_Success;
    }
    __declspec(noinline) static NVSDK_NGX_Result Eval(ID3D12GraphicsCommandList*, const NVSDK_NGX_Handle*,
                                                     const NVSDK_NGX_Parameter*, PFN_NVSDK_NGX_ProgressCallback) {
        s_dummyNgxCalls = s_dummyNgxCalls + 4;
        return NVSDK_NGX_Result_Success;
    }
};

CameraRecord FfxCamera(uint32_t eye, double x) {
    CameraRecord r;
    r.eye = eye;
    r.position[0] = x;
    r.fovY = 1.0f;
    r.nearClip = 0.15f;
    r.farClip = 2000.0f;
    return r;
}

class FfxMvCorrectionTest : public FidelityFxInterceptorTest {
protected:
    FfxFakeMvPass* m_pass = nullptr;
    int m_factoryCalls = 0;
    ffxContext m_context = nullptr;
    ID3D12GraphicsCommandList* m_cmdList = reinterpret_cast<ID3D12GraphicsCommandList*>(0x1000);
    ID3D12Resource* m_engineMv = reinterpret_cast<ID3D12Resource*>(0xAAA0);
    ID3D12Resource* m_engineDepth = reinterpret_cast<ID3D12Resource*>(0xDDD0);

    void SetUp() override {
        FidelityFxInterceptorTest::SetUp();
        s_dispatchMotionVectors.clear();
        s_dispatchMotionVectorStates.clear();
        m_ffx.SetMvFixEnabled(false);
        AttachAll();
        m_ffx.SetMotionVectorPassFactory([this](ID3D12GraphicsCommandList*) {
            ++m_factoryCalls;
            auto pass = std::make_unique<FfxFakeMvPass>();
            m_pass = pass.get();
            return std::unique_ptr<IMotionVectorPass>(std::move(pass));
        });
        m_context = CreateUpscaler();
        m_ffx.ArmDiagnostics(0);
    }
    void TearDown() override {
        m_ffx.SetMvFixEnabled(false);
        FidelityFxInterceptorTest::TearDown();
    }

    void SetUpSdpWithRecords(VRRenderingMode mode = VRRenderingMode::SequentialDualPass) {
        m_bridge.SetRenderingMode(mode);
        CameraRecordStore& cameras = m_bridge.GetCameraRecords();
        ASSERT_TRUE(cameras.Report(FfxCamera(0, 10.0)));
        cameras.AdvanceFrame();
        ASSERT_TRUE(cameras.Report(FfxCamera(1, 10.064)));
        cameras.AdvanceFrame();
        ASSERT_TRUE(cameras.Report(FfxCamera(0, 10.0)));
        m_bridge.SetSubPassIndex(0);
    }

    ffxDispatchDescUpscale MakeDesc() {
        auto desc = MakeUpscaleDispatchDesc();
        desc.commandList = m_cmdList;
        desc.depth.resource = m_engineDepth;
        desc.motionVectors.resource = m_engineMv;
        desc.motionVectors.state = 2;
        desc.motionVectorScale = {2.0f, 2.0f};
        desc.cameraNear = 0.2f;
        desc.cameraFar = 3000.0f;
        desc.cameraFovAngleVertical = 0.8f;
        return desc;
    }
};

TEST_F(FfxMvCorrectionTest, FsrReceivesTheInjectorsTextureAndTheGamesDescriptionIsRestored) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    auto desc = MakeDesc();
    Dispatch(m_context, desc);

    ASSERT_NE(m_pass, nullptr);
    EXPECT_EQ(m_pass->recordCount, 1);
    EXPECT_EQ(m_pass->lastInputs.cmdList, m_cmdList);
    EXPECT_EQ(m_pass->lastInputs.depth, m_engineDepth);
    EXPECT_EQ(m_pass->lastInputs.motionVectors, m_engineMv);
    ASSERT_EQ(s_dispatchMotionVectors.size(), 1u);
    EXPECT_EQ(s_dispatchMotionVectors[0], m_pass->output);
    EXPECT_EQ(s_dispatchMotionVectorStates[0], FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
    EXPECT_EQ(desc.motionVectors.resource, m_engineMv);
    EXPECT_EQ(desc.motionVectors.state, 2u);
}

TEST_F(FfxMvCorrectionTest, TheCorrectionUsesTheDispatchsScaleAndCameraFieldsNotTheRecords) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    auto desc = MakeDesc();
    desc.cameraFovAngleVertical = 0.8f; // the record says 1.0 rad
    Dispatch(m_context, desc);

    ASSERT_NE(m_pass, nullptr);
    ASSERT_EQ(m_pass->corrections.size(), 1u);
    const MvCorrectionRequest& r = m_pass->corrections[0];
    EXPECT_FLOAT_EQ(r.mvScaleX, 2.0f);
    EXPECT_FLOAT_EQ(r.mvScaleY, 2.0f);
    EXPECT_NEAR(r.current.tanHalfFovY, std::tan(0.4f), 1e-6f);
    EXPECT_FLOAT_EQ(r.current.nearClip, 0.2f);
    EXPECT_FLOAT_EQ(r.current.farClip, 3000.0f);
    EXPECT_NEAR(r.previousFrame.tanHalfFovY, std::tan(0.4f), 1e-6f);
    EXPECT_NEAR(r.sameEye.tanHalfFovY, std::tan(0.4f), 1e-6f);
    EXPECT_NEAR(r.toPreviousFrame.c[0], -0.064f, 1e-5f);
    EXPECT_NEAR(r.toSameEye.c[0], 0.0f, 1e-5f);
}

TEST_F(FfxMvCorrectionTest, WithoutDispatchCameraFieldsTheRecordsProjectionIsUsed) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    auto desc = MakeDesc();
    desc.cameraNear = desc.cameraFar = desc.cameraFovAngleVertical = 0.0f;
    Dispatch(m_context, desc);
    ASSERT_NE(m_pass, nullptr);
    ASSERT_EQ(m_pass->corrections.size(), 1u);
    EXPECT_NEAR(m_pass->corrections[0].current.tanHalfFovY, std::tan(0.5f), 1e-6f);
    EXPECT_FLOAT_EQ(m_pass->corrections[0].current.nearClip, 0.15f);
}

TEST_F(FfxMvCorrectionTest, SwitchableAtRuntimeIndependentlyOfNgx) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(false);
    auto desc = MakeDesc();
    Dispatch(m_context, desc);
    ASSERT_EQ(s_dispatchMotionVectors.size(), 1u);
    EXPECT_EQ(s_dispatchMotionVectors[0], m_engineMv);
    EXPECT_EQ(m_factoryCalls, 0);

    m_ffx.SetMvFixEnabled(true);
    Dispatch(m_context, desc);
    EXPECT_EQ(s_dispatchMotionVectors.back(), m_pass->output);

    m_ffx.SetMvFixEnabled(false);
    Dispatch(m_context, desc);
    EXPECT_EQ(s_dispatchMotionVectors.back(), m_engineMv);
    EXPECT_EQ(m_pass->recordCount, 1);
}

TEST_F(FfxMvCorrectionTest, MenusAndTwoDimensionalModeKeepTheEnginesMotionVectors) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    auto desc = MakeDesc();
    m_bridge.SetMenuVisible(true);
    Dispatch(m_context, desc);
    m_bridge.SetMenuVisible(false);
    m_bridge.Set2DViewActive(true);
    Dispatch(m_context, desc);
    ASSERT_EQ(s_dispatchMotionVectors.size(), 2u);
    EXPECT_EQ(s_dispatchMotionVectors[0], m_engineMv);
    EXPECT_EQ(s_dispatchMotionVectors[1], m_engineMv);
    EXPECT_EQ(m_factoryCalls, 0);
}

TEST_F(FfxMvCorrectionTest, AlternateFrameRenderingCorrectsWithTheObjectMotionEyeStride) {
    SetUpSdpWithRecords(VRRenderingMode::AFR);
    m_ffx.SetMvFixEnabled(true);
    auto desc = MakeDesc();
    Dispatch(m_context, desc);
    ASSERT_NE(m_pass, nullptr);
    ASSERT_EQ(m_pass->corrections.size(), 1u);
    EXPECT_FLOAT_EQ(m_pass->corrections[0].objectMotionFactor, 2.0f);
    EXPECT_EQ(s_dispatchMotionVectors.back(), m_pass->output);
}

TEST_F(FfxMvCorrectionTest, TheFidelityFxCorrectionIsLeftUngated) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    auto desc = MakeDesc();
    Dispatch(m_context, desc);
    ASSERT_EQ(m_pass->corrections.size(), 1u);
    EXPECT_FALSE(m_pass->corrections[0].gateNonStatic);
}

TEST_F(FfxMvCorrectionTest, SequentialDualPassCorrectsWithoutTheEyeStride) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    auto desc = MakeDesc();
    Dispatch(m_context, desc);
    ASSERT_EQ(m_pass->corrections.size(), 1u);
    EXPECT_FLOAT_EQ(m_pass->corrections[0].objectMotionFactor, 1.0f);
}

TEST_F(FfxMvCorrectionTest, TheDispatchsRenderSizeReachesTheCorrectionAsTheRegionWithAZeroBase) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    auto desc = MakeDesc();
    desc.renderSize = {960, 540};
    Dispatch(m_context, desc);
    ASSERT_EQ(m_pass->corrections.size(), 1u);
    const mvreproj::RenderRegion& region = m_pass->corrections[0].region;
    EXPECT_EQ(region.width, 960u);
    EXPECT_EQ(region.height, 540u);
    EXPECT_EQ(region.mvBaseX, 0u);
    EXPECT_EQ(region.mvBaseY, 0u);
    EXPECT_EQ(region.depthBaseX, 0u);
    EXPECT_EQ(region.depthBaseY, 0u);
}

TEST_F(FfxMvCorrectionTest, TheDispatchsRenderSizeReachesTheSelfCheckAsTheRegionWithAZeroBase) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    m_ffx.ArmDiagnostics(4);
    auto desc = MakeDesc();
    desc.renderSize = {960, 540};
    Dispatch(m_context, desc);
    ASSERT_EQ(m_pass->selfChecks.size(), 1u);
    const mvreproj::RenderRegion& region = m_pass->selfChecks[0].region;
    EXPECT_EQ(region.width, 960u);
    EXPECT_EQ(region.height, 540u);
    EXPECT_EQ(region.mvBaseX, 0u);
    EXPECT_EQ(region.depthBaseY, 0u);
}

TEST_F(FfxMvCorrectionTest, AZeroRenderSizeLeavesTheRegionToTheFullTexture) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    m_ffx.ArmDiagnostics(4);
    auto desc = MakeDesc();
    desc.renderSize = {0, 0};
    Dispatch(m_context, desc);
    ASSERT_EQ(m_pass->corrections.size(), 1u);
    EXPECT_EQ(m_pass->corrections[0].region.width, 0u);
    EXPECT_EQ(m_pass->corrections[0].region.height, 0u);
    ASSERT_EQ(m_pass->selfChecks.size(), 1u);
    EXPECT_EQ(m_pass->selfChecks[0].region.width, 0u);
    EXPECT_EQ(m_pass->selfChecks[0].region.height, 0u);
}

TEST_F(FfxMvCorrectionTest, AlternateFrameRenderingSelfChecksTheCorrectedVectors) {
    SetUpSdpWithRecords(VRRenderingMode::AFR);
    m_ffx.SetMvFixEnabled(true);
    m_ffx.ArmDiagnostics(4);
    auto desc = MakeDesc();
    Dispatch(m_context, desc);
    ASSERT_EQ(m_pass->selfChecks.size(), 1u);
    EXPECT_NEAR(m_pass->selfChecks[0].toPrevious.c[0], 0.0f, 1e-5f);
}

TEST_F(FfxMvCorrectionTest, AlternateFrameRenderingWithoutRecordsKeepsTheEnginesVectorsWithoutDispatchingPass) {
    m_bridge.SetRenderingMode(VRRenderingMode::AFR);
    m_ffx.SetMvFixEnabled(true);
    auto desc = MakeDesc();
    Dispatch(m_context, desc);
    EXPECT_EQ(m_pass, nullptr);
    EXPECT_EQ(m_factoryCalls, 0);
    EXPECT_EQ(s_dispatchMotionVectors.back(), m_engineMv);
    EXPECT_EQ(s_dispatchMotionVectorStates.back(), 2u);
}

TEST_F(FfxMvCorrectionTest, MissingCameraRecordsKeepTheEnginesVectorsWithoutDispatchingPass) {
    m_bridge.SetRenderingMode(VRRenderingMode::SequentialDualPass);
    m_bridge.GetCameraRecords().Clear();
    m_ffx.SetMvFixEnabled(true);
    auto desc = MakeDesc();
    Dispatch(m_context, desc);
    EXPECT_EQ(m_pass, nullptr);
    EXPECT_EQ(m_factoryCalls, 0);
    EXPECT_EQ(s_dispatchMotionVectors.back(), m_engineMv);
    EXPECT_EQ(s_dispatchMotionVectorStates.back(), 2u);
}

TEST_F(FfxMvCorrectionTest, AZeroMotionVectorScalePassesTheEnginesVectorsThrough) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    auto desc = MakeDesc();
    desc.motionVectorScale = {0.0f, 0.0f};
    Dispatch(m_context, desc);
    EXPECT_EQ(m_pass, nullptr);
    EXPECT_EQ(m_factoryCalls, 0);
    EXPECT_EQ(s_dispatchMotionVectors.back(), m_engineMv);
}

TEST_F(FfxMvCorrectionTest, NoOpFramePollsPendingSelfChecksWithoutDispatchingPass) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    auto desc = MakeDesc();
    Dispatch(m_context, desc);
    ASSERT_NE(m_pass, nullptr);
    ASSERT_EQ(m_pass->recordCount, 1);
    ASSERT_EQ(m_pass->pollCount, 1);

    MvSelfCheckReport report;
    report.eye = 0;
    report.evalIndex = 7;
    m_pass->pendingReports.push_back(report);

    m_bridge.GetCameraRecords().Clear();
    Dispatch(m_context, desc);

    EXPECT_EQ(m_pass->recordCount, 1);
    EXPECT_EQ(m_pass->pollCount, 2);
    EXPECT_TRUE(m_pass->pendingReports.empty());
    EXPECT_EQ(s_dispatchMotionVectors.back(), m_engineMv);
    EXPECT_EQ(s_dispatchMotionVectorStates.back(), 2u);
}

TEST_F(FfxMvCorrectionTest, ConventionsThePassCannotHonourKeepTheEnginesVectorsAndSkipThePass) {
    ffxContext context = nullptr;
    auto createDesc = MakeUpscaleCreateDesc(kSupportedCreateFlags | FFX_UPSCALE_ENABLE_DISPLAY_RESOLUTION_MOTION_VECTORS);
    ASSERT_EQ(MockCreate(&context, &createDesc.header, nullptr), FFX_API_RETURN_OK);
    m_ffx.ArmDiagnostics(0);
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    auto desc = MakeDesc();
    Dispatch(context, desc);
    EXPECT_EQ(s_dispatchMotionVectors.back(), m_engineMv);
    EXPECT_EQ(m_factoryCalls, 0);
}

TEST_F(FfxMvCorrectionTest, InfiniteDepthContextsAreCorrectedAndTheRequestSaysSo) {
    ffxContext context = nullptr;
    auto createDesc = MakeUpscaleCreateDesc(kSupportedCreateFlags | FFX_UPSCALE_ENABLE_DEPTH_INFINITE);
    ASSERT_EQ(MockCreate(&context, &createDesc.header, nullptr), FFX_API_RETURN_OK);
    m_ffx.ArmDiagnostics(0);
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    auto desc = MakeDesc();
    desc.motionVectorScale = {-3004.0f, 1690.0f};
    desc.cameraNear = 0.2f;
    desc.cameraFar = std::numeric_limits<float>::max();
    Dispatch(context, desc);

    ASSERT_NE(m_pass, nullptr);
    ASSERT_EQ(m_pass->corrections.size(), 1u);
    const MvCorrectionRequest& r = m_pass->corrections[0];
    EXPECT_TRUE(r.current.infiniteDepth);
    EXPECT_FALSE(r.previousFrame.infiniteDepth);
    EXPECT_FLOAT_EQ(r.mvScaleX, -3004.0f);
    EXPECT_FLOAT_EQ(r.mvScaleY, 1690.0f);
    EXPECT_FLOAT_EQ(r.current.nearClip, 0.2f);
    EXPECT_EQ(s_dispatchMotionVectors.back(), m_pass->output);
}

TEST_F(FfxMvCorrectionTest, FiniteDepthContextsDoNotRequestInfiniteDepth) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    auto desc = MakeDesc();
    Dispatch(m_context, desc);
    ASSERT_NE(m_pass, nullptr);
    ASSERT_EQ(m_pass->corrections.size(), 1u);
    EXPECT_FALSE(m_pass->corrections[0].current.infiniteDepth);
}

TEST(MvProjectionLineTest, ShowsTheDispatchAndTheRecordSideBySideWithTheirDifference) {
    MvProjectionDiag d;
    d.source = "dispatch-desc";
    d.used = {0.2f, 0.0f, 0.8f};
    d.projOffsetX = 0.01f;
    d.projOffsetY = -0.02f;
    d.aspect = 1920.0f / 1080.0f;
    d.infinite = true;
    d.depthSource = "create-flags";
    d.hasComparison = true;
    d.dispatchRaw = {0.2f, std::numeric_limits<float>::max(), 0.8f};
    d.viewSpaceToMeters = 1.0f;
    d.record = {0.15f, 2000.0f, 1.0f};
    // tan(0.4) = 0.423, tan(0.5) = 0.546, 1920 / 1080 = 1.778, 0.15 - 0.2 = -0.05, 1.0 - 0.8 = 0.2
    EXPECT_EQ(FormatMvProjectionLine("FidelityFxInterceptor", "Dispatch", 0, 3, d),
              "FidelityFxInterceptor: [Diag] MvProjection Eye=0 Dispatch #3: used=dispatch-desc nearClip=0.200 "
              "farClip=0.000 fovY=0.800 tanHalfFovY=0.423 projOffset=(0.010, -0.020) aspect=1.778 "
              "depthModel=infinite depthSource=create-flags dispatch{nearClip=0.200 farClip=max fovY=0.800 "
              "viewSpaceToMeters=1.000} record{nearClip=0.150 farClip=2000.000 fovY=1.000 tanHalfFovY=0.546} "
              "recordMinusDispatch{nearClip=-0.050 fovY=0.200}");
}

TEST(MvProjectionLineTest, SaysSoWhenTheDispatchFieldsWereUnusable) {
    MvProjectionDiag d;
    d.source = "camera-record";
    d.used = {0.15f, 2000.0f, 1.0f};
    d.aspect = 2.0f;
    d.infinite = false;
    d.depthSource = "create-flags";
    d.hasComparison = true;
    d.dispatchRaw = {0.0f, 0.0f, 0.0f};
    d.viewSpaceToMeters = 0.0f;
    d.record = {0.15f, 2000.0f, 1.0f};
    const std::string line = FormatMvProjectionLine("FidelityFxInterceptor", "Dispatch", 1, 9, d);
    EXPECT_NE(line.find("used=camera-record nearClip=0.150 farClip=2000.000 fovY=1.000 tanHalfFovY=0.546 "
                        "projOffset=(0.000, 0.000) aspect=2.000 depthModel=finite depthSource=create-flags"),
              std::string::npos) << line;
    EXPECT_NE(line.find("dispatch{nearClip=0.000 farClip=0.000 fovY=0.000 viewSpaceToMeters=0.000}"), std::string::npos) << line;
    EXPECT_NE(line.find("recordMinusDispatch=n/a"), std::string::npos) << line;
}

class FfxMvProjectionDiagTest : public FfxMvCorrectionTest {
protected:
    std::filesystem::path m_logPath;
    void SetUp() override {
        FfxMvCorrectionTest::SetUp();
        m_logPath = std::filesystem::temp_directory_path() / "fs25vr_ffx_mvprojection_test.log";
        Logger::Instance().SetLogFile(m_logPath);
    }
    void TearDown() override {
        FfxMvCorrectionTest::TearDown();
        Logger::Instance().SetLogFile(Logger::DefaultLogPath());
        std::filesystem::remove(m_logPath);
    }
    std::string Log() {
        Logger::Instance().Flush();
        std::ifstream in(m_logPath, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
};

TEST_F(FfxMvProjectionDiagTest, TheRecoveryCountsOfAReadBackCheckAreLoggedNextToItsMvCheckLine) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    m_ffx.ArmDiagnostics(8);
    auto desc = MakeDesc();
    Dispatch(m_context, desc);
    ASSERT_NE(m_pass, nullptr);

    MvSelfCheckReport report;
    report.eye = 1;
    report.evalIndex = 7;
    report.stats.recovery.measured = true;
    report.stats.recovery.samples = 400;
    report.stats.recovery.hit = 300;
    report.stats.recovery.depthRejected = 60;
    report.stats.recovery.outOfSubrect = 20;
    report.stats.recovery.other = 20;
    m_pass->pendingReports.push_back(report);
    Dispatch(m_context, desc);

    const std::string log = Log();
    const size_t check = log.find("FidelityFxInterceptor: [Diag] MvCheck Eye=1 Dispatch #7");
    const size_t recovery = log.find("FidelityFxInterceptor: [Diag] MvCheck Recovery Eye=1 Dispatch #7 hit=300 (75.0%) "
                                     "depthRejected=60 (15.0%) outOfSubrect=20 (5.0%) other=20 (5.0%) of 400 measured samples");
    ASSERT_NE(check, std::string::npos) << log;
    ASSERT_NE(recovery, std::string::npos) << log;
    EXPECT_LT(check, recovery);
}

class FfxRecoveryDiagTest : public FfxMvProjectionDiagTest {
protected:
    void ReportSecondEye() {
        CameraRecordStore& cameras = m_bridge.GetCameraRecords();
        cameras.AdvanceFrame();
        ASSERT_TRUE(cameras.Report(FfxCamera(1, 10.064)));
    }
    void DispatchSubPass(uint32_t subPass) {
        m_bridge.SetSubPassIndex(subPass);
        auto desc = MakeDesc();
        Dispatch(m_context, desc);
    }
    void PrimeRecoveryCounts() {
        m_pass->reportEveryCheck = true;
        m_pass->recoveryWhenRecovering.measured = true;
        m_pass->recoveryWhenRecovering.samples = 800;
        m_pass->recoveryWhenRecovering.hit = 600;
        m_pass->recoveryWhenRecovering.depthRejected = 120;
        m_pass->recoveryWhenRecovering.outOfSubrect = 40;
        m_pass->recoveryWhenRecovering.other = 40;
        m_pass->recoveryWhenRecovering.detail.addedMean = 0.5;
        m_pass->recoveryWhenRecovering.detail.addedMax = 9.0;
        m_pass->recoveryWhenRecovering.detail.addedAbove = 60;
        m_pass->recoveryWhenRecovering.detail.errorBuckets[1] = 120;
        m_pass->recoveryWhenRecovering.detail.farther = 120;
        m_pass->recoveryWhenRecovering.detail.hitMedianDepth = 5.0;
        m_pass->recoveryWhenRecovering.detail.rejectedMedianDepth = 9.0;
        m_pass->engineMotionWhenChecking.measured = 700;
        m_pass->engineMotionWhenChecking.above = 70;
        m_pass->engineMotionWhenChecking.aboveFraction = 0.1;
        m_pass->engineMotionWhenChecking.aboveMean = 2.0;
    }
    size_t RecoveryLines() {
        const std::string log = Log();
        size_t n = 0;
        for (size_t at = log.find("MvCheck Recovery"); at != std::string::npos; at = log.find("MvCheck Recovery", at + 1)) ++n;
        return n;
    }
    size_t Occurrences(const std::string& what) {
        const std::string log = Log();
        size_t n = 0;
        for (size_t at = log.find(what); at != std::string::npos; at = log.find(what, at + 1)) ++n;
        return n;
    }
};

TEST_F(FfxRecoveryDiagTest, TheSecondSubPassLogsTheEngineMotionAndObjectMotionLinesAfterItsRecoveryLine) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    m_ffx.ArmDiagnostics(32);
    DispatchSubPass(0);
    ASSERT_NE(m_pass, nullptr);
    PrimeRecoveryCounts();
    ReportSecondEye();
    DispatchSubPass(1);
    DispatchSubPass(1);
    const std::string log = Log();
    const size_t recovery = log.find("MvCheck Recovery Eye=1 Dispatch #");
    const size_t engine = log.find("FidelityFxInterceptor: [Diag] MvCheck EngineMotion Eye=1 Dispatch #");
    const size_t object = log.find("FidelityFxInterceptor: [Diag] MvCheck ObjMotion Eye=1 Dispatch #");
    ASSERT_NE(recovery, std::string::npos) << log;
    ASSERT_NE(engine, std::string::npos) << log;
    ASSERT_NE(object, std::string::npos) << log;
    EXPECT_LT(recovery, engine);
    EXPECT_LT(engine, object);
    EXPECT_NE(log.find("offStatic=10.0% (70 of 700) mean=2.000 px"), std::string::npos) << log;
    EXPECT_NE(log.find("added: hits=600 mean=0.500 px max=9.000 px >0.5px=60 | rejected=120 2-5%=0 5-10%=120 10-50%=0 >50%=0 "
                       "noDepth=0 nearer=0 farther=120 | median depth hit=5.0 m rejected=9.0 m"),
              std::string::npos) << log;
}

TEST_F(FfxRecoveryDiagTest, TheFirstSubPassLogsTheEngineMotionLineButNoObjectMotionLine) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    m_ffx.ArmDiagnostics(32);
    DispatchSubPass(0);
    ASSERT_NE(m_pass, nullptr);
    PrimeRecoveryCounts();
    DispatchSubPass(0);
    DispatchSubPass(0);
    const std::string log = Log();
    EXPECT_NE(log.find("FidelityFxInterceptor: [Diag] MvCheck EngineMotion Eye=0 Dispatch #"), std::string::npos) << log;
    EXPECT_EQ(Occurrences("MvCheck ObjMotion"), 0u) << log;
}

TEST_F(FfxRecoveryDiagTest, AlternateFrameRenderingLogsTheEngineMotionLineButNoObjectMotionLine) {
    SetUpSdpWithRecords(VRRenderingMode::AFR);
    m_ffx.SetMvFixEnabled(true);
    m_ffx.ArmDiagnostics(32);
    m_bridge.SetFrameParity(0);
    auto desc = MakeDesc();
    Dispatch(m_context, desc);
    ASSERT_NE(m_pass, nullptr);
    PrimeRecoveryCounts();
    ReportSecondEye();
    m_bridge.SetFrameParity(1);
    Dispatch(m_context, desc);
    Dispatch(m_context, desc);
    const std::string log = Log();
    EXPECT_NE(log.find("FidelityFxInterceptor: [Diag] MvCheck EngineMotion Eye=1 Dispatch #"), std::string::npos) << log;
    EXPECT_EQ(Occurrences("MvCheck ObjMotion"), 0u) << log;
}

TEST_F(FfxRecoveryDiagTest, AnUnarmedSecondSubPassLogsNeitherLine) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    m_ffx.ArmDiagnostics(32);
    DispatchSubPass(0);
    ASSERT_NE(m_pass, nullptr);
    PrimeRecoveryCounts();
    m_ffx.ArmDiagnostics(0);
    ReportSecondEye();
    DispatchSubPass(1);
    DispatchSubPass(1);
    EXPECT_EQ(Occurrences("MvCheck EngineMotion"), 0u);
    EXPECT_EQ(Occurrences("MvCheck ObjMotion"), 0u);
}

TEST_F(FfxRecoveryDiagTest, TheSecondSubPassAsksForTheCheckAlongsideTheRecoveryAndLogsTheCounts) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    m_ffx.ArmDiagnostics(32);
    DispatchSubPass(0);
    ASSERT_NE(m_pass, nullptr);
    PrimeRecoveryCounts();
    ReportSecondEye();
    DispatchSubPass(1);

    ASSERT_NE(m_pass->lastInputs.selfCheck, nullptr);
    ASSERT_NE(m_pass->lastInputs.correction, nullptr);
    EXPECT_EQ(m_pass->corrections.back().objectMotion.mode, ObjectMotionMode::Recover);
    EXPECT_EQ(m_pass->selfChecks.back().eye, 1u);
    DispatchSubPass(1);
    const std::string log = Log();
    EXPECT_NE(log.find("FidelityFxInterceptor: [Diag] MvCheck Recovery Eye=1 Dispatch #"), std::string::npos) << log;
    EXPECT_NE(log.find("hit=600 (75.0%) depthRejected=120 (15.0%) outOfSubrect=40 (5.0%) other=40 (5.0%) of 800 measured samples"),
              std::string::npos) << log;
}

TEST_F(FfxRecoveryDiagTest, TheFirstSubPassLogsItsCheckWithoutRecoveryCounts) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    m_ffx.ArmDiagnostics(32);
    DispatchSubPass(0);
    ASSERT_NE(m_pass, nullptr);
    PrimeRecoveryCounts();
    DispatchSubPass(0);
    DispatchSubPass(0);

    EXPECT_EQ(m_pass->corrections.back().objectMotion.mode, ObjectMotionMode::Capture);
    const std::string log = Log();
    EXPECT_NE(log.find("MvCheck Eye=0 Dispatch #"), std::string::npos) << log;
    EXPECT_EQ(RecoveryLines(), 0u) << log;
}

TEST_F(FfxRecoveryDiagTest, AlternateFrameRenderingLogsItsChecksWithoutRecoveryCounts) {
    SetUpSdpWithRecords(VRRenderingMode::AFR);
    m_ffx.SetMvFixEnabled(true);
    m_ffx.ArmDiagnostics(32);
    m_bridge.SetFrameParity(0);
    auto desc = MakeDesc();
    Dispatch(m_context, desc);
    ASSERT_NE(m_pass, nullptr);
    PrimeRecoveryCounts();
    ReportSecondEye();
    m_bridge.SetFrameParity(1);
    Dispatch(m_context, desc);
    Dispatch(m_context, desc);

    EXPECT_EQ(m_pass->corrections.back().objectMotion.mode, ObjectMotionMode::Off);
    const std::string log = Log();
    EXPECT_NE(log.find("MvCheck Eye=1 Dispatch #"), std::string::npos) << log;
    EXPECT_EQ(RecoveryLines(), 0u) << log;
}

TEST_F(FfxMvProjectionDiagTest, AReadBackCheckWithoutRecoveryLogsNoRecoveryLine) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    m_ffx.ArmDiagnostics(8);
    auto desc = MakeDesc();
    Dispatch(m_context, desc);
    ASSERT_NE(m_pass, nullptr);

    MvSelfCheckReport report;
    report.eye = 0;
    report.evalIndex = 3;
    m_pass->pendingReports.push_back(report);
    Dispatch(m_context, desc);

    const std::string log = Log();
    EXPECT_NE(log.find("FidelityFxInterceptor: [Diag] MvCheck Eye=0 Dispatch #3"), std::string::npos) << log;
    EXPECT_EQ(log.find("MvCheck Recovery"), std::string::npos) << log;
}

TEST_F(FfxMvProjectionDiagTest, TheDispatchAndRecordProjectionsAreLoggedOncePerArming) {
    ffxContext context = nullptr;
    auto createDesc = MakeUpscaleCreateDesc(kSupportedCreateFlags | FFX_UPSCALE_ENABLE_DEPTH_INFINITE);
    ASSERT_EQ(MockCreate(&context, &createDesc.header, nullptr), FFX_API_RETURN_OK);
    m_ffx.ArmDiagnostics(0);
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    auto desc = MakeDesc();
    desc.cameraNear = 0.2f;
    desc.cameraFar = std::numeric_limits<float>::max();
    Dispatch(context, desc);
    EXPECT_EQ(Log().find("MvProjection"), std::string::npos) << "not armed";

    m_ffx.ArmDiagnostics(8);
    Dispatch(context, desc);
    Dispatch(context, desc);
    const std::string log = Log();
    const size_t first = log.find("[Diag] MvProjection");
    ASSERT_NE(first, std::string::npos) << log;
    EXPECT_EQ(log.find("[Diag] MvProjection", first + 1), std::string::npos) << "once per arming";
    EXPECT_NE(log.find("used=dispatch-desc nearClip=0.200"), std::string::npos) << log;
    EXPECT_NE(log.find("depthModel=infinite depthSource=create-flags"), std::string::npos) << log;
    EXPECT_NE(log.find("record{nearClip=0.150 farClip=2000.000 fovY=1.000"), std::string::npos) << log;
    EXPECT_NE(log.find("recordMinusDispatch{nearClip=-0.050 fovY=0.200}"), std::string::npos) << log;
}

TEST_F(FfxMvProjectionDiagTest, TheProjectionLineReportsTheRenderSizeAndTakesItsAspectFromIt) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    m_ffx.ArmDiagnostics(8);
    auto desc = MakeDesc();
    desc.renderSize = {960, 540};
    Dispatch(m_context, desc);
    const std::string log = Log();
    EXPECT_NE(log.find("aspect=1.778"), std::string::npos) << log;
    EXPECT_NE(log.find("subrect=960x540 mvBase=(0, 0) depthBase=(0, 0)"), std::string::npos) << log;
}

TEST_F(FfxMvProjectionDiagTest, TheProjectionLineReportsTheWholeTextureAndItsAspectForAZeroRenderSize) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    m_ffx.ArmDiagnostics(8);
    auto desc = MakeDesc();
    desc.renderSize = {0, 0};
    Dispatch(m_context, desc);
    const std::string log = Log();
    EXPECT_NE(log.find("aspect=1.778"), std::string::npos) << log;
    EXPECT_NE(log.find("subrect=1920x1080 mvBase=(0, 0) depthBase=(0, 0)"), std::string::npos) << log;
}

TEST_F(FfxMvProjectionDiagTest, TheProjectionLineReportsTheWholeTextureAndItsAspectForAnOversizedRenderSize) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    m_ffx.ArmDiagnostics(8);
    auto desc = MakeDesc();
    desc.renderSize = {5000, 3000};
    Dispatch(m_context, desc);
    const std::string log = Log();
    EXPECT_EQ(log.find("subrect=5000x3000"), std::string::npos) << log;
    EXPECT_NE(log.find("aspect=1.778"), std::string::npos) << log;
    EXPECT_NE(log.find("subrect=1920x1080 mvBase=(0, 0) depthBase=(0, 0)"), std::string::npos) << log;
}

TEST_F(FfxMvProjectionDiagTest, TheProjectionLineLeavesTheSubrectOutWhenThePassResolvedNoRegion) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    m_ffx.ArmDiagnostics(8);
    Dispatch(m_context, MakeDesc());
    ASSERT_NE(m_pass, nullptr);
    m_pass->fail = true;
    m_ffx.ArmDiagnostics(8);
    auto desc = MakeDesc();
    desc.renderSize = {960, 540};
    Dispatch(m_context, desc);
    const std::string log = Log();
    const size_t second = log.rfind("[Diag] MvProjection");
    ASSERT_NE(second, std::string::npos) << log;
    EXPECT_EQ(log.find("subrect=", second), std::string::npos) << log;
}

TEST_F(FfxMvCorrectionTest, DispatchWithoutCommandListOrInputsPassesThroughWithoutDisabling) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    auto noList = MakeDesc();
    noList.commandList = nullptr;
    Dispatch(m_context, noList);
    auto noDepth = MakeDesc();
    noDepth.depth.resource = nullptr;
    Dispatch(m_context, noDepth);
    EXPECT_EQ(s_dispatchMotionVectors[0], m_engineMv);
    EXPECT_EQ(s_dispatchMotionVectors[1], m_engineMv);
    EXPECT_FALSE(m_ffx.IsMvFixDisabledForSession());
}

TEST_F(FfxMvCorrectionTest, FailureDisablesThePassForTheSessionAndFsrKeepsTheEnginesVectors) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    auto desc = MakeDesc();
    Dispatch(m_context, desc);
    ASSERT_NE(m_pass, nullptr);
    m_pass->fail = true;

    Dispatch(m_context, desc);
    EXPECT_EQ(s_dispatchMotionVectors.back(), m_engineMv);
    EXPECT_EQ(desc.motionVectors.resource, m_engineMv);
    EXPECT_TRUE(m_ffx.IsMvFixDisabledForSession());
    EXPECT_EQ(m_ffx.GetMvFixDisableReason(), "unsupported motion vector format");

    int calls = m_pass->recordCount;
    Dispatch(m_context, desc);
    EXPECT_EQ(m_pass->recordCount, calls);
    EXPECT_EQ(s_dispatchMotionVectors.back(), m_engineMv);
}

TEST_F(FfxMvCorrectionTest, MissingPassFromTheFactoryDisablesThePass) {
    SetUpSdpWithRecords();
    m_ffx.SetMotionVectorPassFactory([](ID3D12GraphicsCommandList*) { return std::unique_ptr<IMotionVectorPass>(); });
    m_ffx.SetMvFixEnabled(true);
    auto desc = MakeDesc();
    Dispatch(m_context, desc);
    EXPECT_EQ(s_dispatchMotionVectors.back(), m_engineMv);
    EXPECT_TRUE(m_ffx.IsMvFixDisabledForSession());
}

TEST_F(FfxMvCorrectionTest, ACorrectionComposesWithADiscontinuityResetAndBothAreRestored) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    auto desc = MakeDesc();
    Dispatch(m_context, desc);
    m_ffx.TriggerDiscontinuityFlush();
    Dispatch(m_context, desc);
    EXPECT_TRUE(s_dispatchReset.back());
    EXPECT_EQ(s_dispatchMotionVectors.back(), m_pass->output);
    EXPECT_FALSE(desc.reset);
    EXPECT_EQ(desc.motionVectors.resource, m_engineMv);
}

TEST_F(FfxMvCorrectionTest, ArmedDiagnosticsAskForASelfCheckOfTheCorrectedVectors) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    m_ffx.ArmDiagnostics(4);
    auto desc = MakeDesc();
    Dispatch(m_context, desc);

    ASSERT_NE(m_pass, nullptr);
    ASSERT_EQ(m_pass->selfChecks.size(), 1u);
    const MvSelfCheckRequest& r = m_pass->selfChecks[0];
    EXPECT_EQ(r.eye, 0u);
    EXPECT_FLOAT_EQ(r.mvScaleX, 2.0f);
    EXPECT_NEAR(r.current.tanHalfFovY, std::tan(0.4f), 1e-6f);
    EXPECT_NEAR(r.previous.tanHalfFovY, std::tan(0.4f), 1e-6f);
    EXPECT_FLOAT_EQ(r.current.farClip, 3000.0f);
    EXPECT_NEAR(r.toPrevious.c[0], 0.0f, 1e-5f);
}

TEST_F(FfxMvCorrectionTest, NoSelfCheckWhileDiagnosticsAreNotArmed) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    auto desc = MakeDesc();
    Dispatch(m_context, desc);
    ASSERT_NE(m_pass, nullptr);
    EXPECT_TRUE(m_pass->selfChecks.empty());
}

TEST_F(FfxMvCorrectionTest, ChainedUpscaleDispatchDescriptorInPNextIsIntercepted) {
    SetUpSdpWithRecords();
    m_bridge.GetCameraRecords().AdvanceFrame();
    ASSERT_TRUE(m_bridge.GetCameraRecords().Report(FfxCamera(1, 10.064)));
    m_ffx.SetMvFixEnabled(true);
    m_bridge.SetSubPassIndex(1);
    m_ffx.TriggerDiscontinuityFlush();

    auto desc = MakeDesc();
    ffxApiHeader wrapper{kFrameGenerationDispatchType, &desc.header};
    ASSERT_EQ(MockDispatch(&m_context, &wrapper), FFX_API_RETURN_OK);

    ASSERT_EQ(s_dispatched.size(), 1u);
    EXPECT_EQ(s_dispatched[0], s_createdContexts[1]);
    ASSERT_NE(m_pass, nullptr);
    EXPECT_EQ(m_pass->recordCount, 1);
    EXPECT_TRUE(desc.reset == false);
    EXPECT_EQ(desc.motionVectors.resource, m_engineMv);
}

TEST_F(FfxMvCorrectionTest, SelfCheckUsesConsistentDispatchFovEvenWithoutCorrection) {
    m_bridge.SetRenderingMode(VRRenderingMode::SequentialDualPass);
    CameraRecordStore& cameras = m_bridge.GetCameraRecords();
    ASSERT_TRUE(cameras.Report(FfxCamera(1, 10.064)));
    cameras.AdvanceFrame();
    ASSERT_TRUE(cameras.Report(FfxCamera(0, 10.0)));
    m_bridge.SetSubPassIndex(0);

    m_ffx.SetMvFixEnabled(true);
    m_ffx.ArmDiagnostics(4);
    auto desc = MakeDesc();
    desc.cameraFovAngleVertical = 0.8f;
    Dispatch(m_context, desc);

    ASSERT_NE(m_pass, nullptr);
    EXPECT_TRUE(m_pass->corrections.empty());
    ASSERT_EQ(m_pass->selfChecks.size(), 1u);
    EXPECT_NEAR(m_pass->selfChecks[0].current.tanHalfFovY, std::tan(0.4f), 1e-6f);
    EXPECT_NEAR(m_pass->selfChecks[0].previous.tanHalfFovY, std::tan(0.4f), 1e-6f);
}

class FfxObjectMotionTest : public FfxMvCorrectionTest {
protected:
    void ReportSecondEye() {
        CameraRecordStore& cameras = m_bridge.GetCameraRecords();
        cameras.AdvanceFrame();
        ASSERT_TRUE(cameras.Report(FfxCamera(1, 10.064)));
    }
    void DispatchSubPass(uint32_t subPass) {
        m_bridge.SetSubPassIndex(subPass);
        auto desc = MakeDesc();
        Dispatch(m_context, desc);
    }
    void SetUpCapturedFirstSubPass() {
        SetUpSdpWithRecords();
        m_ffx.SetMvFixEnabled(true);
        DispatchSubPass(0);
    }
};

TEST_F(FfxObjectMotionTest, TheFirstSubPassAsksForTheCaptureStampedWithItsFrame) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    DispatchSubPass(0);

    ASSERT_EQ(m_pass->corrections.size(), 1u);
    EXPECT_EQ(m_pass->corrections[0].objectMotion.mode, ObjectMotionMode::Capture);
    EXPECT_EQ(m_pass->corrections[0].objectMotion.frame, 2u);
}

TEST_F(FfxObjectMotionTest, TheSecondSubPassAsksForTheRecoveryOfTheFrameTheFirstOneCaptured) {
    SetUpCapturedFirstSubPass();
    ReportSecondEye();
    DispatchSubPass(1);

    ASSERT_EQ(m_pass->corrections.size(), 2u);
    EXPECT_EQ(m_pass->corrections[1].objectMotion.mode, ObjectMotionMode::Recover);
    EXPECT_EQ(m_pass->corrections[1].objectMotion.frame, m_pass->corrections[0].objectMotion.frame);
    EXPECT_FALSE(m_pass->corrections[1].gateNonStatic);
}

TEST_F(FfxObjectMotionTest, TheCaptureAndTheRecoveryShareOnePassInstance) {
    SetUpCapturedFirstSubPass();
    ReportSecondEye();
    DispatchSubPass(1);
    EXPECT_EQ(m_factoryCalls, 1);
    EXPECT_EQ(m_pass->recordCount, 2);
}

TEST_F(FfxObjectMotionTest, AlternateFrameRenderingAsksForNeitherTheCaptureNorTheRecovery) {
    SetUpSdpWithRecords(VRRenderingMode::AFR);
    m_ffx.SetMvFixEnabled(true);
    m_bridge.SetFrameParity(0);
    auto desc = MakeDesc();
    Dispatch(m_context, desc);
    ReportSecondEye();
    m_bridge.SetFrameParity(1);
    Dispatch(m_context, desc);

    ASSERT_EQ(m_pass->corrections.size(), 2u);
    EXPECT_EQ(m_pass->corrections[0].objectMotion.mode, ObjectMotionMode::Off);
    EXPECT_EQ(m_pass->corrections[1].objectMotion.mode, ObjectMotionMode::Off);
}

TEST_F(FfxObjectMotionTest, AMissingEyeZeroRecordMeansNeitherACorrectionNorARecoveryRequest) {
    SetUpCapturedFirstSubPass();
    m_bridge.GetCameraRecords().AdvanceFrame();
    ReportSecondEye();
    DispatchSubPass(1);

    ASSERT_EQ(m_pass->corrections.size(), 1u);
}

TEST_F(FfxObjectMotionTest, ADiscontinuityFlushBetweenTheSubPassesDropsTheCacheAndTheRecoveryRequest) {
    SetUpCapturedFirstSubPass();
    m_ffx.TriggerDiscontinuityFlush();
    ReportSecondEye();
    const int before = m_pass->invalidateCount;
    DispatchSubPass(1);

    ASSERT_EQ(m_pass->corrections.size(), 2u);
    EXPECT_EQ(m_pass->corrections[1].objectMotion.mode, ObjectMotionMode::Off);
    EXPECT_GT(m_pass->invalidateCount, before);
}

TEST_F(FfxObjectMotionTest, AFlushBeforeTheFirstSubPassStillCapturesFreshData) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    m_ffx.TriggerDiscontinuityFlush();
    DispatchSubPass(0);

    ASSERT_EQ(m_pass->corrections.size(), 1u);
    EXPECT_EQ(m_pass->corrections[0].objectMotion.mode, ObjectMotionMode::Capture);
}

TEST_F(FfxObjectMotionTest, AMenuDropsTheCacheWithoutReachingThePass) {
    SetUpCapturedFirstSubPass();
    const int before = m_pass->invalidateCount;
    const int records = m_pass->recordCount;
    m_bridge.SetMenuVisible(true);
    DispatchSubPass(0);

    EXPECT_GT(m_pass->invalidateCount, before);
    EXPECT_EQ(m_pass->recordCount, records);
}

TEST_F(FfxObjectMotionTest, TwoDimensionalModeDropsTheCache) {
    SetUpCapturedFirstSubPass();
    const int before = m_pass->invalidateCount;
    m_bridge.Set2DViewActive(true);
    DispatchSubPass(0);

    EXPECT_GT(m_pass->invalidateCount, before);
}

TEST_F(FfxObjectMotionTest, AStereoPresentationModeSwitchDropsTheCache) {
    SetUpCapturedFirstSubPass();
    const int before = m_pass->invalidateCount;
    m_bridge.SetRenderingMode(VRRenderingMode::AFR);
    auto desc = MakeDesc();
    Dispatch(m_context, desc);

    EXPECT_GT(m_pass->invalidateCount, before);
}

TEST_F(FfxObjectMotionTest, TurningVrDlssObjMotionOffAsksForNeitherTheCaptureNorTheRecoveryAndKeepsTheCorrection) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    m_ffx.SetObjectMotionEnabled(false);
    DispatchSubPass(0);
    ReportSecondEye();
    DispatchSubPass(1);

    ASSERT_EQ(m_pass->corrections.size(), 2u);
    EXPECT_EQ(m_pass->corrections[0].objectMotion.mode, ObjectMotionMode::Off);
    EXPECT_EQ(m_pass->corrections[1].objectMotion.mode, ObjectMotionMode::Off);
    EXPECT_EQ(s_dispatchMotionVectors.back(), m_pass->output);
    EXPECT_FALSE(m_ffx.IsObjectMotionActive());

    m_ffx.SetObjectMotionEnabled(true);
    m_bridge.GetCameraRecords().AdvanceFrame();
    ASSERT_TRUE(m_bridge.GetCameraRecords().Report(FfxCamera(0, 10.1)));
    DispatchSubPass(0);
    EXPECT_EQ(m_pass->corrections.back().objectMotion.mode, ObjectMotionMode::Capture);
    EXPECT_TRUE(m_ffx.IsObjectMotionActive());
}

TEST_F(FfxObjectMotionTest, TheToggleOfOneUpscalerLeavesTheOthersRequestsAlone) {
    SetUpSdpWithRecords();
    m_ffx.SetMvFixEnabled(true);
    m_ngxShared->SetObjectMotionEnabled(false);
    DispatchSubPass(0);
    ASSERT_EQ(m_pass->corrections.size(), 1u);
    EXPECT_EQ(m_pass->corrections[0].objectMotion.mode, ObjectMotionMode::Capture);
    m_ngxShared->SetObjectMotionEnabled(true);
}

TEST_F(FfxObjectMotionTest, AFailedRecoveryOnlyTurnsTheRecoveryOffAndKeepsTheCorrection) {
    SetUpCapturedFirstSubPass();
    m_pass->objectMotionFailure = "object motion texture creation failed (0x8007000e)";
    ReportSecondEye();
    DispatchSubPass(1);
    EXPECT_TRUE(m_ffx.IsObjectMotionDisabled());
    EXPECT_FALSE(m_ffx.IsMvFixDisabledForSession());
    EXPECT_TRUE(m_ffx.IsMvFixEnabled());

    m_bridge.GetCameraRecords().AdvanceFrame();
    ASSERT_TRUE(m_bridge.GetCameraRecords().Report(FfxCamera(0, 10.1)));
    DispatchSubPass(0);
    ASSERT_EQ(m_pass->corrections.size(), 3u);
    EXPECT_EQ(m_pass->corrections[2].objectMotion.mode, ObjectMotionMode::Off);
    EXPECT_EQ(s_dispatchMotionVectors.back(), m_pass->output);
}

class FfxObjectMotionWithDlssTest : public FfxObjectMotionTest {
protected:
    FfxFakeMvPass* m_ngxPass = nullptr;
    NgxParameterImpl m_ngxParams;
    NVSDK_NGX_Handle* m_ngxHandle = nullptr;

    void SetUp() override {
        FfxObjectMotionTest::SetUp();
        m_ngxShared->SetVRBridge(&m_bridge);
        m_ngxShared->SetMotionVectorPassFactory([this](ID3D12GraphicsCommandList*) {
            auto pass = std::make_unique<FfxFakeMvPass>();
            m_ngxPass = pass.get();
            return std::unique_ptr<IMotionVectorPass>(std::move(pass));
        });
        m_ngxShared->SetMvFixEnabled(true);
        m_ngxParams.Set(NVSDK_NGX_Parameter_Width, 1920u);
        m_ngxParams.Set(NVSDK_NGX_Parameter_Height, 1080u);
        m_ngxParams.Set(NVSDK_NGX_Parameter_Depth, m_engineDepth);
        m_ngxParams.Set(NVSDK_NGX_Parameter_MotionVectors, m_engineMv);
        ASSERT_TRUE(m_ngxShared->AttachDirect(&DummyNgx::Create, &DummyNgx::Release, &DummyNgx::Eval));
        ASSERT_EQ(DummyNgx::Create(nullptr, NVSDK_NGX_Feature_SuperSampling, &m_ngxParams, &m_ngxHandle),
                  NVSDK_NGX_Result_Success);
    }
    void TearDown() override {
        DummyNgx::Release(m_ngxHandle);
        m_ngxShared->DetachAll();
        FfxObjectMotionTest::TearDown();
    }
    void EvaluateDlss(uint32_t subPass) {
        m_bridge.SetSubPassIndex(subPass);
        DummyNgx::Eval(m_cmdList, m_ngxHandle, &m_ngxParams, nullptr);
    }
};

TEST_F(FfxObjectMotionWithDlssTest, AnFsrRecoveryFailureLeavesTheDlssRecoveryUntouched) {
    SetUpCapturedFirstSubPass();
    EvaluateDlss(0);
    ASSERT_NE(m_ngxPass, nullptr);
    ASSERT_EQ(m_ngxPass->corrections.size(), 1u);
    EXPECT_EQ(m_ngxPass->corrections[0].objectMotion.mode, ObjectMotionMode::Capture);

    m_pass->objectMotionFailure = "ffx boom";
    ReportSecondEye();
    DispatchSubPass(1);
    ASSERT_TRUE(m_ffx.IsObjectMotionDisabled());
    EXPECT_FALSE(m_ngxShared->IsObjectMotionDisabled());
    EvaluateDlss(1);
    ASSERT_EQ(m_ngxPass->corrections.size(), 2u);
    EXPECT_EQ(m_ngxPass->corrections[1].objectMotion.mode, ObjectMotionMode::Recover);
}

TEST_F(FfxObjectMotionWithDlssTest, ADlssRecoveryFailureLeavesTheFsrRecoveryUntouched) {
    SetUpCapturedFirstSubPass();
    EvaluateDlss(0);
    ASSERT_NE(m_ngxPass, nullptr);

    m_ngxPass->objectMotionFailure = "ngx boom";
    ReportSecondEye();
    EvaluateDlss(1);
    ASSERT_TRUE(m_ngxShared->IsObjectMotionDisabled());
    EXPECT_FALSE(m_ffx.IsObjectMotionDisabled());
    DispatchSubPass(1);
    ASSERT_EQ(m_pass->corrections.size(), 2u);
    EXPECT_EQ(m_pass->corrections[1].objectMotion.mode, ObjectMotionMode::Recover);
}

TEST_F(FfxMvCorrectionTest, FsrMvFixStateIsDecoupledFromNgxFailureAndWorksWithoutNgx) {
    VRBridge ffxOnlyBridge(nullptr, nullptr);
    m_ffx.SetVRBridge(&ffxOnlyBridge);
    ffxOnlyBridge.SetRenderingMode(VRRenderingMode::SequentialDualPass);
    ASSERT_TRUE(ffxOnlyBridge.GetCameraRecords().Report(FfxCamera(0, 10.0)));
    ffxOnlyBridge.GetCameraRecords().AdvanceFrame();
    ASSERT_TRUE(ffxOnlyBridge.GetCameraRecords().Report(FfxCamera(1, 10.064)));
    ffxOnlyBridge.GetCameraRecords().AdvanceFrame();
    ASSERT_TRUE(ffxOnlyBridge.GetCameraRecords().Report(FfxCamera(0, 10.0)));
    ffxOnlyBridge.SetSubPassIndex(0);

    m_ffx.SetMvFixEnabled(true);
    auto desc = MakeDesc();
    Dispatch(m_context, desc);
    ASSERT_NE(m_pass, nullptr);
    EXPECT_EQ(m_pass->recordCount, 1);
    EXPECT_EQ(s_dispatchMotionVectors.back(), m_pass->output);

    m_ffx.SetVRBridge(&m_bridge);
    SetUpSdpWithRecords();
    m_ngxShared->SetMotionVectorPassFactory([](ID3D12GraphicsCommandList*) {
        return std::unique_ptr<IMotionVectorPass>();
    });
    m_ngxShared->SetMvFixEnabled(true);
    NgxParameterImpl ngxParams;
    ngxParams.Set(NVSDK_NGX_Parameter_Width, 1920u);
    ngxParams.Set(NVSDK_NGX_Parameter_Height, 1080u);
    ngxParams.Set(NVSDK_NGX_Parameter_Depth, m_engineDepth);
    ngxParams.Set(NVSDK_NGX_Parameter_MotionVectors, m_engineMv);
    m_ngxShared->SetVRBridge(&m_bridge);

    ASSERT_TRUE(m_ngxShared->AttachDirect(&DummyNgx::Create, &DummyNgx::Release, &DummyNgx::Eval));
    auto pfnCreate = &DummyNgx::Create;
    auto pfnRelease = &DummyNgx::Release;
    auto pfnEval = &DummyNgx::Eval;
    NVSDK_NGX_Handle* ngxHandle = nullptr;
    ASSERT_EQ(pfnCreate(nullptr, NVSDK_NGX_Feature_SuperSampling, &ngxParams, &ngxHandle),
              NVSDK_NGX_Result_Success);
    pfnEval(m_cmdList, ngxHandle, &ngxParams, nullptr);
    ASSERT_TRUE(m_ngxShared->IsMvFixDisabledForSession());
    ASSERT_FALSE(m_ngxShared->IsMvFixEnabled());

    EXPECT_TRUE(m_ffx.IsMvFixEnabled());
    EXPECT_FALSE(m_ffx.IsMvFixDisabledForSession());
    Dispatch(m_context, desc);
    EXPECT_EQ(s_dispatchMotionVectors.back(), m_pass->output);

    pfnRelease(ngxHandle);
    m_ngxShared->DetachAll();
}

TEST_F(FidelityFxInterceptorTest, MatchesTheFidelityFxLoaderByFileName) {
    EXPECT_TRUE(FidelityFxInterceptor::MatchesLoaderName(L"amd_fidelityfx_loader_dx12.dll"));
    EXPECT_TRUE(FidelityFxInterceptor::MatchesLoaderName(L"C:\\Games\\FS25\\x64\\AMD_FidelityFX_Loader_DX12.DLL"));
    EXPECT_TRUE(FidelityFxInterceptor::MatchesLoaderName("x64/amd_fidelityfx_loader_dx12.dll"));
    EXPECT_TRUE(FidelityFxInterceptor::MatchesLoaderName("\xE4/amd_fidelityfx_loader_dx12.dll"));
    EXPECT_TRUE(FidelityFxInterceptor::MatchesLoaderName("\xFF\\AMD_FidelityFX_Loader_DX12.DLL"));
    EXPECT_FALSE(FidelityFxInterceptor::MatchesLoaderName("\xE4/other_loader.dll"));
    EXPECT_FALSE(FidelityFxInterceptor::MatchesLoaderName(L"amd_fidelityfx_upscaler_dx12.dll"));
    EXPECT_FALSE(FidelityFxInterceptor::MatchesLoaderName(L"amd_fidelityfx_dx12.dll"));
    EXPECT_FALSE(FidelityFxInterceptor::MatchesLoaderName("nvngx.dll"));
    EXPECT_FALSE(FidelityFxInterceptor::MatchesLoaderName(static_cast<LPCWSTR>(nullptr)));
}

TEST_F(FidelityFxInterceptorTest, AttachDirectRejectsMissingEntryPoints) {
    EXPECT_FALSE(m_ffx.AttachDirect(nullptr, &MockDestroy));
    EXPECT_FALSE(m_ffx.IsAttached());
}

TEST_F(FidelityFxInterceptorTest, ConcurrentDestroyWaitsForInFlightDispatch) {
    AttachAll();
    ffxContext context = CreateUpscaler();
    ASSERT_NE(context, nullptr);

    std::promise<void> dispatchEntered;
    std::promise<void> allowDispatchExit;
    auto dispatchEnteredFuture = dispatchEntered.get_future();
    auto allowDispatchExitFuture = allowDispatchExit.get_future().share();
    s_onDispatch = [&]() {
        dispatchEntered.set_value();
        allowDispatchExitFuture.wait();
    };

    ffxContext dispatchContext = context;
    auto desc = MakeUpscaleDispatchDesc();
    std::thread dispatchThread([&]() {
        MockDispatch(&dispatchContext, &desc.header);
    });

    dispatchEnteredFuture.wait();

    ffxContext destroyContext = context;
    std::atomic<bool> destroyFinished{false};
    std::thread destroyThread([&]() {
        EXPECT_EQ(MockDestroy(&destroyContext, nullptr), FFX_API_RETURN_OK);
        destroyFinished.store(true);
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    EXPECT_FALSE(s_destroyedDuringInFlightDispatch.load());
    EXPECT_FALSE(destroyFinished.load());

    allowDispatchExit.set_value();
    dispatchThread.join();
    destroyThread.join();

    EXPECT_FALSE(s_destroyedDuringInFlightDispatch.load());
    EXPECT_EQ(s_destroyed.size(), 2u);
    EXPECT_EQ(destroyContext, nullptr);
    EXPECT_EQ(m_ffx.GetActiveVirtualContextCount(), 0u);
}

}
}
