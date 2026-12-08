#include "cab_joystick_test_support.h"
#include <cmath>
#include <string>

namespace {

using namespace cab_joystick_test;

constexpr const char* kVirtualHandStubs = R"luau(
    function _G.handPosition(which)
        local node = StubModel.hands()[which]
        if node == nil then return nil end
        return StubScene.worldPosition(node)
    end
    function _G.handIsShown(which)
        local node = StubModel.hands()[which]
        return node ~= nil and StubModel.isShown(node)
    end
    function _G.fingerCurl(which, finger)
        local hand = StubModel.hands()[which]
        local curls = {}
        for segment = 1, 3 do curls[segment] = StubModel.curl(hand, finger .. segment) end
        return curls
    end
)luau";

void StartMod(lua_State* L, fs25vr::VRBridge& bridge, const std::string& scene = LoaderCab()) {
    StartOptions options;
    options.modelLoading = true;
    options.extraStubs = kVirtualHandStubs;
    ASSERT_NO_FATAL_FAILURE(StartCabControlsMod(L, bridge, scene, options));
}

Point HandDrawnAt(lua_State* L, const char* which) {
    const std::string name = std::string("'") + which + "'";
    return { Number(L, "select(1, handPosition(" + name + "))"), Number(L, "select(2, handPosition(" + name + "))"),
             Number(L, "select(3, handPosition(" + name + "))") };
}

double Distance(const Point& a, const Point& b) {
    return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
}

double StickTiltDegrees(lua_State* L, const std::string& node) {
    return Number(L, "select(1, StubCyl.tilt(" + node + "))") * 180.0 / kPi;
}

}

TEST_F(CompanionModTest, AHoldingVirtualHandIsDrawnOnTheJoystickAndTiltsWithTheNodeNotWithTheRealHand) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    ASSERT_TRUE(Holds(L, kRight));
    EXPECT_LT(Distance(HandDrawnAt(L, "right"), SwungAboutX(L, "armStick", 0.0)), 1e-3)
        << "the Virtual Hand is on the handle where it grabbed";

    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 18.0));
    CAB_FRAMES(1);
    const double lagging = StickTiltDegrees(L, "armStick");
    ASSERT_GT(std::abs(lagging), 0.5) << "the joystick has begun to tilt";
    ASSERT_LT(std::abs(lagging), 15.0) << "but has not caught up with the real hand yet";
    EXPECT_LT(Distance(HandDrawnAt(L, "right"), SwungAboutX(L, "armStick", lagging)), 1e-3)
        << "the Virtual Hand is drawn with the node's actual rotation";
    EXPECT_GT(Distance(HandDrawnAt(L, "right"), SwungAboutX(L, "armStick", 18.0)), 0.01)
        << "so the lag shows as the hand staying on the joystick";

    CAB_FRAMES(40);
    const double settled = StickTiltDegrees(L, "armStick");
    EXPECT_LT(Distance(HandDrawnAt(L, "right"), SwungAboutX(L, "armStick", settled)), 1e-3)
        << "and the hand turned with the joystick to where it came to rest";
}

TEST_F(CompanionModTest, AHoldingHandClosesItsFingersAroundTheHandleWhateverTheRealGripIsAndTheIndexFingerFollowsTheTrigger) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_BRING_HAND(kLeft, (Point{ 0.9, 1.3, 0.1 }));
    headset.SetHandInputs(kLeft, Grip(1.0f));
    CAB_FRAMES(1);
    ASSERT_FALSE(Holds(L, kLeft));
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        _G.fullGrip = { fingerCurl('left', 'middle'), fingerCurl('left', 'ring'), fingerCurl('left', 'little') }
    )luau", "=gripReference"), 0);
    ASSERT_GT(Number(L, "fullGrip[1][1]"), 0.3) << "a squeezed empty hand curls its fingers";

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    ASSERT_TRUE(Holds(L, kRight));
    headset.SetHandInputs(kRight, Grip(0.5f));
    CAB_FRAMES(2);
    ASSERT_TRUE(Holds(L, kRight)) << "half a grip keeps the hold";
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local names = { 'middle', 'ring', 'little' }
        for index, finger in ipairs(names) do
            local curl = fingerCurl('right', finger)
            for segment = 1, 3 do
                assert(math.abs(curl[segment] - fullGrip[index][segment]) < 1e-3,
                    finger .. segment .. " is closed around the handle: " .. curl[segment] .. " against " .. fullGrip[index][segment])
            end
        end
        assert(fingerCurl('right', 'index')[1] < 0.05, "the index finger is open with the trigger released")
    )luau", "=heldCurl"), 0);

    fs25vr::FakeOpenXrControllers::Inputs inputs;
    inputs.grip = 0.5f;
    inputs.trigger = 1.0f;
    headset.SetHandInputs(kRight, inputs);
    CAB_FRAMES(2);
    EXPECT_GT(Number(L, "fingerCurl('right', 'index')[1]"), 0.3) << "the index finger follows the trigger";
}

TEST_F(CompanionModTest, AHandHeldStillOnTheJoystickStaysShownLongerThanTheInUseTimeoutAndIsDrawnAtTheGripPoseAgainOnceLetGo) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    ASSERT_EQ(EvalLua(L, "tostring(handIsShown('right'))"), "true");
    AdvanceGameTime(5000);
    CAB_FRAMES(3);
    EXPECT_EQ(EvalLua(L, "tostring(handIsShown('right'))"), "true") << "a hand that holds a joystick is not put away";
    EXPECT_TRUE(Holds(L, kRight));

    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 30.0));
    CAB_FRAMES(40);
    const double settled = StickTiltDegrees(L, "armStick");
    ASSERT_GT(std::abs(settled - 30.0), 1.0) << "the joystick is not where the real hand is";
    EXPECT_GT(Distance(HandDrawnAt(L, "right"), SwungAboutX(L, "armStick", 30.0)), 0.001);

    CAB_LET_GO(kRight);
    EXPECT_LT(Distance(HandDrawnAt(L, "right"), SwungAboutX(L, "armStick", 30.0)), 1e-3)
        << "the Virtual Hand is where the real hand is again";

    AdvanceGameTime(5000);
    CAB_FRAMES(3);
    EXPECT_EQ(EvalLua(L, "tostring(handIsShown('right'))"), "false") << "once it has let go it is a hand at rest like any other";
}
