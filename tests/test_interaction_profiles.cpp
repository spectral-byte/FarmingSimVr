#include <gtest/gtest.h>
#include "core/logger.h"
#include "fake_openxr_runtime.h"
#include "luau/vr_bridge.h"
#include <array>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

namespace fs25vr {
namespace {

const std::string kTouch = "/interaction_profiles/oculus/touch_controller";
const std::string kIndex = "/interaction_profiles/valve/index_controller";
const std::string kVive = "/interaction_profiles/htc/vive_controller";

using Profiles = std::array<std::string, 2>;

class ProfileLogCapture {
public:
    explicit ProfileLogCapture(const char* fileName) : m_path(std::filesystem::temp_directory_path() / fileName) {
        Logger::Instance().SetLogFile(m_path);
    }
    ~ProfileLogCapture() {
        Logger::Instance().SetLogFile(Logger::DefaultLogPath());
        std::filesystem::remove(m_path);
    }
    size_t Count(const std::string& needle) const {
        Logger::Instance().Flush();
        std::ifstream file(m_path);
        const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        size_t count = 0;
        for (size_t at = text.find(needle); at != std::string::npos; at = text.find(needle, at + needle.size())) {
            ++count;
        }
        return count;
    }
private:
    std::filesystem::path m_path;
};

void RuntimeRebinds(FakeTrackedHeadset& headset, int hand, const std::string& profile) {
    headset.runtime->controllers.BindProfile(hand, profile);
    headset.runtime->events.PushInteractionProfileChanged();
    headset.manager->PollEvents();
}

}

TEST(InteractionProfilesTest, TheProfilesBoundAtTheFirstSyncAreRead) {
    FakeTrackedHeadset headset;
    auto& controllers = headset.runtime->controllers;
    ASSERT_EQ(controllers.syncCalls, 0u);

    controllers.BindProfile(0, kTouch);
    controllers.BindProfile(1, kIndex);
    headset.NextFrame();

    EXPECT_EQ(headset.manager->GetInteractionProfiles(), (Profiles{ kTouch, kIndex }));
}

TEST(InteractionProfilesTest, NothingIsReadBeforeTheFirstSync) {
    FakeTrackedHeadset headset;
    headset.runtime->controllers.BindProfile(0, kTouch);

    EXPECT_EQ(headset.manager->GetInteractionProfiles(), (Profiles{ "", "" }));
    EXPECT_EQ(headset.runtime->controllers.currentProfileQueries, 0u);
}

TEST(InteractionProfilesTest, AHandWithNoBoundProfileReadsEmpty) {
    FakeTrackedHeadset headset;
    headset.runtime->controllers.BindProfile(1, kVive);
    headset.NextFrame();

    EXPECT_EQ(headset.manager->GetInteractionProfiles(), (Profiles{ "", kVive }));
}

TEST(InteractionProfilesTest, AChangedBindingIsSeenOnlyWhenTheRuntimeReportsTheChange) {
    FakeTrackedHeadset headset;
    auto& controllers = headset.runtime->controllers;
    controllers.BindProfile(0, kTouch);
    controllers.BindProfile(1, kTouch);
    headset.NextFrame();
    ASSERT_EQ(headset.manager->GetInteractionProfiles(), (Profiles{ kTouch, kTouch }));

    controllers.BindProfile(0, kIndex);
    for (int i = 0; i < 3; ++i) headset.NextFrame();
    EXPECT_EQ(headset.manager->GetInteractionProfiles(), (Profiles{ kTouch, kTouch }));

    headset.runtime->events.PushInteractionProfileChanged();
    headset.manager->PollEvents();
    EXPECT_EQ(headset.manager->GetInteractionProfiles(), (Profiles{ kIndex, kTouch }));
}

TEST(InteractionProfilesTest, AProfileThatGoesAwayReadsEmpty) {
    FakeTrackedHeadset headset;
    headset.runtime->controllers.BindProfile(0, kTouch);
    headset.runtime->controllers.BindProfile(1, kTouch);
    headset.NextFrame();

    RuntimeRebinds(headset, 1, "");

    EXPECT_EQ(headset.manager->GetInteractionProfiles(), (Profiles{ kTouch, "" }));
}

TEST(InteractionProfilesTest, EachChangeIsLoggedOnceAndNotEveryFrame) {
    ProfileLogCapture capture("fs25vr_interaction_profile_log_test.log");
    const std::string leftChange = "Interaction profile of /user/hand/left is now";
    const std::string rightChange = "Interaction profile of /user/hand/right is now";

    FakeTrackedHeadset headset;
    headset.runtime->controllers.BindProfile(0, kTouch);
    headset.NextFrame();
    for (int i = 0; i < 20; ++i) headset.NextFrame();
    EXPECT_EQ(capture.Count(leftChange + " " + kTouch), 1u);
    EXPECT_EQ(capture.Count(rightChange), 0u) << "a hand that stays unbound is not a change";

    RuntimeRebinds(headset, 0, kIndex);
    RuntimeRebinds(headset, 0, kIndex);
    for (int i = 0; i < 20; ++i) headset.NextFrame();
    EXPECT_EQ(capture.Count(leftChange + " " + kIndex), 1u);
    EXPECT_EQ(capture.Count(leftChange), 2u);

    RuntimeRebinds(headset, 0, "");
    EXPECT_EQ(capture.Count(leftChange + " unbound"), 1u);
}

TEST(InteractionProfilesTest, AFailedQueryReadsUnboundAndLeavesTheSessionAndHandsWorking) {
    FakeTrackedHeadset headset;
    auto& controllers = headset.runtime->controllers;
    controllers.BindProfile(1, kIndex);
    controllers.currentProfileResult = XR_ERROR_RUNTIME_FAILURE;
    HeadPose pose;
    pose.position = Vector3(0.3f, 1.2f, -0.4f);
    pose.isValid = true;
    headset.SetHandPose(1, pose);

    headset.NextFrame();
    headset.runtime->events.PushInteractionProfileChanged();
    headset.manager->PollEvents();

    EXPECT_EQ(headset.manager->GetInteractionProfiles(), (Profiles{ "", "" }));
    EXPECT_TRUE(headset.manager->IsSessionRunning());
    EXPECT_TRUE(headset.manager->HasMotionControllerActions());
    EXPECT_TRUE(headset.manager->GetHandState(1).tracked);

    controllers.currentProfileResult = XR_SUCCESS;
    headset.runtime->events.PushInteractionProfileChanged();
    headset.manager->PollEvents();
    EXPECT_EQ(headset.manager->GetInteractionProfiles(), (Profiles{ "", kIndex }));
}

TEST(InteractionProfilesTest, AFailedPathLookupReadsUnbound) {
    FakeTrackedHeadset headset;
    headset.runtime->controllers.BindProfile(0, kTouch);
    headset.runtime->controllers.pathToStringResult = XR_ERROR_RUNTIME_FAILURE;

    headset.NextFrame();

    EXPECT_EQ(headset.manager->GetInteractionProfiles(), (Profiles{ "", "" }));
    EXPECT_TRUE(headset.manager->IsSessionRunning());
}

TEST(InteractionProfilesTest, TheChangeEventWithARefusedActionSetIsHarmless) {
    FakeTrackedHeadsetOptions options;
    options.refuseActionSet = true;
    FakeTrackedHeadset headset(options);
    headset.runtime->controllers.BindProfile(0, kTouch);

    headset.runtime->events.PushInteractionProfileChanged();
    headset.manager->PollEvents();
    headset.NextFrame();

    EXPECT_FALSE(headset.manager->HasMotionControllerActions());
    EXPECT_EQ(headset.manager->GetInteractionProfiles(), (Profiles{ "", "" }));
    EXPECT_EQ(headset.runtime->controllers.currentProfileQueries, 0u);
    EXPECT_TRUE(headset.manager->IsSessionRunning());
}

TEST(InteractionProfilesTest, ADispatchWithoutTheQueryReadsUnbound) {
    class NoProfileRuntime : public FakeOpenXrRuntime {
    public:
        XrResult GetCurrentInteractionProfile(XrSession, XrPath, XrInteractionProfileState*) override {
            return XR_ERROR_FUNCTION_UNSUPPORTED;
        }
    };
    auto runtime = std::make_shared<NoProfileRuntime>();
    auto manager = std::make_shared<OpenXrManager>(runtime);
    ASSERT_TRUE(manager->Initialize());
    ASSERT_TRUE(manager->CreateSession());
    ASSERT_TRUE(manager->CreateTrackingSpaces());
    manager->PollEvents();
    runtime->controllers.BindProfile(0, kTouch);

    ASSERT_TRUE(manager->BeginFrame());
    manager->GetHandState(0);
    ASSERT_TRUE(manager->EndFrame());

    EXPECT_EQ(manager->GetInteractionProfiles(), (Profiles{ "", "" }));
    manager->Shutdown();
}

namespace {

bool g_destructorRan = false;
void MarkDestroyed(void*) { g_destructorRan = true; }

class InteractionProfilesBridgeTest : public ::testing::Test {
protected:
    lua_State* L = nullptr;
    FakeTrackedHeadset headset;
    std::unique_ptr<VRBridge> bridge;

    void SetUp() override {
        g_destructorRan = false;
        L = luaL_newstate();
        luaL_openlibs(L);
        bridge = std::make_unique<VRBridge>(headset.manager, nullptr);
        ASSERT_TRUE(bridge->Inject(L));
    }

    void TearDown() override {
        if (L) lua_close(L);
    }

    void PushFunction() {
        lua_getglobal(L, "VRBridge");
        lua_getfield(L, -1, "getInteractionProfiles");
        lua_remove(L, -2);
        ASSERT_EQ(lua_type(L, -1), LUA_TFUNCTION);
    }

    std::string Field(const char* name) {
        lua_getfield(L, -1, name);
        const char* text = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "<not a string>";
        std::string value = text;
        lua_pop(L, 1);
        return value;
    }

    Profiles CallAndRead() {
        PushFunction();
        EXPECT_EQ(lua_pcall(L, 0, 1, 0), LUA_OK);
        EXPECT_EQ(lua_type(L, -1), LUA_TTABLE);
        Profiles profiles{ Field("left"), Field("right") };
        lua_settop(L, 0);
        return profiles;
    }
};

}

TEST_F(InteractionProfilesBridgeTest, GetInteractionProfilesReturnsTheBoundProfilePathOfEachHand) {
    headset.runtime->controllers.BindProfile(0, kTouch);
    headset.runtime->controllers.BindProfile(1, kIndex);
    headset.NextFrame();

    EXPECT_EQ(CallAndRead(), (Profiles{ kTouch, kIndex }));
}

TEST_F(InteractionProfilesBridgeTest, AnUnboundHandReadsAsAnEmptyString) {
    headset.NextFrame();

    EXPECT_EQ(CallAndRead(), (Profiles{ "", "" }));
}

TEST_F(InteractionProfilesBridgeTest, AChangeTheRuntimeReportsShowsInTheNextCall) {
    headset.runtime->controllers.BindProfile(0, kTouch);
    headset.NextFrame();
    ASSERT_EQ(CallAndRead()[0], kTouch);

    RuntimeRebinds(headset, 0, kVive);

    EXPECT_EQ(CallAndRead()[0], kVive);
}

TEST_F(InteractionProfilesBridgeTest, WithoutARuntimeBothHandsReadAsAnEmptyString) {
    lua_State* bare = luaL_newstate();
    luaL_openlibs(bare);
    VRBridge noRuntime(nullptr, nullptr);
    ASSERT_TRUE(noRuntime.Inject(bare));
    lua_getglobal(bare, "VRBridge");
    lua_getfield(bare, -1, "getInteractionProfiles");
    ASSERT_EQ(lua_pcall(bare, 0, 1, 0), LUA_OK);
    ASSERT_EQ(lua_type(bare, -1), LUA_TTABLE);
    lua_getfield(bare, -1, "left");
    EXPECT_STREQ(lua_tostring(bare, -1), "");
    lua_getfield(bare, -2, "right");
    EXPECT_STREQ(lua_tostring(bare, -1), "");
    lua_close(bare);
}

TEST_F(InteractionProfilesBridgeTest, GetInteractionProfilesIsMarkedOccasional) {
    bool found = false;
    for (const VRBridge::LuaFunctionEntry& entry : VRBridge::kFunctionTable) {
        if (std::string(entry.name) != "getInteractionProfiles") continue;
        found = true;
        EXPECT_EQ(entry.kind, VRBridge::CallKind::Occasional);
    }
    EXPECT_TRUE(found);
}

TEST_F(InteractionProfilesBridgeTest, ACallWhileACollectionIsDueRunsNoCollectionAndLeavesTheCollectorAsItWas) {
    headset.runtime->controllers.BindProfile(0, kTouch);
    headset.NextFrame();

    for (bool collectorRunning : {true, false}) {
        SCOPED_TRACE(collectorRunning ? "running collector" : "stopped collector");
        lua_gc(L, LUA_GCCOLLECT, 0);
        lua_gc(L, LUA_GCSTOP, 0);
        lua_checkstack(L, 64);
        lua_gc(L, LUA_GCSETSTEPMUL, 1000000);
        PushFunction();
        lua_newuserdatadtor(L, 16, &MarkDestroyed);
        lua_pop(L, 1);
        g_destructorRan = false;
        if (collectorRunning) lua_gc(L, LUA_GCRESTART, 0);

        ASSERT_EQ(lua_pcall(L, 0, 1, 0), LUA_OK);
        EXPECT_EQ(Field("left"), kTouch);

        EXPECT_EQ(lua_gc(L, LUA_GCISRUNNING, 0) != 0, collectorRunning);
        EXPECT_FALSE(g_destructorRan) << "a collection ran during the call";
        lua_settop(L, 0);
        if (collectorRunning) {
            for (int i = 0; i < 200 && !g_destructorRan; ++i) {
                lua_createtable(L, 0, 4);
                lua_pop(L, 1);
            }
            EXPECT_TRUE(g_destructorRan) << "the game's next allocations collect what was due";
        }
    }
}

TEST(InteractionProfilesTest, ShutdownClearsTheProfiles) {
    FakeTrackedHeadset headset;
    headset.runtime->controllers.BindProfile(0, kTouch);
    headset.NextFrame();
    ASSERT_EQ(headset.manager->GetInteractionProfiles()[0], kTouch);

    headset.manager->Shutdown();
    EXPECT_EQ(headset.manager->GetInteractionProfiles(), (Profiles{ "", "" }));
}

}
