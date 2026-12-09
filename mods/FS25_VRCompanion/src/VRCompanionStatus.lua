VRCompanion = VRCompanion or {}

local UNAVAILABLE = "unavailable"
local NOT_APPLICABLE = "n/a"

local function bridge()
    local b = VRBridge or (_G and _G.VRBridge)
    if type(b) == "table" then return b end
    return nil
end

local function callGetter(name)
    local b = bridge()
    if b == nil or type(b[name]) ~= "function" then return nil end
    local ok, result = pcall(b[name])
    if ok and type(result) == "table" then return result end
    return nil
end

local function metres(value)
    return string.format("%g m", value)
end

local function upscalerLines()
    local status = callGetter("getUpscalerStatus")
    if status == nil then
        return {
            { "Upscaler", UNAVAILABLE },
            { "Per-Eye Motion Vector Correction", UNAVAILABLE },
            { "Auto-near estimate", UNAVAILABLE },
        }
    end
    local correction = NOT_APPLICABLE
    if type(status.mvCorrection) == "string" and status.mvCorrection ~= "" then
        correction = status.mvCorrection
        if type(status.mvCorrectionReason) == "string" and status.mvCorrectionReason ~= "" then
            correction = string.format("%s (%s)", correction, status.mvCorrectionReason)
        end
    end
    return {
        { "Upscaler", type(status.upscaler) == "string" and status.upscaler ~= "" and status.upscaler or NOT_APPLICABLE },
        { "Per-Eye Motion Vector Correction", correction },
        { "Auto-near estimate", VRCompanion.isFiniteNumber(status.autoNear) and metres(status.autoNear) or NOT_APPLICABLE },
    }
end

local function profileText(path)
    if type(path) == "string" and path ~= "" then return path end
    return "unbound"
end

local function interactionProfileLines()
    local profiles = callGetter("getInteractionProfiles")
    if profiles == nil then
        return {
            { "Interaction profile left", UNAVAILABLE },
            { "Interaction profile right", UNAVAILABLE },
        }
    end
    return {
        { "Interaction profile left", profileText(profiles.left) },
        { "Interaction profile right", profileText(profiles.right) },
    }
end

local function injectorVersion()
    local b = bridge()
    if b == nil then return "not loaded" end
    return tostring(b.version or "unknown")
end

local function presentationModeText(self)
    if self:getRenderingMode() == self.RENDERING_MODE_SEQUENTIAL_DUAL_PASS then return "Sequential Dual-Pass" end
    return "Alternate Frame Rendering (AFR)"
end

local function passThroughText(self)
    if bridge() == nil then return UNAVAILABLE end
    return self:isPassThroughMode() and "on" or "off"
end

local function describeCamera(self)
    local vehicle = self:getControlledVehicle()
    if vehicle == nil then
        return "on foot", nil
    end
    local cam = self:getVehicleActiveCamera(vehicle)
    if type(cam) ~= "table" or not cam.isInside then
        return "Outside Camera", nil
    end
    local model, index = self:getSeatOffsetTarget(cam)
    if model == nil then return "in-cab", nil end
    local forward, up, right = self:getSeatOffset(model, index)
    return "in-cab", string.format("forward %.3f, up %.3f, right %.3f m", forward, up, right)
end

function VRCompanion:describeStatus()
    local camera, seatOffset = describeCamera(self)
    local lines = {
        { "Companion Mod", self.VERSION },
        { "Injector", injectorVersion() },
        { "Stereo Presentation Mode", presentationModeText(self) },
        { "Pass-Through Mode", passThroughText(self) },
        { "2D Floating Window Mode", self.is2DViewActive == true and "on" or "off" },
        { "Camera", camera },
        { "Seat Offset", seatOffset or "none (only an in-cab camera has one)" },
        { "HUD Depth", metres(self.hudConvergenceDepth or self.DEFAULT_HUD_DEPTH) },
        { "Menu Distance", metres(self.menuDistance or self.DEFAULT_MENU_DISTANCE) },
        { "Stereo Dialog depth", metres(self.stereoDialogDepth or self.DEFAULT_STEREO_DIALOG_DEPTH) },
    }
    for _, line in ipairs(upscalerLines()) do lines[#lines + 1] = line end
    for _, line in ipairs(interactionProfileLines()) do lines[#lines + 1] = line end
    local text = {}
    for i, line in ipairs(lines) do text[i] = string.format("%s: %s", line[1], line[2]) end
    return text
end

function VRCompanion:consoleCommandStatus()
    local lines = self:describeStatus()
    for _, line in ipairs(lines) do
        print("[FS25_VR] " .. line)
    end
    return table.concat(lines, "\n")
end

VRCompanion:registerSubsystem("status", {
    consoleCommands = {
        { name = "vrStatus", description = "Print a summary of the VR state, ready to paste into a bug report: versions, Stereo Presentation Mode, Pass-Through Mode, 2D Floating Window Mode, camera and Seat Offset, HUD, menu and dialog depths, upscaler and controller interaction profiles: vrStatus", method = "consoleCommandStatus" },
    },
})
