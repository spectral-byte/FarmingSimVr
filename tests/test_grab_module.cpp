#include "companion_mod_fixture.h"
#include <string>

namespace {

const char* kStubs = R"luau(
    local hands = {
        [0] = { tracked = true, grip = 0 },
        [1] = { tracked = true, grip = 0 },
    }
    _G.setGrip = function(hand, value, tracked)
        hands[hand].grip = value
        hands[hand].tracked = tracked ~= false
    end
    VRCompanion.getHandState = function(_, hand) return hands[hand] end

    _G.inUse = { [0] = true, [1] = true }
    VRCompanion.isHandInUse = function(_, hand) return _G.inUse[hand] end

    _G.taken = {}
    _G.takeAnswer = true
    VRCompanion.takeVirtualGamepadInput = function(_, hand, input)
        table.insert(_G.taken, hand .. ":" .. input)
        return _G.takeAnswer
    end

    _G.nodeAt = { x = 0, y = 0, z = 0, qx = 0, qy = 0, qz = 0, qw = 1 }
    _G.worldToLocal = function(_, x, y, z)
        local n = _G.nodeAt
        return VRCompanion.rotateVectorByQuaternion(-n.qx, -n.qy, -n.qz, n.qw, x - n.x, y - n.y, z - n.z)
    end
    _G.localToWorld = function(_, x, y, z)
        local n = _G.nodeAt
        local rx, ry, rz = VRCompanion.rotateVectorByQuaternion(n.qx, n.qy, n.qz, n.qw, x, y, z)
        return rx + n.x, ry + n.y, rz + n.z
    end
    _G.getWorldQuaternion = function()
        local n = _G.nodeAt
        return n.qx, n.qy, n.qz, n.qw
    end

    _G.grips = VRCompanion.Grab.newGrips()
    _G.update = function() VRCompanion.Grab.updateGrips(VRCompanion, _G.grips) end
    _G.isDown = function(hand) return _G.grips[hand].gripDown end
    _G.isPressed = function(hand) return _G.grips[hand].pressed end
)luau";

class GrabModuleTest : public CompanionModTest {
protected:
    void SetUp() override {
        CompanionModTest::SetUp();
        ASSERT_TRUE(bridge_.Inject(L));
        ASSERT_EQ(LoadCompanionModChecked(L), 0);
        ASSERT_EQ(RunLuauChunk(L, kStubs, "=grabModuleStubs"), 0);
    }

    void Squeeze(int hand, double value) {
        ASSERT_EQ(RunLuauChunk(L, "setGrip(" + std::to_string(hand) + ", " + std::to_string(value) + ") update()", "=squeeze"), 0);
    }

    bool Down(int hand) { return EvalLua(L, "isDown(" + std::to_string(hand) + ")") == "true"; }
    bool Pressed(int hand) { return EvalLua(L, "isPressed(" + std::to_string(hand) + ")") == "true"; }

    fs25vr::VRBridge bridge_{nullptr, nullptr};
};

}

TEST_F(GrabModuleTest, ASqueezeIsPressedOnceAtPointSixAndHeldDownUntilTheGripFallsBelowPointFour) {
    Squeeze(0, 0.5);
    EXPECT_FALSE(Down(0));
    EXPECT_FALSE(Pressed(0));

    Squeeze(0, 0.6);
    EXPECT_TRUE(Down(0));
    EXPECT_TRUE(Pressed(0));

    Squeeze(0, 0.6);
    EXPECT_TRUE(Down(0));
    EXPECT_FALSE(Pressed(0));

    Squeeze(0, 0.45);
    EXPECT_TRUE(Down(0));

    Squeeze(0, 0.39);
    EXPECT_FALSE(Down(0));
    EXPECT_FALSE(Pressed(0));
}

TEST_F(GrabModuleTest, EachHandsGripIsTrackedOnItsOwn) {
    Squeeze(0, 0.0);
    Squeeze(1, 0.0);
    Squeeze(1, 1.0);
    EXPECT_TRUE(Down(1));
    EXPECT_TRUE(Pressed(1));
    EXPECT_FALSE(Down(0));
    EXPECT_FALSE(Pressed(0));
}

TEST_F(GrabModuleTest, AGripAlreadySqueezedWhenTheHandIsFirstTrackedIsNotAPress) {
    ASSERT_EQ(RunLuauChunk(L, "setGrip(0, 1.0, false) update() setGrip(0, 1.0, true) update()", "=trackedWhileSqueezed"), 0);
    EXPECT_TRUE(Down(0));
    EXPECT_FALSE(Pressed(0));

    Squeeze(0, 0.0);
    Squeeze(0, 1.0);
    EXPECT_TRUE(Pressed(0));
}

TEST_F(GrabModuleTest, AHandThatLosesTrackingLetsGoAndNeedsAFreshSqueezeAfterwards) {
    Squeeze(0, 1.0);
    ASSERT_TRUE(Down(0));

    ASSERT_EQ(RunLuauChunk(L, "setGrip(0, 1.0, false) update()", "=lostTracking"), 0);
    EXPECT_FALSE(Down(0));

    ASSERT_EQ(RunLuauChunk(L, "setGrip(0, 1.0, true) update()", "=trackedAgain"), 0);
    EXPECT_TRUE(Down(0));
    EXPECT_FALSE(Pressed(0));
}

TEST_F(GrabModuleTest, ReservingTheGripAsksTheVirtualGamepadForThatHandsGripAndReportsWhetherItWasGranted) {
    EXPECT_EQ(EvalLua(L, "VRCompanion.Grab.reserveGrip(VRCompanion, 1)"), "true");
    EXPECT_EQ(EvalLua(L, "table.concat(_G.taken, ',')"), "1:grip");

    ASSERT_EQ(RunLuauChunk(L, "_G.takeAnswer = false", "=deny"), 0);
    EXPECT_EQ(EvalLua(L, "VRCompanion.Grab.reserveGrip(VRCompanion, 0)"), "false");
}

TEST_F(GrabModuleTest, OnlyAHandInUseWithItsGripLetGoIsAHoverCandidate) {
    EXPECT_EQ(EvalLua(L, "VRCompanion.Grab.isHoverCandidate(VRCompanion, 0, _G.grips)"), "true");

    Squeeze(0, 1.0);
    EXPECT_EQ(EvalLua(L, "VRCompanion.Grab.isHoverCandidate(VRCompanion, 0, _G.grips)"), "false");

    ASSERT_EQ(RunLuauChunk(L, "_G.inUse[1] = false", "=handAtRest"), 0);
    EXPECT_EQ(EvalLua(L, "VRCompanion.Grab.isHoverCandidate(VRCompanion, 1, _G.grips)"), "false");
}

TEST_F(GrabModuleTest, APinFollowsItsNodeWhenTheNodeMovesAndTurns) {
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        _G.pin = VRCompanion.Grab.pin(7, { x = 1, y = 0, z = 0, qx = 0, qy = 0, qz = 0, qw = 1 })
        local half = math.sqrt(0.5)
        _G.nodeAt = { x = 0, y = 2, z = 0, qx = 0, qy = half, qz = 0, qw = half }
        _G.px, _G.py, _G.pz = VRCompanion.Grab.pinInTheWorld(_G.pin)
    )luau", "=pinCarried"), 0);
    EXPECT_NEAR(std::stod(EvalLua(L, "_G.px")), 0.0, 1e-6);
    EXPECT_NEAR(std::stod(EvalLua(L, "_G.py")), 2.0, 1e-6);
    EXPECT_NEAR(std::stod(EvalLua(L, "_G.pz")), -1.0, 1e-6);
}

TEST_F(GrabModuleTest, AHandMoreThanThePullAwayDistanceFromItsPinnedPointIsPulledAway) {
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        _G.pin = VRCompanion.Grab.pin(7, { x = 0, y = 0, z = 0, qx = 0, qy = 0, qz = 0, qw = 1 })
        _G.nodeAt = { x = 0.5, y = 0, z = 0, qx = 0, qy = 0, qz = 0, qw = 1 }
    )luau", "=pinMoved"), 0);
    EXPECT_EQ(EvalLua(L, "VRCompanion.Grab.isPulledAway(_G.pin, { x = 0.5, y = 0.25, z = 0 }, 0.3)"), "false");
    EXPECT_EQ(EvalLua(L, "VRCompanion.Grab.isPulledAway(_G.pin, { x = 0.5, y = 0.35, z = 0 }, 0.3)"), "true");
    EXPECT_NEAR(std::stod(EvalLua(L, "VRCompanion.Grab.distanceToPin(_G.pin, { x = 0.5, y = 0.35, z = 0 })")), 0.35, 1e-6);
}

TEST_F(GrabModuleTest, ThereIsNoPullAwayWithoutAPinTheEngineCanCarry) {
    EXPECT_EQ(EvalLua(L, "VRCompanion.Grab.isPulledAway(nil, { x = 9, y = 9, z = 9 }, 0.3)"), "false");

    ASSERT_EQ(RunLuauChunk(L, R"luau(
        _G.pin = VRCompanion.Grab.pin(7, { x = 0, y = 0, z = 0, qx = 0, qy = 0, qz = 0, qw = 1 })
        _G.localToWorld = nil
    )luau", "=noEngineNodes"), 0);
    EXPECT_EQ(EvalLua(L, "VRCompanion.Grab.isPulledAway(_G.pin, { x = 9, y = 9, z = 9 }, 0.3)"), "false");
}

TEST_F(GrabModuleTest, AnAngleIsWrappedToMinusPiToPiAndAnyHoldingSaysWhetherEitherHandHolds) {
    EXPECT_NEAR(std::stod(EvalLua(L, "VRCompanion.Grab.wrapAngle(3 * math.pi / 2)")), -3.14159265358979 / 2, 1e-9);
    EXPECT_NEAR(std::stod(EvalLua(L, "VRCompanion.Grab.wrapAngle(-3 * math.pi / 2)")), 3.14159265358979 / 2, 1e-9);
    EXPECT_NEAR(std::stod(EvalLua(L, "VRCompanion.Grab.wrapAngle(0.25)")), 0.25, 1e-9);

    EXPECT_EQ(EvalLua(L, "VRCompanion.Grab.anyHolding({ [0] = { holding = false }, [1] = { holding = false } })"), "false");
    EXPECT_EQ(EvalLua(L, "VRCompanion.Grab.anyHolding({ [0] = { holding = false }, [1] = { holding = true } })"), "true");
}

TEST_F(GrabModuleTest, AskingAVehicleGivesTheAnswerAndNilWhenTheMethodIsMissingOrRaises) {
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        _G.vehicle = {
            answers = function(self, a, b) return self.base + a + b end,
            raises = function() error("broken") end,
            base = 10,
        }
    )luau", "=vehicle"), 0);
    EXPECT_EQ(EvalLua(L, "VRCompanion.Grab.askVehicle(_G.vehicle, 'answers', 1, 2)"), "13");
    EXPECT_EQ(EvalLua(L, "VRCompanion.Grab.askVehicle(_G.vehicle, 'raises')"), "nil");
    EXPECT_EQ(EvalLua(L, "VRCompanion.Grab.askVehicle(_G.vehicle, 'missing')"), "nil");
}

TEST_F(GrabModuleTest, AvailabilityIsReportedOnlyWhenItChangesAndKeptInTheState) {
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        _G.report = {}
        _G.printed = {}
        local realPrint = print
        print = function(text) table.insert(_G.printed, text) end
        VRCompanion.Grab.reportAvailability("Thing", _G.report, "a menu is open")
        VRCompanion.Grab.reportAvailability("Thing", _G.report, "a menu is open")
        VRCompanion.Grab.reportAvailability("Thing", _G.report, nil)
        print = realPrint
    )luau", "=reports"), 0);
    EXPECT_EQ(EvalLua(L, "#_G.printed"), "2");
    EXPECT_EQ(EvalLua(L, "_G.printed[1]"), "[FS25_VR] Thing: unavailable (a menu is open)");
    EXPECT_EQ(EvalLua(L, "_G.printed[2]"), "[FS25_VR] Thing: available");
    EXPECT_EQ(EvalLua(L, "_G.report.reason"), "nil");
}

TEST_F(GrabModuleTest, AnOnOffSettingIsReadFromABooleanOrAStringAndNilWhenAbsent) {
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        _G.stored = {}
        _G.xml = {
            getBool = function(_, key) local v = _G.stored[key]; if type(v) == "boolean" then return v end return nil end,
            getString = function(_, key) local v = _G.stored[key]; if type(v) == "string" then return v end return nil end,
            setBool = function(_, key, value) _G.stored[key] = value end,
        }
    )luau", "=xml"), 0);
    EXPECT_EQ(EvalLua(L, "VRCompanion.Grab.readOnOffSetting(0, _G.xml, 'k')"), "nil");
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion.Grab.writeOnOffSetting(0, _G.xml, 'k', false)", "=write"), 0);
    EXPECT_EQ(EvalLua(L, "VRCompanion.Grab.readOnOffSetting(0, _G.xml, 'k')"), "false");
    ASSERT_EQ(RunLuauChunk(L, "_G.stored.k = 'on'", "=asString"), 0);
    EXPECT_EQ(EvalLua(L, "VRCompanion.Grab.readOnOffSetting(0, _G.xml, 'k')"), "true");
}
