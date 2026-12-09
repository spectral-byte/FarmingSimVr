#include "object_grab_test_support.h"
#include <string>

namespace {

using namespace hand_tools_test;
using namespace object_grab_test;

constexpr float kHandX = 0.4f, kHandY = -0.2f, kHandZ = -0.3f;
constexpr const char* kBaleAhead = "_G.bale = StubHandTool.looseObject(-0.4, -0.2, 1.5, 0.05, { name = 'bale' })";

namespace diagnostics {

constexpr double kFrameSeconds = 16.667 / 1000.0;

constexpr const char* kMassOfNode =
    "function HandToolHands.calculateItemMass(node) local o = StubHandTool.looseObjects[node]; return o and o.mass or nil end";

class VirtualGamepadObjectGrabDiagnosticsTest : public VirtualGamepadObjectGrabTest {
protected:
    void StartWithMass() {
        ASSERT_NO_FATAL_FAILURE(Start());
        ASSERT_EQ(RunLuauChunk(L, kMassOfNode, "=massOfNode"), 0);
    }

    void Aim() {
        ASSERT_EQ(RunLuauChunk(L, kBaleAhead, "=bale"), 0);
        POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    }

    void Carry() {
        ASSERT_NO_FATAL_FAILURE(Aim());
        Squeeze(kRight, 1.0f);
        FRAMES(3);
        ASSERT_EQ(PickUps(), 1) << "the grab";
    }

    std::string Logged() const {
        std::string all;
        for (const auto& line : s_capturedLogs) all += line + "\n";
        return all;
    }
    std::string Run(std::string* answer = nullptr) {
        s_capturedLogs.clear();
        const std::string reply = EvalLua(L, "runCommand('vrObjectGrabDiagnostics')");
        if (answer != nullptr) *answer = reply;
        return Logged();
    }
    static bool Has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

    void Move(double speed, float dx, float dy, float dz, int frames, bool letGo = false) {
        const float step = static_cast<float>(speed * kFrameSeconds);
        for (int i = 0; i < frames; ++i) {
            x += dx * step; y += dy * step; z += dz * step;
            headset.SetHandPointing(kRight, HandAt(x, y, z));
            if (letGo && i == frames - 1) Squeeze(kRight, 0.0f);
            FRAMES(1);
        }
    }
    double Constant(const char* name) { return Number(L, std::string("VRCompanion.") + name); }
    float x = kHandX, y = kHandY, z = kHandZ;
};

TEST_F(VirtualGamepadObjectGrabDiagnosticsTest, IdleItSaysObjectGrabIsOnNothingAimsAndReadsTheGamesLimits) {
    ASSERT_NO_FATAL_FAILURE(StartWithMass());
    FRAMES(3);
    std::string answer;
    const std::string log = Run(&answer);

    EXPECT_TRUE(Has(log, "[FS25_VR] Object Grab: off (there is no Pointer Hand")) << "the setting is on; nothing points yet: " << log;
    EXPECT_TRUE(Has(log, "[FS25_VR] aiming: no")) << log;
    EXPECT_TRUE(Has(log, "[FS25_VR] Pointer Ray on: nothing")) << log;
    EXPECT_TRUE(Has(log, "maximum mass 0.100 t")) << "the game's currentMaximumMass, read at run time: " << log;
    EXPECT_TRUE(Has(log, "pickup distance 3.00 m")) << "the game's pickupDistance: " << log;
    EXPECT_TRUE(Has(log, "super strength off")) << log;
    EXPECT_TRUE(Has(log, "[FS25_VR] carrying: no")) << log;
    EXPECT_TRUE(Has(log, "[FS25_VR] last release: none")) << log;
    EXPECT_TRUE(Has(log, "[FS25_VR] last snap: none")) << log;
    EXPECT_TRUE(Has(log, "getLookRay wrap: installed")) << log;
    EXPECT_TRUE(Has(log, "handsJointBroken wrap: installed")) << log;
    EXPECT_TRUE(Has(answer, "Object Grab: off (there is no Pointer Hand") && Has(answer, " | last snap: none")) << "the reply is the fields in one line: " << answer;
}

TEST_F(VirtualGamepadObjectGrabDiagnosticsTest, EveryFunctionObjectGrabWrapsHasAWrapStatusInNameOrderAndOneItOnlyChecksHasNone) {
    ASSERT_NO_FATAL_FAILURE(StartWithMass());
    std::string answer;
    Run(&answer);
    size_t at = 0;
    for (const char* name : { "getLookRay", "handsJointBroken", "handsOnDraw", "handsUpdateKinematicNode" }) {
        const size_t found = answer.find(std::string(name) + " wrap: installed", at);
        ASSERT_NE(found, std::string::npos) << name << " is reported, after the one before it, as installed: " << answer;
        at = found;
    }
    EXPECT_FALSE(Has(answer, "getCanPickUpNode wrap")) << "it is only checked, never wrapped: " << answer;
}

TEST_F(VirtualGamepadObjectGrabDiagnosticsTest, TheLimitsAreReadFromTheGameEachTimeSoSuperStrengthShowsAtOnce) {
    ASSERT_NO_FATAL_FAILURE(StartWithMass());
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.superStrength(hands, true)", "=superStrength"), 0);
    const std::string log = Run();
    EXPECT_TRUE(Has(log, "maximum mass 1000.000 t")) << log;
    EXPECT_TRUE(Has(log, "pickup distance 10.00 m")) << log;
    EXPECT_TRUE(Has(log, "super strength on")) << log;
}

TEST_F(VirtualGamepadObjectGrabDiagnosticsTest, RunningItChangesNothing) {
    ASSERT_NO_FATAL_FAILURE(StartWithMass());
    ASSERT_NO_FATAL_FAILURE(Aim());
    FRAMES(3);
    const std::string before = EvalLua(L, "VRCompanion:getObjectGrabDiagnostics()");
    const size_t pulses = headset.HapticPulses().size();
    const std::string rayBefore = EvalLua(L, "rayText(targeterRay())");
    const std::string first = Run();
    const std::string second = Run();
    EXPECT_TRUE(Has(first, "Object Grab: on (aiming)")) << "it did log: " << first;
    EXPECT_EQ(first, second) << "the same answer twice";
    EXPECT_EQ(EvalLua(L, "VRCompanion:getObjectGrabDiagnostics()"), before);
    EXPECT_EQ(headset.HapticPulses().size(), pulses) << "nothing is felt";
    EXPECT_EQ(PickUps(), 0) << "and nothing is picked up";
    EXPECT_EQ(Drops(), 0);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "rayText(targeterRay())"), rayBefore) << "the look ray is as it was";
}

TEST_F(VirtualGamepadObjectGrabDiagnosticsTest, WhenTheSettingIsOffItSaysSoAndHowToTurnItOn) {
    ASSERT_NO_FATAL_FAILURE(StartWithMass());
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrObjectGrab', 'off')", "=off"), 0);
    const std::string log = Run();
    EXPECT_TRUE(Has(log, "[FS25_VR] Object Grab: off (the setting is off")) << log;
    EXPECT_TRUE(Has(log, "vrObjectGrab on")) << log;
}

TEST_F(VirtualGamepadObjectGrabDiagnosticsTest, WithNoPointerHandItSaysObjectGrabHasNothingToAimWith) {
    ASSERT_NO_FATAL_FAILURE(StartWithMass());
    const std::string log = Run();
    EXPECT_TRUE(Has(log, "[FS25_VR] Object Grab: off (there is no Pointer Hand")) << log;
}

TEST_F(VirtualGamepadObjectGrabDiagnosticsTest, InAVehicleItSaysObjectGrabIsOff) {
    ASSERT_NO_FATAL_FAILURE(StartWithMass());
    ASSERT_NO_FATAL_FAILURE(Aim());
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion.getControlledVehicle = function() return {} end", "=vehicle"), 0);
    const std::string log = Run();
    EXPECT_TRUE(Has(log, "[FS25_VR] Object Grab: off (in a vehicle")) << log;
}

TEST_F(VirtualGamepadObjectGrabDiagnosticsTest, WithAHandToolInHandItSaysSo) {
    ASSERT_NO_FATAL_FAILURE(StartWithMass());
    ASSERT_NO_FATAL_FAILURE(Aim());
    ASSERT_NO_FATAL_FAILURE(HoldLance(L));
    const std::string log = Run();
    EXPECT_TRUE(Has(log, "[FS25_VR] Object Grab: off (a Hand Tool is in hand")) << log;
}

TEST_F(VirtualGamepadObjectGrabDiagnosticsTest, WhenAWrapFailedItSaysWhichGameFunctionWasWrong) {
    headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f));
    ASSERT_NO_FATAL_FAILURE(StartObjectGrabMod(L, bridge, StartOptions(), "canPickUpReshaped"));
    SetGameTime(10000);
    const std::string log = Run();
    EXPECT_TRUE(Has(log, "[FS25_VR] Object Grab: off (Object Grab gave up (HandToolHands.getCanPickUpNode")) << log;
}

TEST_F(VirtualGamepadObjectGrabDiagnosticsTest, AimingItNamesTheHandAndTheObjectTheRayIsOnWithItsMassAgainstTheLimit) {
    ASSERT_NO_FATAL_FAILURE(StartWithMass());
    ASSERT_NO_FATAL_FAILURE(Aim());
    FRAMES(3);
    const std::string log = Run();
    EXPECT_TRUE(Has(log, "[FS25_VR] Object Grab: on (aiming)")) << log;
    EXPECT_TRUE(Has(log, "[FS25_VR] aiming: the right hand")) << log;
    EXPECT_TRUE(Has(log, "Pointer Ray on: an object 1.05 m from the fingertip")) << log;
    EXPECT_TRUE(Has(log, "mass 0.050 t of 0.100 t")) << "its mass against currentMaximumMass: " << log;
    EXPECT_TRUE(Has(log, "the hands can pick it up")) << log;
}

TEST_F(VirtualGamepadObjectGrabDiagnosticsTest, AnObjectTooHeavyForTheHandsIsSaidToBeTooHeavy) {
    ASSERT_NO_FATAL_FAILURE(StartWithMass());
    ASSERT_EQ(RunLuauChunk(L, "_G.bale = StubHandTool.looseObject(-0.4, -0.2, 1.5, 5.0, { name = 'heavy' })", "=heavy"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    FRAMES(3);
    const std::string log = Run();
    EXPECT_TRUE(Has(log, "mass 5.000 t of 0.100 t")) << log;
    EXPECT_TRUE(Has(log, "the hands cannot pick it up (too heavy")) << log;
}

TEST_F(VirtualGamepadObjectGrabDiagnosticsTest, AnObjectBeyondThePickupDistanceIsNotTheRaysTarget) {
    ASSERT_NO_FATAL_FAILURE(StartWithMass());
    ASSERT_EQ(RunLuauChunk(L, "_G.bale = StubHandTool.looseObject(-0.4, -0.2, 6.0, 0.05, { name = 'far' })", "=far"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    FRAMES(3);
    const std::string log = Run();
    EXPECT_TRUE(Has(log, "Pointer Ray on: nothing")) << "the targeter finds nothing beyond the pickup distance of " << "3.00 m: " << log;
}

TEST_F(VirtualGamepadObjectGrabDiagnosticsTest, CarryingItNamesTheHandTheGrabOffsetAndThatTheObjectIsWithTheHand) {
    ASSERT_NO_FATAL_FAILURE(StartWithMass());
    ASSERT_NO_FATAL_FAILURE(Carry());
    FRAMES(5);
    const std::string log = Run();
    EXPECT_TRUE(Has(log, "[FS25_VR] Object Grab: on (carrying)")) << log;
    EXPECT_TRUE(Has(log, "[FS25_VR] carrying: the right hand")) << log;
    EXPECT_TRUE(Has(log, "grab offset (")) << log;
    EXPECT_TRUE(Has(log, "trails the hand by 0.00 m")) << "a hand held still: the object is where the hand puts it: " << log;
}

TEST_F(VirtualGamepadObjectGrabDiagnosticsTest, TheGrabOffsetIsHowFarTheObjectWasFromTheHandWhenGrabbed) {
    ASSERT_NO_FATAL_FAILURE(StartWithMass());
    ASSERT_NO_FATAL_FAILURE(Carry());
    FRAMES(3);
    const std::string log = Run();
    const double gap = Number(L, "apart({ getWorldTranslation(handHolder('right')) }, { getWorldTranslation(bale.node) })");
    ASSERT_GT(gap, 0.0);
    char expected[64];
    snprintf(expected, sizeof expected, "%.2f m from the hand", gap);
    EXPECT_TRUE(Has(log, expected)) << "expected the offset to be " << expected << " in: " << log;
}

TEST_F(VirtualGamepadObjectGrabDiagnosticsTest, AHandThatJumpedLeavesTheObjectTrailingByTheJump) {
    ASSERT_NO_FATAL_FAILURE(StartWithMass());
    ASSERT_NO_FATAL_FAILURE(Carry());
    FRAMES(3);
    y += 0.3f;
    headset.SetHandPointing(kRight, HandAt(x, y, z));
    FRAMES(1);
    const std::string log = Run();
    EXPECT_TRUE(Has(log, "trails the hand by 0.30 m")) << log;
}

TEST_F(VirtualGamepadObjectGrabDiagnosticsTest, AfterAThrowItGivesTheHandsSpeedTheDirectionAndTheForceScalar) {
    ASSERT_NO_FATAL_FAILURE(StartWithMass());
    ASSERT_NO_FATAL_FAILURE(Carry());
    const double speed = (Constant("OBJECT_GRAB_THROW_MIN_SPEED") + Constant("OBJECT_GRAB_THROW_FULL_SPEED")) / 2;
    Move(speed, 0.0f, 0.6f, -0.8f, 6, true);
    ASSERT_EQ(Number(L, "#StubHandTool.throws"), 1.0) << "the throw";
    ASSERT_EQ(RunLuauChunk(L, "_G.thrown = StubHandTool.throws[#StubHandTool.throws]", "=thrown"), 0);

    const std::string log = Run();
    char expected[160];
    snprintf(expected, sizeof expected, "[FS25_VR] last release: throw, hand speed %.1f m/s", speed);
    EXPECT_TRUE(Has(log, expected)) << "expected " << expected << " in: " << log;
    snprintf(expected, sizeof expected, "force %.2f", Number(L, "thrown.force"));
    EXPECT_TRUE(Has(log, expected)) << "the force scalar the game was called with: " << log;
    snprintf(expected, sizeof expected, "direction (%.2f, %.2f, %.2f)", Number(L, "thrown.dirX"), Number(L, "thrown.dirY"),
             Number(L, "thrown.dirZ"));
    EXPECT_TRUE(Has(log, expected)) << "the direction the game was called with: " << log;
    EXPECT_TRUE(Has(log, "[FS25_VR] carrying: no")) << log;
}

TEST_F(VirtualGamepadObjectGrabDiagnosticsTest, AfterADropItSaysDropAndTheHandsSpeed) {
    ASSERT_NO_FATAL_FAILURE(StartWithMass());
    ASSERT_NO_FATAL_FAILURE(Carry());
    Move(0.0, 0.0f, 0.0f, 0.0f, 3, true);
    ASSERT_EQ(Drops(), 1);
    const std::string log = Run();
    EXPECT_TRUE(Has(log, "[FS25_VR] last release: drop, hand speed 0.0 m/s")) << log;
}

TEST_F(VirtualGamepadObjectGrabDiagnosticsTest, AfterASnapItSaysWhenTheLastSnapWas) {
    ASSERT_NO_FATAL_FAILURE(StartWithMass());
    ASSERT_NO_FATAL_FAILURE(Carry());
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.breakJoint(hands)", "=snap"), 0);
    FRAMES(60);
    const std::string log = Run();
    EXPECT_TRUE(Has(log, "[FS25_VR] last snap: 1 s ago")) << log;
    EXPECT_TRUE(Has(log, "[FS25_VR] last release: none")) << "a snap is not a release: " << log;
    EXPECT_TRUE(Has(log, "[FS25_VR] carrying: no")) << log;
}

TEST_F(VirtualGamepadObjectGrabDiagnosticsTest, ThePointerDiagnosticsCarryTheSameFields) {
    ASSERT_NO_FATAL_FAILURE(StartWithMass());
    ASSERT_NO_FATAL_FAILURE(Aim());
    FRAMES(3);
    const std::string pointer = EvalLua(L, "VRCompanion:getPointerDiagnostics()");
    EXPECT_TRUE(Has(pointer, "Object Grab: on (aiming)")) << pointer;
    EXPECT_TRUE(Has(pointer, "last release: none")) << pointer;
}

}

namespace game_actions {

constexpr const char* kActionHelpers = R"luau(
    local function qmul(ax, ay, az, aw, bx, by, bz, bw)
        return aw * bx + ax * bw + ay * bz - az * by,
               aw * by - ax * bz + ay * bw + az * bx,
               aw * bz + ax * by - ay * bx + az * bw,
               aw * bw - ax * bx - ay * by - az * bz
    end
    function _G.relativePose(node)
        local hx, hy, hz, hw = getWorldQuaternion(handHolder('right'))
        local nx, ny, nz, nw = getWorldQuaternion(node)
        local qx, qy, qz, qw = qmul(-hx, -hy, -hz, hw, nx, ny, nz, nw)
        local px, py, pz = offsetInHolder(node, 'right')
        return { px, py, pz, qx, qy, qz, qw }
    end
    function _G.samePose(a, b)
        for i = 1, 3 do
            if math.abs(a[i] - b[i]) > 2e-3 then return false end
        end
        return math.abs(a[4] * b[4] + a[5] * b[5] + a[6] * b[6] + a[7] * b[7]) > 1 - 1e-5
    end
    function _G.poseText(p) return string.format('(%.3f %.3f %.3f) q(%.3f %.3f %.3f %.3f)', table.unpack(p)) end
    function _G.rotationNode() return hands.spec_hands.kinematicRotationNode end
    function _G.kinematicNode() return hands.spec_hands.kinematicNode end
    function _G.up(node) return { StubScene.worldDirection(node, 0, 1, 0) } end
    function _G.worldPosition(node) return { getWorldTranslation(node) } end
    function _G.dist(a, b) return math.sqrt((a[1] - b[1]) ^ 2 + (a[2] - b[2]) ^ 2 + (a[3] - b[3]) ^ 2) end
    function _G.heading(node)
        local x, _, z = StubScene.worldDirection(node, 0, 0, 1)
        return math.atan2(x, z)
    end
    function _G.sameQuaternion(a, b) return math.abs(a[1] * b[1] + a[2] * b[2] + a[3] * b[3] + a[4] * b[4]) > 1 - 1e-6 end
    function _G.worldQuaternion(node) return { getWorldQuaternion(node) } end
    -- how far the kinematic node is from where the game puts it: the look ray's origin plus its direction times the hold distance
    function _G.holdError()
        local x, y, z, dx, dy, dz = StubHandTool.lastRay()
        local d = hands.spec_hands.currentHoldDistance
        return dist(worldPosition(kinematicNode()), { x + dx * d, y + dy * d, z + dz * d })
    end

    -- the game's rotate action about an axis given in the kinematic node's space (pitch is its X, yaw its Y): the rotation node turns,
    -- and the server applies it to the joint
    function _G.gameRotates(angle, ax, ay, az)
        local wx, wy, wz = StubScene.worldDirection(kinematicNode(), ax, ay, az)
        local s = math.sin(angle / 2)
        local qx, qy, qz, qw = getWorldQuaternion(rotationNode())
        setWorldQuaternion(rotationNode(), qmul(wx * s, wy * s, wz * s, math.cos(angle / 2), qx, qy, qz, qw))
        local spec = hands.spec_hands
        if hands.isServer and spec.heldItemJointId ~= nil then setJointFrame(spec.heldItemJointId, 0, rotationNode()) end
    end
    -- the game's level action: the rotation node's local rotation becomes the item's yaw relative to the kinematic node, no pitch or roll
    function _G.gameLevels()
        local spec = hands.spec_hands
        local ix, _, iz = StubScene.worldDirection(spec.heldItemNode, 0, 0, 1)
        local kx, _, kz = StubScene.worldDirection(kinematicNode(), 0, 0, 1)
        local yaw = math.atan2(ix, iz) - math.atan2(kx, kz)
        setRotation(rotationNode(), 0, yaw, 0)
        if hands.isServer and spec.heldItemJointId ~= nil then setJointFrame(spec.heldItemJointId, 0, rotationNode()) end
    end
    -- the joint: the held object follows the rotation node (after the game's update of the nodes, each frame)
    table.insert(StubHandTool.updaters, function(dt)
        local node = hands.spec_hands.heldItemNode
        if node ~= nil then
            setWorldTranslation(node, getWorldTranslation(rotationNode()))
            setWorldQuaternion(node, getWorldQuaternion(rotationNode()))
        end
    end)
)luau";

class VirtualGamepadObjectGrabGameActionsTest : public VirtualGamepadObjectGrabTest {
protected:
    void StartWithHelpers() {
        ASSERT_NO_FATAL_FAILURE(Start());
        ASSERT_EQ(RunLuauChunk(L, kActionHelpers, "=actionHelpers"), 0);
        ASSERT_EQ(RunLuauChunk(L, kBaleAhead, "=bale"), 0);
        POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    }
    void StartCarrying() {
        ASSERT_NO_FATAL_FAILURE(StartWithHelpers());
        ASSERT_EQ(RunLuauChunk(L, "_G.restOffset = relativePose(bale.node)", "=restOffset"), 0);
        Squeeze(kRight, 1.0f);
        FRAMES(3);
        ASSERT_EQ(PickUps(), 1) << "the grab";
    }
    std::string Pose(const char* node) { return EvalLua(L, std::string("poseText(relativePose(") + node + "))"); }
    bool Same(const char* node, const char* expected) {
        return EvalLua(L, std::string("tostring(samePose(relativePose(") + node + "), " + expected + "))") == "true";
    }
    bool SameWorldRotation(const char* node, const char* expected) {
        return EvalLua(L, std::string("tostring(sameQuaternion(worldQuaternion(") + node + "), " + expected + "))") == "true";
    }
};

TEST_F(VirtualGamepadObjectGrabGameActionsTest, ARotateActionTurnsTheHeldObjectOnTopOfTheWristAndTheTurnSurvivesLaterHandMoves) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    headset.SetHandPointing(kRight, HandAt(0.1f, 0.2f, -0.5f, 0.6f, 0.7f));
    FRAMES(3);
    ASSERT_TRUE(Same("rotationNode()", "restOffset")) << "carried as before";

    ASSERT_EQ(RunLuauChunk(L, R"(
        local qx, qy, qz, qw = getWorldQuaternion(rotationNode())
        local s, c = math.sin(0.4), math.cos(0.4)  -- 0.8 rad about the vertical, applied on the left: world yaw
        _G.expectedTurn = { c * qx + s * qz, c * qy + s * qw, c * qz - s * qx, c * qw - s * qy }
        gameRotates(0.8, 0, 1, 0)
    )", "=yawAction"), 0);
    FRAMES(1);
    EXPECT_TRUE(SameWorldRotation("rotationNode()", "expectedTurn")) << "the turn is the game's, and is not overwritten by the next placement";
    EXPECT_FALSE(Same("rotationNode()", "restOffset")) << "it is turned relative to the hand";
    ASSERT_EQ(RunLuauChunk(L, "_G.turned = relativePose(rotationNode())", "=turned"), 0);

    headset.SetHandPointing(kRight, HandAt(-0.2f, -0.3f, -0.1f, -0.9f, -1.2f));
    FRAMES(3);
    EXPECT_TRUE(Same("rotationNode()", "turned")) << Pose("rotationNode()") << " vs " << EvalLua(L, "poseText(turned)");
    headset.SetHandPointing(kRight, HandAt(0.3f, 0.1f, -0.6f, 0.3f, 0.5f));
    FRAMES(3);
    EXPECT_TRUE(Same("rotationNode()", "turned")) << Pose("rotationNode()") << " vs " << EvalLua(L, "poseText(turned)");

    ASSERT_EQ(RunLuauChunk(L, "gameRotates(0.5, 1, 0, 0)", "=pitchAction"), 0);
    FRAMES(1);
    EXPECT_FALSE(Same("rotationNode()", "turned"));
    ASSERT_EQ(RunLuauChunk(L, "_G.turnedMore = relativePose(rotationNode())", "=turnedMore"), 0);
    headset.SetHandPointing(kRight, HandAt(0.0f, 0.0f, -0.4f, -0.3f, 0.2f));
    FRAMES(3);
    EXPECT_TRUE(Same("rotationNode()", "turnedMore")) << Pose("rotationNode()") << " vs " << EvalLua(L, "poseText(turnedMore)");
}

TEST_F(VirtualGamepadObjectGrabGameActionsTest, TheRotateActionKeepsTheObjectsPlaceInTheHandAndTheJointFrameFollows) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    ASSERT_EQ(RunLuauChunk(L, "hands.spec_hands.heldItemJointId = 7; _G.placeBefore = relativePose(rotationNode())", "=joint"), 0);
    ASSERT_EQ(RunLuauChunk(L, "gameRotates(0.8, 0, 1, 0); StubHandTool.jointFrames = {}", "=yawAction"), 0);
    headset.SetHandPointing(kRight, HandAt(0.2f, 0.1f, -0.4f, 0.5f, 0.9f));
    FRAMES(3);
    EXPECT_LT(Number(L, "dist({ table.unpack(relativePose(rotationNode()), 1, 3) }, placeBefore)"), 2e-3) << "it turns about its own centre";
    ASSERT_GE(Number(L, "#StubHandTool.jointFrames"), 1);
    EXPECT_EQ(EvalLua(L, "tostring(StubHandTool.jointFrames[#StubHandTool.jointFrames].node == rotationNode())"), "true");
}

TEST_F(VirtualGamepadObjectGrabGameActionsTest, ATurnMadeWhileTheHandIsNotTrackedIsKeptWhenItComesBack) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    headset.SetHandPointing(kRight, HandAt(0.1f, 0.2f, -0.5f, 0.6f, 0.7f));
    FRAMES(3);
    const auto lost = [&](bool tracked) {
        headset.SetHandPose(kRight, HandAt(0.1f, 0.2f, -0.5f, 0.6f, 0.7f), tracked);
        headset.SetHandGripPose(kRight, HandAt(0.1f, 0.2f, -0.5f, 0.6f, 0.7f), tracked);
    };
    lost(false);
    FRAMES(3);
    ASSERT_EQ(RunLuauChunk(L, R"(
        local qx, qy, qz, qw = getWorldQuaternion(rotationNode())
        local s, c = math.sin(0.4), math.cos(0.4)
        _G.expectedTurn = { c * qx + s * qz, c * qy + s * qw, c * qz - s * qx, c * qw - s * qy }
        gameRotates(0.8, 0, 1, 0)
    )", "=yawAction"), 0);
    FRAMES(4);
    EXPECT_TRUE(SameWorldRotation("rotationNode()", "expectedTurn")) << "the nodes stay as they are, turned";
    EXPECT_EQ(Drops(), 0);

    headset.SetHandPointing(kRight, HandAt(0.1f, 0.2f, -0.5f, 0.6f, 0.7f));
    FRAMES(3);
    EXPECT_TRUE(SameWorldRotation("rotationNode()", "expectedTurn")) << "and the turn is not lost when the hand is back";
}

TEST_F(VirtualGamepadObjectGrabGameActionsTest, TheLevelActionSquaresTheObjectKeepsItsHeadingAndTheSquaringSurvivesHandMoves) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    headset.SetHandPointing(kRight, HandAt(0.1f, 0.2f, -0.5f, 0.9f, 0.4f));
    FRAMES(3);
    ASSERT_LT(Number(L, "up(rotationNode())[2]"), 0.9) << "tilted";
    ASSERT_EQ(RunLuauChunk(L, "_G.headingBefore = heading(rotationNode()); gameLevels()", "=levelAction"), 0);
    FRAMES(1);
    EXPECT_GT(Number(L, "up(rotationNode())[2]"), 0.9999) << "squared";
    EXPECT_LT(Number(L, "math.abs(math.sin((heading(rotationNode()) - headingBefore) / 2))"), 1e-3)
        << "its heading is what it was: " << EvalLua(L, "tostring(heading(rotationNode()))") << " vs " << EvalLua(L, "tostring(headingBefore)");
    EXPECT_GT(Number(L, "up(kinematicNode())[2]"), 0.9999);

    ASSERT_EQ(RunLuauChunk(L, "_G.leveled = relativePose(rotationNode())", "=leveled"), 0);
    headset.SetHandPointing(kRight, HandAt(-0.2f, -0.3f, -0.1f, -0.9f, -1.2f));
    FRAMES(3);
    EXPECT_TRUE(Same("rotationNode()", "leveled")) << Pose("rotationNode()") << " vs " << EvalLua(L, "poseText(leveled)");
}

TEST_F(VirtualGamepadObjectGrabGameActionsTest, APickUpWithTheGamesButtonStaysLevelAtItsDistanceAlongTheHandsRayAndIsNotMovedByTheGripPlacement) {
    ASSERT_NO_FATAL_FAILURE(StartWithHelpers());
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.pressPickUp(hands)", "=gamesButton"), 0);
    ASSERT_EQ(PickUps(), 1);
    FRAMES(3);
    ASSERT_EQ(RunLuauChunk(L, "_G.kinematicBefore = worldPosition(kinematicNode())", "=remember"), 0);

    headset.SetHandPointing(kRight, HandAt(0.1f, 0.2f, -0.5f, 0.6f, 0.7f));
    FRAMES(3);
    EXPECT_GT(Number(L, "dist(worldPosition(kinematicNode()), kinematicBefore)"), 0.1) << "it follows the hand";
    EXPECT_LT(Number(L, "holdError()"), 1e-3) << "at the distance it was picked up from, along the look ray, which is the hand's";
    EXPECT_GT(Number(L, "up(kinematicNode())[2]"), 0.9999) << "level";
    EXPECT_GT(Number(L, "up(rotationNode())[2]"), 0.9999) << "and the wrist's tilt is not in it";
    EXPECT_EQ(Drops(), 0);
}

TEST_F(VirtualGamepadObjectGrabGameActionsTest, TheGamesOwnThrowAndDropButtonsEndTheGamesCarryWhileTheGripLeavesItAlone) {
    ASSERT_NO_FATAL_FAILURE(StartWithHelpers());
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.pressPickUp(hands)", "=gamesButton"), 0);
    ASSERT_EQ(PickUps(), 1);
    Squeeze(kRight, 1.0f);
    FRAMES(3);
    EXPECT_EQ(PickUps(), 1);
    EXPECT_EQ(Drops(), 0) << "the grip neither grabs nor drops what the game carries";

    ASSERT_EQ(RunLuauChunk(L, "hands:throwHeldItemWithForceVector(0, 0.2, 1, 0.5)", "=gameThrows"), 0);
    FRAMES(3);
    EXPECT_EQ(Number(L, "#StubHandTool.throws"), 1) << "the game's throw";
    EXPECT_EQ(EvalLua(L, "tostring(hands.spec_hands.heldItemNode)"), "nil");
    EXPECT_EQ(Drops(), 0);

    Squeeze(kRight, 0.0f);
    FRAMES(2);
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.pressPickUp(hands)", "=gamesButtonAgain"), 0);
    ASSERT_EQ(PickUps(), 2);
    ASSERT_EQ(RunLuauChunk(L, "hands:dropHeldItem()", "=gameDrops"), 0);
    FRAMES(3);
    EXPECT_EQ(Drops(), 1) << "the game's drop, and not another";
}

}

namespace off_hand {

constexpr float kBaleHandX = kHandX;
constexpr float kLeftHandX = 0.45f;
constexpr float kAwayHandX = kBaleHandX + 0.8f;

constexpr const char* kRaycastStub = R"luau(
    function _G.raycastClosest(x, y, z, dx, dy, dz, maxDistance, callbackName, target, mask)
        local length = math.sqrt(dx * dx + dy * dy + dz * dz)
        local bestNode, best = nil, nil
        for node, object in pairs(StubHandTool.looseObjects) do
            if entityExists(node) then
                local cx, cy, cz = getWorldTranslation(node)
                local ox, oy, oz = cx - x, cy - y, cz - z
                local b = (ox * dx + oy * dy + oz * dz) / length
                local disc = b * b - (ox * ox + oy * oy + oz * oz - object.radius ^ 2)
                if disc >= 0 then
                    local t = b - math.sqrt(disc)
                    if t >= 0 and t <= maxDistance and (best == nil or t < best) then bestNode, best = node, t end
                end
            end
        end
        if bestNode == nil then return 0 end
        target[callbackName](target, bestNode, x + dx / length * best, y + dy / length * best, z + dz / length * best, best, 0, 1, 0, 0, 0, true)
        return 1
    end
    -- an object only the physics ray cast knows: the targeter never hits it
    function _G.ghostObject(x, y, z, mass)
        local object = StubHandTool.looseObject(x, y, z, mass, { name = 'ghost' })
        table.remove(StubHandTool.looseObjectList)
        return object
    end
    function _G.slowTargeter()
        local base = PlayerTargeter.update
        function PlayerTargeter:update(dt)
            base(self, dt)
            local key = HandToolHands
            local fresh = self.closestTargetsByKey[key]
            local copy = fresh and { node = fresh.node, x = fresh.x, y = fresh.y, z = fresh.z, distance = fresh.distance } or false
            self.closestTargetsByKey[key] = self.arriving or nil
            self.arriving = copy
        end
    end
)luau";

class VirtualGamepadObjectGrabOffHandTest : public VirtualGamepadObjectGrabTest {
protected:
    void StartWithRaycasts() {
        ASSERT_NO_FATAL_FAILURE(Start());
        ASSERT_EQ(RunLuauChunk(L, kRaycastStub, "=raycastStub"), 0);
        ASSERT_EQ(RunLuauChunk(L, kBaleAhead, "=bale"), 0);
    }

    void BothInUseLeftAtTheBale() {
        POINT_HAND(kRight, kAwayHandX, kHandY, kHandZ);
        POINT_HAND(kLeft, kLeftHandX, kHandY, kHandZ);
    }

    std::string TargeterRayIsTheLeftHands() {
        return EvalLua(L, "tostring(sameRay(targeterRay(), pulledBack(pointerRay(), VRCompanion.OBJECT_GRAB_REACH_BEHIND)) and math.abs(pointerRay()[1] + 0.45) < 0.01)");
    }
};

TEST_F(VirtualGamepadObjectGrabOffHandTest, OneSqueezeOfTheOffHandsGripMakesItThePointerHandAndPicksUpWhatTheTargeterFindsWithItsRay) {
    ASSERT_NO_FATAL_FAILURE(StartWithRaycasts());
    BothInUseLeftAtTheBale();
    ASSERT_EQ(PickUps(), 0) << "pointing alone picks nothing up";
    ASSERT_EQ(EvalLua(L, "tostring(pointerRay()[1] < -1.0)"), "true") << "the right hand is the Pointer Hand, beside the bale";

    Squeeze(kLeft, 1.0f);
    FRAMES(1);

    ASSERT_EQ(PickUps(), 1) << "the game's pickUpTarget ran in that squeeze";
    EXPECT_EQ(EvalLua(L, "tostring(StubHandTool.pickUps[1].node == bale.node)"), "true");
    EXPECT_EQ(EvalLua(L, "string.format('%.2f %.2f %.2f', StubHandTool.pickUps[1].x, StubHandTool.pickUps[1].y, StubHandTool.pickUps[1].z)"),
              "-0.45 -0.20 1.36") << "with the point the targeter hit, from the left hand's ray";
    EXPECT_EQ(EvalLua(L, "tostring(hands.spec_hands.heldItemNode == bale.node)"), "true");
    EXPECT_EQ(EvalLua(L, "tostring(math.abs(pointerRay()[1] + 0.45) < 0.01)"), "true") << "the left hand is the Pointer Hand now";
    EXPECT_GE(PulsesTo(kLeft), 1) << "the hand that grabbed feels it";
    EXPECT_EQ(PulsesTo(kRight), 0);

    FRAMES(5);
    EXPECT_EQ(PickUps(), 1) << "one grab, however long it is held";
}

TEST_F(VirtualGamepadObjectGrabOffHandTest, TheTargeterRunsAgainWithTheOffHandsRayInThatSqueezeWhateverItFoundBeforeIsNotPickedUp) {
    ASSERT_NO_FATAL_FAILURE(StartWithRaycasts());
    ASSERT_EQ(RunLuauChunk(L, "_G.sack = StubHandTool.looseObject(-1.2, -0.2, 1.5, 0.05, { name = 'sack' })", "=sack"), 0);
    BothInUseLeftAtTheBale();
    ASSERT_EQ(PickUps(), 0);

    Squeeze(kLeft, 1.0f);
    FRAMES(1);

    ASSERT_EQ(PickUps(), 1);
    EXPECT_EQ(EvalLua(L, "tostring(StubHandTool.pickUps[1].node == bale.node)"), "true") << "the bale the left hand points at, not the sack the right hand pointed at";
}

TEST_F(VirtualGamepadObjectGrabOffHandTest, TheGripOfAnOffHandPointingAtAGrabbableObjectReadsReleasedOnThePad) {
    ASSERT_NO_FATAL_FAILURE(StartWithRaycasts());
    BothInUseLeftAtTheBale();

    Squeeze(kLeft, 1.0f);
    FRAMES(1);
    EXPECT_FALSE(PadGrip(kLeft)) << "the squeeze that grabs is not also LB";
    FRAMES(3);
    EXPECT_FALSE(PadGrip(kLeft)) << "nor while the hand carries";
}

TEST_F(VirtualGamepadObjectGrabOffHandTest, AnOffHandPointingAtNothingGrabbableKeepsItsGripBindingAndGrabsNothing) {
    ASSERT_NO_FATAL_FAILURE(StartWithRaycasts());
    POINT_HAND(kRight, kAwayHandX, kHandY, kHandZ);
    POINT_HAND(kLeft, kAwayHandX + 0.8f, kHandY, kHandZ);

    Squeeze(kLeft, 1.0f);
    FRAMES(1);
    EXPECT_TRUE(PadGrip(kLeft)) << "nothing under the finger: LB reaches the game";
    EXPECT_EQ(PickUps(), 0);
    EXPECT_EQ(EvalLua(L, "tostring(pointerRay()[1] < -1.0)"), "true") << "and the right hand is still the Pointer Hand";
}

TEST_F(VirtualGamepadObjectGrabOffHandTest, AnOffHandPointingAtAnObjectTheGameWillNotPickUpKeepsItsGripBinding) {
    ASSERT_NO_FATAL_FAILURE(StartWithRaycasts());
    ASSERT_EQ(RunLuauChunk(L, "bale.canBePickedUp = false", "=strappedDown"), 0);
    BothInUseLeftAtTheBale();

    Squeeze(kLeft, 1.0f);
    FRAMES(2);
    EXPECT_EQ(PickUps(), 0);
    EXPECT_TRUE(PadGrip(kLeft)) << "getCanPickUpNode said no: the grip is not taken";
}

TEST_F(VirtualGamepadObjectGrabOffHandTest, IfTheTargeterRunWithTheOffHandsRayFindsNothingTheGameCanPickUpNothingIsPickedUp) {
    ASSERT_NO_FATAL_FAILURE(StartWithRaycasts());
    ASSERT_EQ(RunLuauChunk(L, "bale.node = nil; StubHandTool.looseObjects = {}; StubHandTool.looseObjectList = {}; _G.ghost = ghostObject(-0.45, -0.2, 1.5, 0.05)", "=ghost"), 0);
    BothInUseLeftAtTheBale();

    Squeeze(kLeft, 1.0f);
    FRAMES(4);

    EXPECT_EQ(PickUps(), 0) << "the check alone decides nothing";
    EXPECT_EQ(EvalLua(L, "tostring(hands.spec_hands.heldItemNode)"), "nil");
}

TEST_F(VirtualGamepadObjectGrabOffHandTest, AnOffHandGripHeldBeforeItsFingerLandedOnAnObjectKeepsItsBindingAndGrabsNothingUntilLetGoAndSqueezedAgain) {
    ASSERT_NO_FATAL_FAILURE(StartWithRaycasts());
    POINT_HAND(kRight, kAwayHandX, kHandY, kHandZ);
    POINT_HAND(kLeft, kAwayHandX + 0.8f, kHandY, kHandZ);
    Squeeze(kLeft, 1.0f);
    FRAMES(1);
    ASSERT_TRUE(PadGrip(kLeft));

    POINT_HAND(kLeft, kLeftHandX, kHandY, kHandZ);
    FRAMES(3);
    EXPECT_EQ(PickUps(), 0);
    EXPECT_TRUE(PadGrip(kLeft)) << "it keeps its binding";

    Squeeze(kLeft, 0.0f);
    FRAMES(2);
    EXPECT_FALSE(PadGrip(kLeft));
    Squeeze(kLeft, 1.0f);
    FRAMES(1);
    EXPECT_EQ(PickUps(), 1) << "let go and squeezed afresh, it grabs in that squeeze";
}

TEST_F(VirtualGamepadObjectGrabOffHandTest, AnOffHandsTriggerPullStillMovesThePointerHandAndPicksNothingUp) {
    ASSERT_NO_FATAL_FAILURE(StartWithRaycasts());
    BothInUseLeftAtTheBale();

    headset.SetHandInputs(kLeft, hand_tools_test::Squeeze(1.0f, 0.0f));
    FRAMES(2);

    EXPECT_EQ(TargeterRayIsTheLeftHands(), "true") << "the pull made the left hand the Pointer Hand";
    EXPECT_EQ(PickUps(), 0) << "a pull is no grab";
}

TEST_F(VirtualGamepadObjectGrabOffHandTest, AnOffHandThatGrabbedAndLetsGoWhileSwingingThrowsAlongItsOwnTravel) {
    ASSERT_NO_FATAL_FAILURE(StartWithRaycasts());
    BothInUseLeftAtTheBale();
    Squeeze(kLeft, 1.0f);
    FRAMES(3);
    ASSERT_EQ(PickUps(), 1) << "the left hand grabbed in one squeeze";
    ASSERT_EQ(RunLuauChunk(L, "_G.before = { getWorldTranslation(handHolder('left')) }", "=before"), 0);

    const double fullSpeed = Number(L, "VRCompanion.OBJECT_GRAB_THROW_FULL_SPEED");
    const float step = static_cast<float>(fullSpeed * 1.05 * 16.667 / 1000.0);
    float y = kHandY, z = kHandZ;
    for (int i = 0; i < 6; ++i) {
        y += 0.6f * step;
        z -= 0.8f * step;
        headset.SetHandPointing(kLeft, HandAt(kLeftHandX, y, z));
        if (i == 5) Squeeze(kLeft, 0.0f);
        FRAMES(1);
    }
    ASSERT_EQ(RunLuauChunk(L, "_G.after = { getWorldTranslation(handHolder('left')) }", "=after"), 0);

    ASSERT_EQ(Number(L, "#StubHandTool.throws"), 1) << "thrown, not dropped";
    EXPECT_EQ(Drops(), 0);
    EXPECT_EQ(EvalLua(L, "tostring(StubHandTool.throws[1].node == bale.node)"), "true");
    EXPECT_EQ(Number(L, "StubHandTool.throws[1].force"), 1.0);
    const char* cosine = "(function() local t = StubHandTool.throws[1]; local x, y, z = after[1]-before[1], after[2]-before[2], after[3]-before[3]; "
                         "local n = math.sqrt(x*x + y*y + z*z); return (t.dirX*x + t.dirY*y + t.dirZ*z) / n end)()";
    EXPECT_GT(Number(L, cosine), 0.99) << "along the way the left hand travelled";
    EXPECT_FALSE(PadGrip(kLeft));
}

TEST_F(VirtualGamepadObjectGrabOffHandTest, WhenTheTargetersAnswerToTheNewRayComesAFrameLaterTheSqueezeStillPicksItUp) {
    ASSERT_NO_FATAL_FAILURE(StartWithRaycasts());
    ASSERT_EQ(RunLuauChunk(L, "slowTargeter()", "=slowTargeter"), 0);
    BothInUseLeftAtTheBale();
    ASSERT_EQ(PickUps(), 0);

    Squeeze(kLeft, 1.0f);
    FRAMES(3);

    ASSERT_EQ(PickUps(), 1);
    EXPECT_EQ(EvalLua(L, "tostring(StubHandTool.pickUps[1].node == bale.node)"), "true");
}

TEST_F(VirtualGamepadObjectGrabOffHandTest, WhileTheDeskMouseOwnsThePointerTheOffHandDoesNotTakeGripOrGrab) {
    ASSERT_NO_FATAL_FAILURE(StartWithRaycasts());
    BothInUseLeftAtTheBale();
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:mouseEvent(0.4, 0.6, false, false, 0)", "=mouseMoves"), 0);
    FRAMES(2);
    ASSERT_EQ(EvalLua(L, "VRCompanion:getPointerOwner()"), "mouse");

    Squeeze(kLeft, 1.0f);
    FRAMES(1);
    EXPECT_EQ(PickUps(), 0);
    EXPECT_TRUE(PadGrip(kLeft)) << "the Desk Mouse owns the pointer, so the off-hand grip stays on the pad";
}

TEST_F(VirtualGamepadObjectGrabOffHandTest, AWallBehindTheOffHandsFingertipDoesNotOccludeAGrabbableObjectInFront) {
    ASSERT_NO_FATAL_FAILURE(StartWithRaycasts());
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        _G.wallObjects = {}
        local baseCast = _G.raycastClosest
        function _G.addWall(x, y, z, radius)
            local node = StubScene.newNode("wall", 0, x, y, z)
            table.insert(_G.wallObjects, { node = node, radius = radius })
            return node
        end
        function _G.raycastClosest(x, y, z, dx, dy, dz, maxDistance, callbackName, target, mask)
            local length = math.sqrt(dx * dx + dy * dy + dz * dz)
            local bestNode, best = nil, nil
            local function check(node, radius)
                if entityExists(node) then
                    local cx, cy, cz = getWorldTranslation(node)
                    local ox, oy, oz = cx - x, cy - y, cz - z
                    local b = (ox * dx + oy * dy + oz * dz) / length
                    local disc = b * b - (ox * ox + oy * oy + oz * oz - radius ^ 2)
                    if disc >= 0 then
                        local t = b - math.sqrt(disc)
                        if t >= 0 and t <= maxDistance and (best == nil or t < best) then bestNode, best = node, t end
                    end
                end
            end
            for node, object in pairs(StubHandTool.looseObjects) do check(node, object.radius) end
            for _, wall in ipairs(_G.wallObjects) do check(wall.node, wall.radius) end
            if bestNode == nil then return 0 end
            target[callbackName](target, bestNode, x + dx / length * best, y + dy / length * best, z + dz / length * best, best, 0, 1, 0, 0, 0, true)
            return 1
        end
        _G.rearWall = addWall(-0.45, -0.2, 0.0, 0.1)
    )luau", "=wallStub"), 0);
    BothInUseLeftAtTheBale();

    Squeeze(kLeft, 1.0f);
    FRAMES(1);
    EXPECT_EQ(PickUps(), 1) << "wall behind the off-hand fingertip does not block the bale in front";
    EXPECT_FALSE(PadGrip(kLeft));

    Squeeze(kLeft, 0.0f);
    FRAMES(2);
    ASSERT_EQ(RunLuauChunk(L, "setTranslation(rearWall, -0.45, -0.2, 0.8)", "=moveWallInFront"), 0);
    BothInUseLeftAtTheBale();
    headset.SetHandInputs(kRight, hand_tools_test::Squeeze(1.0f, 0.0f));
    FRAMES(1);
    headset.SetHandInputs(kRight, hand_tools_test::Squeeze(0.0f, 0.0f));
    FRAMES(1);
    Squeeze(kLeft, 1.0f);
    FRAMES(2);
    EXPECT_EQ(PickUps(), 1) << "a wall in front of the off-hand fingertip still occludes";
    EXPECT_TRUE(PadGrip(kLeft));
}

}

namespace wraps {

#define OBJECT_GRAB_START_WITH(startOptions, handsVariant) \
    FakeTrackedHeadset headset; \
    headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f)); \
    fs25vr::VRBridge bridge(headset.manager, nullptr); \
    ASSERT_NO_FATAL_FAILURE(StartObjectGrabMod(L, bridge, (startOptions), (handsVariant))); \
    SetGameTime(10000)

TEST_F(CompanionModTest, AHandsToolFunctionThatIsMissingOrReshapedTurnsObjectGrabOffWithOneWarningAndTheGamesDrawComesBack) {
    for (const char* variant : { "drawMissing", "drawReshaped", "canPickUpReshaped" }) {
        SCOPED_TRACE(variant);
        s_capturedLogs.clear();
        lua_close(L);
        L = luaL_newstate();
        luaL_openlibs(L);
        lua_pushcclosure(L, &MockPrint, "print", 0);
        lua_setglobal(L, "print");
        OBJECT_GRAB_START_WITH(StartOptions(), variant);

        POINT_HAND(kRight, kHandX, kHandY, kHandZ);
        FRAMES(3);
        EXPECT_EQ(CountLogLines("[Warning] Object Grab disabled"), 1) << "once, however many frames";
        EXPECT_EQ(CountLogLines("[Warning] Hand Tools"), 0) << "Hand Tools are not affected";
        EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "true") << "the head's ray: the hand does not aim";
        EXPECT_EQ(EvalLua(L, "tostring(HandToolHands.onDraw == StubHandTool.originalHandsOnDraw)"), "true") << "the game's draw is the class function";
        EXPECT_NE(EvalLua(L, "VRCompanion:getObjectGrabDiagnostics()").find("gave up"), std::string::npos);
    }
}

TEST_F(CompanionModTest, AGetLookRayThatIsMissingOrReshapedTurnsObjectGrabOffWithOneWarningAndHandToolsToo) {
    for (const char* lookRayVariant : { "missing", "reshaped" }) {
        SCOPED_TRACE(lookRayVariant);
        s_capturedLogs.clear();
        lua_close(L);
        L = luaL_newstate();
        luaL_openlibs(L);
        lua_pushcclosure(L, &MockPrint, "print", 0);
        lua_setglobal(L, "print");
        StartOptions options;
        options.lookRayVariant = lookRayVariant;
        OBJECT_GRAB_START_WITH(options, "ok");

        POINT_HAND(kRight, kHandX, kHandY, kHandZ);
        EXPECT_EQ(CountLogLines("[Warning] Object Grab disabled"), 1);
        EXPECT_EQ(CountLogLines("[Warning] Hand Tools disabled"), 1) << "as before: the wrap is theirs too";
   }
}

TEST_F(CompanionModTest, ObjectGrabGivingUpLeavesHandToolsWrappedAndInTheToolHand) {
    OBJECT_GRAB_START_WITH(StartOptions(), "drawMissing");
    ASSERT_EQ(CountLogLines("[Warning] Object Grab disabled"), 1);
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.drop(hands)", "=putAwayTheHands"), 0);
    ASSERT_NO_FATAL_FAILURE(HoldLance(L));
    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    FRAMES(2);

    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandHoldingHandTool(1)"), "true") << EvalLua(L, "VRCompanion:getHandToolsDiagnostics()");
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), { StubHandTool.nozzleRay(lance) })"), "true") << "the tool's ray: Hand Tools still aim";
    EXPECT_EQ(EvalLua(L, "tostring(HandTool.attachToolToCamera == StubHandTool.originalAttachToolToCamera)"), "false") << "and are still wrapped";
    EXPECT_EQ(CountLogLines("[Warning] Hand Tools"), 0);
}

TEST_F(CompanionModTest, HandToolsGivingUpLeavesTheHandAimingTheEmptyHands) {
    const std::string sprayCan = SprayCanStubs("reshaped");
    StartOptions options;
    options.extraStubs = sprayCan.c_str();
    OBJECT_GRAB_START_WITH(options, "ok");
    ASSERT_EQ(CountLogLines("[Warning] Hand Tools disabled"), 1);

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), pulledBack(pointerRay(), 0.6))"), "true")
        << "the hand still aims: " << EvalLua(L, "rayText(targeterRay())");
    EXPECT_EQ(CountLogLines("[Warning] Object Grab"), 0);
    EXPECT_NE(EvalLua(L, "VRCompanion:getHandToolsDiagnostics()").find("getLookRay wrap: gave up"), std::string::npos)
        << "Hand Tools say they gave the wrap up";
}

TEST_F(CompanionModTest, UnloadingTheMapGivesTheLookRayAndTheHandsDrawBackToTheGame) {
    OBJECT_GRAB_START_WITH(StartOptions(), "ok");
    ASSERT_EQ(EvalLua(L, "tostring(Player.getLookRay == StubHandTool.originalGetLookRay)"), "false") << "wrapped while the map is loaded";
    ASSERT_EQ(EvalLua(L, "tostring(HandToolHands.onDraw == StubHandTool.originalHandsOnDraw)"), "false");

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:deleteMap()", "=deleteMap"), 0);
    EXPECT_EQ(EvalLua(L, "tostring(Player.getLookRay == StubHandTool.originalGetLookRay)"), "true");
    EXPECT_EQ(EvalLua(L, "tostring(HandToolHands.onDraw == StubHandTool.originalHandsOnDraw)"), "true");
}

TEST_F(CompanionModTest, VrObjectGrabReportsItsStatusAndTakesOnOrOffAndNothingElse) {
    OBJECT_GRAB_START_WITH(StartOptions(), "ok");
    EXPECT_EQ(EvalLua(L, "runCommand('vrObjectGrab')"), "Object Grab is on. Usage: vrObjectGrab <on|off> (saved)");
    EXPECT_EQ(EvalLua(L, "runCommand('vrObjectGrab', 'off')"), "Object Grab set to: off (Saved)");
    EXPECT_EQ(EvalLua(L, "runCommand('vrObjectGrab', 'status')"), "Object Grab is off. Usage: vrObjectGrab <on|off> (saved)");
    EXPECT_EQ(EvalLua(L, "runCommand('vrObjectGrab', 'maybe')"), "Usage: vrObjectGrab <on|off>");
    EXPECT_EQ(EvalLua(L, "runCommand('vrObjectGrab', 'on')"), "Object Grab set to: on (Saved)");
    EXPECT_EQ(EvalLua(L, "VRCompanion.motionControllersEnabled"), "true") << "the Motion Controllers stay on";
}

TEST_F(CompanionModTest, VrObjectGrabIsSavedAcrossSessions) {
    std::string saved;
    {
        StartOptions options;
        const std::string xmlStubs = StubChunk("xml_settings");
        options.extraStubs = xmlStubs.c_str();
        OBJECT_GRAB_START_WITH(options, "ok");
        EXPECT_EQ(EvalLua(L, "VRCompanion.objectGrabEnabled"), "true") << "on by default";
        ASSERT_EQ(RunLuauChunk(L, "runCommand('vrObjectGrab', 'off')", "=off"), 0);
        saved = EvalLua(L, "savedXml['vrSettings.objectGrab']");
    }
    ASSERT_EQ(saved, "false") << "the setting is written to the settings file";

    lua_close(L);
    L = luaL_newstate();
    luaL_openlibs(L);
    lua_pushcclosure(L, &MockPrint, "print", 0);
    lua_setglobal(L, "print");
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_TRUE(bridge.Inject(L));
    ASSERT_EQ(LoadCompanionModChecked(L), 0);
    ASSERT_EQ(RunLuauChunk(L, StubChunk("console"), "=consoleStubs"), 0);
    ASSERT_EQ(RunLuauChunk(L, StubChunk("xml_settings"), "=xmlStubs"), 0);
    ASSERT_EQ(RunLuauChunk(L, "savedXml['vrSettings.objectGrab'] = false; VRCompanion:loadMap('x')", "=loadMapAgain"), 0);
    EXPECT_EQ(EvalLua(L, "VRCompanion.objectGrabEnabled"), "false");

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrObjectGrab', 'on')", "=on"), 0);
    EXPECT_EQ(EvalLua(L, "savedXml['vrSettings.objectGrab']"), "true");
}

}
#undef OBJECT_GRAB_START_WITH

}
