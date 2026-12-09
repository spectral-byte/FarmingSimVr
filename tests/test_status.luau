_G.g_currentModName = "FS25_VRCompanion"
_G.g_hudAnchorLeft = 0.0
_G.g_hudAnchorRight = 1.0
_G.g_hudAnchorBottom = 0.0
_G.g_hudAnchorTop = 1.0

loadCompanionMod()

local passed = 0
local failed = 0

local function test(name, fn)
    local ok, err = pcall(fn)
    if ok then
        passed = passed + 1
        print(string.format("  [PASS] %s", name))
    else
        failed = failed + 1
        print(string.format("  [FAIL] %s: %s", name, tostring(err)))
    end
end

local function newBridge(extra)
    local bridge = {
        version = "1.2.0.0",
        isReady = function() return true end,
        getRenderingMode = function() return "AFR" end,
        getFrameParity = function() return 0 end,
        getIpd = function() return 0.064 end,
    }
    for name, fn in pairs(extra or {}) do bridge[name] = fn end
    return bridge
end

local function installBridge(bridge)
    _G.VRBridge = bridge
    VRBridge = bridge
end

local function resetCompanion()
    VRCompanion.is2DViewActive = false
    VRCompanion.hudConvergenceDepth = VRCompanion.DEFAULT_HUD_DEPTH
    VRCompanion.menuDistance = VRCompanion.DEFAULT_MENU_DISTANCE
    VRCompanion.stereoDialogDepth = VRCompanion.DEFAULT_STEREO_DIALOG_DEPTH
    VRCompanion.seatOffsets = {}
    VRCompanion.renderingMode = VRCompanion.DEFAULT_RENDERING_MODE
    VRCompanion.renderingModeExplicit = false
    _G.g_currentMission = nil
end

local function makeVehicle(config, cams, index)
    local veh = { configFileName = config, spec_enterable = { cameras = cams, camIndex = index or 1 } }
    veh.getActiveCamera = function(self) return self.spec_enterable.cameras[self.spec_enterable.camIndex] end
    for _, cam in ipairs(cams) do cam.vehicle = veh end
    return veh
end

local function enter(veh)
    _G.g_currentMission = { controlledVehicle = veh }
end

local printed
local realPrint = print
local function status()
    printed = {}
    _G.print = function(...)
        local parts = {}
        for i = 1, select("#", ...) do parts[i] = tostring((select(i, ...))) end
        printed[#printed + 1] = table.concat(parts, "\t")
    end
    local ok, reply = pcall(VRCompanion.consoleCommandStatus, VRCompanion)
    _G.print = realPrint
    assert(ok, "vrStatus raised: " .. tostring(reply))
    assert(type(reply) == "string", "vrStatus returns its summary for the console")
    return reply
end

local function field(reply, label)
    for line in string.gmatch(reply, "[^\n]+") do
        local value = string.match(line, "^" .. label:gsub("%p", "%%%0") .. ": (.*)$")
        if value ~= nil then return value end
    end
    error(string.format("no '%s' line in:\n%s", label, reply))
end

realPrint("Running vrStatus Tests...")

test("OnFootTheSummaryListsEveryFieldOnePerLine", function()
    resetCompanion()
    installBridge(newBridge())
    local reply = status()
    assert(field(reply, "Companion Mod") == VRCompanion.VERSION, reply)
    assert(field(reply, "Injector") == "1.2.0.0", reply)
    assert(field(reply, "Stereo Presentation Mode") == "Alternate Frame Rendering (AFR)", reply)
    assert(field(reply, "2D Floating Window Mode") == "off", reply)
    assert(field(reply, "Camera") == "on foot", reply)
    assert(field(reply, "Seat Offset") == "none (only an in-cab camera has one)", reply)
    assert(field(reply, "HUD Depth") == "2.5 m", reply)
    assert(field(reply, "Menu Distance") == "1.5 m", reply)
    assert(field(reply, "Stereo Dialog depth") == "2.5 m", reply)
end)

test("TheSummaryGoesToTheLogLineByLineAsWellAsToTheConsole", function()
    resetCompanion()
    installBridge(newBridge())
    local reply = status()
    local lines = {}
    for line in string.gmatch(reply, "[^\n]+") do lines[#lines + 1] = line end
    assert(#lines >= 14, "one line per field: " .. reply)
    for _, line in ipairs(lines) do
        local found = false
        for _, logged in ipairs(printed) do
            if logged == "[FS25_VR] " .. line then found = true break end
        end
        assert(found, "not in the log: " .. line)
    end
end)

test("InACabTheSeatOffsetOfTheActiveCameraIsShown", function()
    resetCompanion()
    installBridge(newBridge())
    local cam = { isInside = true, cameraNode = 31 }
    local veh = makeVehicle("data/vehicles/make/status.xml", { cam })
    enter(veh)
    assert(field(status(), "Camera") == "in-cab")
    assert(field(status(), "Seat Offset") == "forward 0.000, up 0.000, right 0.000 m")
    VRCompanion:setSeatOffset(veh.configFileName, 1, 0.1, 0.2, -0.3)
    local reply = status()
    assert(field(reply, "Camera") == "in-cab", reply)
    assert(field(reply, "Seat Offset") == "forward 0.100, up 0.200, right -0.300 m", reply)
end)

test("AnOutsideCameraHasNoSeatOffset", function()
    resetCompanion()
    installBridge(newBridge())
    local cab = { isInside = true, cameraNode = 41 }
    local orbit = { isInside = false, cameraNode = 42 }
    local veh = makeVehicle("data/vehicles/make/outside.xml", { cab, orbit }, 2)
    VRCompanion:setSeatOffset(veh.configFileName, 1, 0.1, 0.2, 0.3)
    enter(veh)
    local reply = status()
    assert(field(reply, "Camera") == "Outside Camera", reply)
    assert(field(reply, "Seat Offset") == "none (only an in-cab camera has one)", reply)
end)

test("TheStatesOfTheModAreReportedAsTheyAre", function()
    resetCompanion()
    installBridge(newBridge({ getRenderingMode = function() return "SequentialDualPass" end }))
    VRCompanion.is2DViewActive = true
    VRCompanion.hudConvergenceDepth = 3.25
    VRCompanion.menuDistance = 2
    VRCompanion.stereoDialogDepth = 4
    local reply = status()
    assert(field(reply, "Stereo Presentation Mode") == "Sequential Dual-Pass", reply)
    assert(field(reply, "2D Floating Window Mode") == "on", reply)
    assert(field(reply, "HUD Depth") == "3.25 m", reply)
    assert(field(reply, "Menu Distance") == "2 m", reply)
    assert(field(reply, "Stereo Dialog depth") == "4 m", reply)
end)

test("PassThroughModeIsOffWhileTheInjectorHasASessionAndOnWhenItHasNone", function()
    resetCompanion()
    VRCompanion.handshakeComplete = true
    installBridge(newBridge())
    assert(field(status(), "Pass-Through Mode") == "off", status())
    installBridge(newBridge({ isReady = function() return false end }))
    assert(field(status(), "Pass-Through Mode") == "on", status())
    VRCompanion.handshakeComplete = false
    installBridge(newBridge())
end)

test("PassThroughModeReadsUnavailableWithNoInjector", function()
    resetCompanion()
    installBridge(nil)
    assert(field(status(), "Pass-Through Mode") == "unavailable", status())
    installBridge(newBridge())
end)

local UNAVAILABLE_LABELS = {
    "Upscaler", "Per-Eye Motion Vector Correction", "Auto-near estimate",
    "Interaction profile left", "Interaction profile right",
}

test("WithoutTheGettersTheUpscalerAndProfileFieldsReadUnavailable", function()
    resetCompanion()
    installBridge(newBridge())
    local reply = status()
    for _, label in ipairs(UNAVAILABLE_LABELS) do
        assert(field(reply, label) == "unavailable", label .. ": " .. field(reply, label))
    end
end)

test("WithNoInjectorAtAllTheSummaryStillPrintsAndSaysSo", function()
    resetCompanion()
    installBridge(nil)
    local reply = status()
    assert(field(reply, "Injector") == "not loaded", reply)
    assert(field(reply, "Stereo Presentation Mode") == "Sequential Dual-Pass", reply)
    for _, label in ipairs(UNAVAILABLE_LABELS) do
        assert(field(reply, label) == "unavailable", label)
    end
end)

test("AGetterThatRaisesOrReturnsNothingUsableReadsUnavailable", function()
    resetCompanion()
    installBridge(newBridge({
        getUpscalerStatus = function() error("boom") end,
        getInteractionProfiles = function() return nil end,
    }))
    local reply = status()
    for _, label in ipairs(UNAVAILABLE_LABELS) do
        assert(field(reply, label) == "unavailable", label)
    end
end)

test("StubbedGettersSupplyTheUpscalerAndProfileFields", function()
    resetCompanion()
    installBridge(newBridge({
        getUpscalerStatus = function()
            return { upscaler = "DLSS", mvCorrection = "active", autoNear = 0.12 }
        end,
        getInteractionProfiles = function()
            return {
                left = "/interaction_profiles/oculus/touch_controller",
                right = "/interaction_profiles/valve/index_controller",
            }
        end,
    }))
    local reply = status()
    assert(field(reply, "Upscaler") == "DLSS", reply)
    assert(field(reply, "Per-Eye Motion Vector Correction") == "active", reply)
    assert(field(reply, "Auto-near estimate") == "0.12 m", reply)
    assert(field(reply, "Interaction profile left") == "/interaction_profiles/oculus/touch_controller", reply)
    assert(field(reply, "Interaction profile right") == "/interaction_profiles/valve/index_controller", reply)
end)

test("ADisabledCorrectionNamesItsReasonAndAnUnboundHandReadsUnbound", function()
    resetCompanion()
    installBridge(newBridge({
        getUpscalerStatus = function()
            return { upscaler = "FSR3", mvCorrection = "disabled", mvCorrectionReason = "no depth buffer" }
        end,
        getInteractionProfiles = function() return { left = "", right = "/interaction_profiles/htc/vive_controller" } end,
    }))
    local reply = status()
    assert(field(reply, "Upscaler") == "FSR3", reply)
    assert(field(reply, "Per-Eye Motion Vector Correction") == "disabled (no depth buffer)", reply)
    assert(field(reply, "Auto-near estimate") == "n/a", reply)
    assert(field(reply, "Interaction profile left") == "unbound", reply)
    assert(field(reply, "Interaction profile right") == "/interaction_profiles/htc/vive_controller", reply)
end)

test("NoUpscalerSeenReportsNoneWithoutACorrectionState", function()
    resetCompanion()
    installBridge(newBridge({ getUpscalerStatus = function() return { upscaler = "none" } end }))
    local reply = status()
    assert(field(reply, "Upscaler") == "none", reply)
    assert(field(reply, "Per-Eye Motion Vector Correction") == "n/a", reply)
    assert(field(reply, "Auto-near estimate") == "n/a", reply)
end)

realPrint(string.format("Summary: %d passed, %d failed", passed, failed))
assert(failed == 0, string.format("%d tests failed in test_status.luau", failed))
