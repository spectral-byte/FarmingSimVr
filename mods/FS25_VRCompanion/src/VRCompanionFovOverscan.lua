VRCompanion = VRCompanion or {}

VRCompanion.DEFAULT_FOV_OVERSCAN = 0
VRCompanion.MIN_FOV_OVERSCAN = 0
VRCompanion.MAX_FOV_OVERSCAN = 20
VRCompanion.fovOverscan = VRCompanion.DEFAULT_FOV_OVERSCAN

local renderedFovProjection = {}

local function describeRenderedFov()
    if type(VRBridge) ~= "table" or type(VRBridge.getEyeProjection) ~= "function" then return nil end
    local ok, projection = pcall(VRBridge.getEyeProjection, 0, renderedFovProjection)
    if not ok or type(projection) ~= "table" or projection.isValid ~= true then return nil end
    if type(projection.fovY) ~= "number" or type(projection.fovX) ~= "number" then return nil end
    return string.format("Rendered FOV %.1f x %.1f degrees (vertical x horizontal).", math.deg(projection.fovY), math.deg(projection.fovX))
end

VRCompanion.registerNumericSetting({
    name = "FovOverscan",
    field = "fovOverscan",
    default = VRCompanion.DEFAULT_FOV_OVERSCAN,
    min = VRCompanion.MIN_FOV_OVERSCAN,
    max = VRCompanion.MAX_FOV_OVERSCAN,
    key = "vrSettings.fovOverscan",
    bridgeSetter = "setFovOverscan",
    label = "FOV Overscan",
    usage = "Usage: vrFovOverscan [0-20] (saved, 0 by default)",
    describe = function(percent) return string.format("%g%%", percent) end,
    afterSet = function(self)
        if not self.is2DViewActive then
            self:repositionAllHudDisplays()
        end
    end,
    statusExtra = describeRenderedFov,
    consoleCommand = { name = "vrFovOverscan", description = "Widen the field of view the eyes are rendered with, in percent, to hide black edges during head movement (saved; 0 by default; a higher value softens the picture): vrFovOverscan [0-20]", method = "consoleCommandSetFovOverscan" },
})
