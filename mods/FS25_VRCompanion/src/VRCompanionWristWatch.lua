VRCompanion = VRCompanion or {}

VRCompanion.modDirectory = VRCompanion.modDirectory or g_currentModDirectory or ""
VRCompanion.WRIST_WATCH_MODEL = "models/WristWatch.i3d"
VRCompanion.WRIST_WATCH_FONT = "DIGIT"
VRCompanion.WRIST_WATCH_TEXT_SIZE = 0.006
VRCompanion.WRIST_WATCH_TEXT_COLOR = { 0.85, 0.95, 0.9 }
VRCompanion.WRIST_WATCH_TEXT_EMISSIVE = 0.6
VRCompanion.WRIST_WATCH_LINE_CHARACTERS = 10
VRCompanion.WRIST_WATCH_LINE_COUNT = 3

local function mirroredAcrossX(left)
    return {
        rotation = { x = left.rotation.x, y = -left.rotation.y, z = -left.rotation.z, w = left.rotation.w },
        position = { x = -left.position.x, y = left.position.y, z = left.position.z },
    }
end

local LEFT_WRIST_PLACEMENT = {
    rotation = { x = 0.5, y = -0.5, z = -0.5, w = 0.5 },
    position = { x = -0.03025, y = 0.099, z = -0.0025 },
}
VRCompanion.WRIST_WATCH_PLACEMENT = {
    left = LEFT_WRIST_PLACEMENT,
    right = mirroredAcrossX(LEFT_WRIST_PLACEMENT),
}

VRCompanion.DEFAULT_WRIST_WATCH_ENABLED = true
VRCompanion.wristWatchEnabled = true

local HAND_NAMES = { [0] = "left", [1] = "right" }
local SETTING_KEY_ENABLED = "vrSettings.wristWatch"

local function newState()
    return {
        modelTried = false,
        failure = nil,
        fileRoot = nil,
        template = nil,
        root = nil,
        lines = {},
        hand = nil,
        fontLogged = false,
        hidden = false,
        hour = nil,
        minute = nil,
        money = nil,
    }
end

local state = newState()

local engine = VRCompanion.getEngineGlobal
local nodeExists = VRCompanion.nodeExists

local function deleteNode(node)
    local deleteFn = engine("delete")
    if not nodeExists(node) or type(deleteFn) ~= "function" then return end
    pcall(deleteFn, node)
end

local function findNode(node, name)
    local getName, getNumOfChildren, getChildAt = engine("getName"), engine("getNumOfChildren"), engine("getChildAt")
    if getName(node) == name then return node end
    for index = 0, getNumOfChildren(node) - 1 do
        local found = findNode(getChildAt(node, index), name)
        if found ~= nil then return found end
    end
    return nil
end

local function fail(reason)
    state.failure = reason
    print("[FS25_VR] Wrist Watch: " .. reason)
end

local function loadModel(self)
    state.modelTried = true
    for _, name in ipairs({ "loadI3DFile", "clone", "link", "getParent", "getChildAt", "getName", "getNumOfChildren",
                            "setTranslation", "setQuaternion", "delete" }) do
        if type(engine(name)) ~= "function" then return fail(name .. " is not available") end
    end
    local path = (self.modDirectory or "") .. self.WRIST_WATCH_MODEL
    local fileExists = engine("fileExists")
    if type(fileExists) == "function" and not fileExists(path) then return fail("the model file is missing: " .. path) end
    local ok, root, failedReason = pcall(engine("loadI3DFile"), path, false, false)
    if not ok then return fail("loading " .. path .. " raised: " .. tostring(root)) end
    if root == nil or root == 0 then
        return fail(string.format("%s failed to load (reason %s)", path, tostring(failedReason)))
    end
    state.fileRoot = root
    local template = engine("getChildAt")(root, 0)
    if template == nil or template == 0 then return fail(path .. " holds no watch node") end
    state.template = template
end

local function fontMaterial(self)
    local manager = engine("g_materialManager")
    if type(manager) == "table" and type(manager.getFontMaterial) == "function" then
        return manager:getFontMaterial(self.WRIST_WATCH_FONT)
    end
    return nil
end

local function buildLines(self, root, font)
    local characterLine, renderText = engine("CharacterLine"), engine("RenderText")
    if type(characterLine) ~= "table" then error("CharacterLine is not available") end
    if type(renderText) ~= "table" then error("RenderText is not available") end
    for index = 1, self.WRIST_WATCH_LINE_COUNT do
        local node = findNode(root, "textLine" .. index)
        if node == nil then error("the model has no textLine" .. index) end
        local line = characterLine.new(node, font, self.WRIST_WATCH_LINE_CHARACTERS)
        line:setSizeAndScale(self.WRIST_WATCH_TEXT_SIZE, 1, 1)
        line:setTextAlignment(renderText.ALIGN_CENTER)
        line:setTextVerticalAlignment(renderText.VERTICAL_ALIGN_MIDDLE)
        line:setColor(self.WRIST_WATCH_TEXT_COLOR, nil, self.WRIST_WATCH_TEXT_EMISSIVE)
        state.lines[index] = { line = line, text = "" }
    end
end

local function buildWatch(self)
    local font = fontMaterial(self)
    if font == nil then
        if not state.fontLogged then
            state.fontLogged = true
            print("[FS25_VR] Wrist Watch: the font " .. self.WRIST_WATCH_FONT .. " is not available (yet), so there is no watch")
        end
        return false
    end
    local root = engine("clone")(state.template, false, false)
    if root == nil or root == 0 then
        fail("cloning the watch node failed")
        return false
    end
    state.root = root
    state.lines = {}
    state.hand = nil
    state.hour, state.minute, state.money = nil, nil, nil
    local ok, err = pcall(buildLines, self, root, font)
    if not ok then
        deleteNode(root)
        state.root = nil
        state.lines = {}
        fail("building the face raised: " .. tostring(err))
        return false
    end
    return true
end

local function writeLine(index, text)
    local entry = state.lines[index]
    if entry == nil or entry.text == text then return end
    entry.text = text
    entry.line:setText(text)
end

local function wear(self, hand, holder)
    local placement = self.WRIST_WATCH_PLACEMENT[HAND_NAMES[hand]]
    local root = state.root
    if state.hidden then
        state.hidden = false
        local setVisibility = engine("setVisibility")
        if type(setVisibility) == "function" then setVisibility(root, true) end
    end
    engine("link")(holder, root)
    engine("setTranslation")(root, placement.position.x, placement.position.y, placement.position.z)
    engine("setQuaternion")(root, placement.rotation.x, placement.rotation.y, placement.rotation.z, placement.rotation.w)
    state.hand = hand
end

local function writeTime()
    local mission = engine("g_currentMission")
    local environment = type(mission) == "table" and mission.environment or nil
    if type(environment) ~= "table" then return end
    local hour, minute = environment.currentHour, environment.currentMinute
    if type(hour) ~= "number" or type(minute) ~= "number" then return end
    hour, minute = math.floor(hour), math.floor(minute)
    if hour == state.hour and minute == state.minute then return end
    state.hour, state.minute = hour, minute
    writeLine(1, string.format("%02d:%02d", hour, minute))
end

local function currentBalance()
    local mission = engine("g_currentMission")
    local farmManager, farmClass = engine("g_farmManager"), engine("FarmManager")
    if type(mission) ~= "table" or type(mission.getFarmId) ~= "function" then return nil end
    if type(farmManager) ~= "table" or type(farmManager.getFarmById) ~= "function" then return nil end
    local farmId = mission:getFarmId()
    if farmId == nil or (type(farmClass) == "table" and farmId == farmClass.SPECTATOR_FARM_ID) then return nil end
    local farm = farmManager:getFarmById(farmId)
    if type(farm) ~= "table" or type(farm.getBalance) ~= "function" then return nil end
    local balance = farm:getBalance()
    if type(balance) ~= "number" or balance ~= balance then return nil end
    return balance
end

local function drawableNumber(i18n, value, decimals)
    return (i18n:formatMoney(value, decimals, false):gsub("[^%d%.,]", ""))
end

local function moneyText(self, i18n, balance)
    local whole = math.floor(math.abs(balance) + 0.5)
    local sign = (balance < 0 and whole > 0) and "-" or ""
    local text = sign .. drawableNumber(i18n, whole, 0)
    if #text <= self.WRIST_WATCH_LINE_CHARACTERS then return text end
    return sign .. drawableNumber(i18n, whole / 1000000, 2) .. "M"
end

local function writeMoney(self)
    local balance = currentBalance()
    if balance == nil or balance == state.money then return end
    local i18n = engine("g_i18n")
    if type(i18n) ~= "table" or type(i18n.formatMoney) ~= "function" then return end
    state.money = balance
    writeLine(2, moneyText(self, i18n, balance))
end

local function clearMoney()
    if state.money == nil then return end
    state.money = nil
    writeLine(2, "")
end

local function hideWatch()
    if state.hidden then return end
    state.hidden = true
    state.hand = nil
    local root = state.root
    if not nodeExists(root) then return end
    local setVisibility, unlink = engine("setVisibility"), engine("unlink")
    if type(setVisibility) == "function" then setVisibility(root, false) end
    if type(unlink) == "function" then unlink(root) end
end

function VRCompanion:updateWristWatch(dt)
    if state.template == nil or state.failure ~= nil then return end
    if self.wristWatchEnabled == false then return hideWatch() end
    local hand = 1 - self:getToolHand()
    local holder = self:getVirtualHandHolder(hand)
    if holder == nil then return end
    if not nodeExists(state.root) and not buildWatch(self) then return end
    if hand ~= state.hand or engine("getParent")(state.root) ~= holder then wear(self, hand, holder) end
    writeTime()
    if self:getControlledVehicle() ~= nil then clearMoney() else writeMoney(self) end
end

function VRCompanion:loadWristWatch()
    state = newState()
    loadModel(self)
end

function VRCompanion:resetWristWatch()
    deleteNode(state.root)
    deleteNode(state.fileRoot)
    state = newState()
end

function VRCompanion:setWristWatchEnabled(enabled, save)
    self.wristWatchEnabled = (enabled ~= false)
    self:updateWristWatch(0)
    if save then
        self:saveConfiguration()
    end
end

function VRCompanion:saveWristWatchSetting(xmlFile, xml)
    VRCompanion.Grab.writeOnOffSetting(xmlFile, xml, SETTING_KEY_ENABLED, self.wristWatchEnabled ~= false)
end

function VRCompanion:loadWristWatchSetting(xmlFile, xml)
    local loaded = VRCompanion.Grab.readOnOffSetting(xmlFile, xml, SETTING_KEY_ENABLED)
    if loaded ~= nil then
        self.wristWatchEnabled = loaded
    end
end

local USAGE = "vrWristWatch <on|off>"

function VRCompanion:describeWristWatch()
    local enabled = self.wristWatchEnabled ~= false
    local parts = {
        string.format("Wrist Watch is %s.", enabled and "on" or "off"),
        string.format("%s the %s wrist.", enabled and "Worn on" or "It would be worn on", HAND_NAMES[1 - self:getToolHand()] or "left"),
    }
    for index = 1, self.WRIST_WATCH_LINE_COUNT do
        local entry = state.lines[index]
        parts[#parts + 1] = string.format("Line %d: \"%s\".", index, entry ~= nil and entry.text or "")
    end
    parts[#parts + 1] = "Usage: " .. USAGE .. " (saved)"
    return table.concat(parts, " ")
end

function VRCompanion:consoleCommandSetWristWatch(arg)
    if arg == nil or arg == "" or string.lower(tostring(arg)) == "status" then
        return self:describeWristWatch()
    end
    local enabled = VRCompanion.parseOnOffArgument(arg)
    if enabled == nil then
        return "Usage: " .. USAGE
    end
    self:setWristWatchEnabled(enabled, true)
    local mission = engine("g_currentMission")
    if type(mission) == "table" and type(mission.showBlinkingWarning) == "function" then
        pcall(function()
            mission:showBlinkingWarning(
                VRCompanion.formatLocalisedText("vrWristWatch_set", "VR Wrist Watch: %s (Saved)", VRCompanion.onOffText(enabled)), 2500)
        end)
    end
    print(string.format("[FS25_VR] Wrist Watch set to: %s", enabled and "on" or "off"))
    return string.format("Wrist Watch set to: %s (Saved)", enabled and "on" or "off")
end

VRCompanion:registerSubsystem("wristWatch", {
    mapLoad = function(self) self:loadWristWatch() end,
    mapUnload = function(self) self:resetWristWatch() end,
    update = function(self, dt) self:updateWristWatch(dt) end,
    saveSettings = function(self, xmlFile, xml) self:saveWristWatchSetting(xmlFile, xml) end,
    loadSettings = function(self, xmlFile, xml) self:loadWristWatchSetting(xmlFile, xml) end,
    resetSettings = function(self) self.wristWatchEnabled = self.DEFAULT_WRIST_WATCH_ENABLED end,
    consoleCommands = {
        { name = "vrWristWatch", description = "Turn the Wrist Watch, a watch on the wrist of your Hand that does not hold the tools, on or off (saved); without an argument report whether it is on, its wrist and the text of each line: vrWristWatch [on|off]", method = "consoleCommandSetWristWatch" },
    },
})
