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
        fuelType = nil,
        fuelPercent = nil,
        fillType = nil,
        fillPercent = nil,
        logged = {},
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
    state.fuelType, state.fuelPercent = nil, nil
    state.fillType, state.fillPercent = nil, nil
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

local FUEL_FILL_TYPE_NAMES = { "DIESEL", "ELECTRICCHARGE", "METHANE" }

local function logOnce(key, err)
    if state.logged[key] then return end
    state.logged[key] = true
    print("[FS25_VR] Wrist Watch: reading the " .. key .. " raised: " .. tostring(err))
end

local function percentOf(level, capacity)
    if type(level) ~= "number" or type(capacity) ~= "number" or capacity <= 0 then return nil end
    local percent = math.floor(level * 100 / capacity + 0.5)
    if percent < 0 then return 0 end
    if percent > 100 then return 100 end
    return percent
end

local TRANSLITERATION = {
    ["\195\164"] = "ae", ["\195\132"] = "Ae", ["\195\182"] = "oe", ["\195\150"] = "Oe",
    ["\195\188"] = "ue", ["\195\156"] = "Ue", ["\195\159"] = "ss", ["\225\186\158"] = "SS",
    ["\195\166"] = "ae", ["\195\134"] = "AE", ["\197\147"] = "oe", ["\197\146"] = "OE",
}

local function transliterateAs(plain, leadByte, codes)
    for _, code in ipairs(codes) do TRANSLITERATION[string.char(leadByte, code)] = plain end
end

transliterateAs("a", 195, { 160, 161, 162, 163, 165 })
transliterateAs("A", 195, { 128, 129, 130, 131, 133 })
transliterateAs("c", 195, { 167 })
transliterateAs("C", 195, { 135 })
transliterateAs("e", 195, { 168, 169, 170, 171 })
transliterateAs("E", 195, { 136, 137, 138, 139 })
transliterateAs("i", 195, { 172, 173, 174, 175 })
transliterateAs("I", 195, { 140, 141, 142, 143 })
transliterateAs("n", 195, { 177 })
transliterateAs("N", 195, { 145 })
transliterateAs("o", 195, { 178, 179, 180, 181, 184 })
transliterateAs("O", 195, { 146, 147, 148, 149, 152 })
transliterateAs("u", 195, { 185, 186, 187 })
transliterateAs("U", 195, { 153, 154, 155 })
transliterateAs("y", 195, { 189, 191 })
transliterateAs("Y", 195, { 157 })

local function transliteratedSequence(sequence)
    return TRANSLITERATION[sequence] or ""
end

local function drawable(title)
    return (title:gsub("[\128-\255][\128-\191]*", transliteratedSequence))
end

local function lineText(self, typeIndex, percent)
    local suffix = string.format("%d%%", percent)
    local manager = engine("g_fillTypeManager")
    local title = typeIndex and type(manager) == "table" and manager:getFillTypeTitleByIndex(typeIndex) or nil
    if type(title) ~= "string" then return suffix end
    local room = self.WRIST_WATCH_LINE_CHARACTERS - #suffix - 1
    title = drawable(title):sub(1, room):gsub("%s+$", "")
    if title == "" then return suffix end
    return title .. " " .. suffix
end

local function readFuel(vehicle)
    local fillType = engine("FillType")
    if type(fillType) ~= "table" or type(vehicle.getConsumerFillUnitIndex) ~= "function" then return nil end
    for index = 1, #FUEL_FILL_TYPE_NAMES do
        local typeIndex = fillType[FUEL_FILL_TYPE_NAMES[index]]
        if typeIndex ~= nil then
            local unit = vehicle:getConsumerFillUnitIndex(typeIndex)
            if unit ~= nil then
                return typeIndex, vehicle:getFillUnitFillLevel(unit), vehicle:getFillUnitCapacity(unit)
            end
        end
    end
    return nil
end

local function writeFuel(self, vehicle)
    local ok, typeIndex, level, capacity = pcall(readFuel, vehicle)
    if not ok then return logOnce("fuel", typeIndex) end
    local percent = typeIndex and percentOf(level, capacity)
    if not percent then typeIndex, percent = false, false end
    if typeIndex == state.fuelType and percent == state.fuelPercent then return end
    local text = ""
    if percent then
        local built, result = pcall(lineText, self, typeIndex, percent)
        if not built then return logOnce("fuel", result) end
        text = result
    end
    state.fuelType, state.fuelPercent = typeIndex, percent
    writeLine(2, text)
end

local fillCollector = { vehicle = nil, found = false, fillType = false, fillLevel = 0, capacity = 0 }

local function isConsumedBy(vehicle, fillType)
    return type(vehicle.getConsumerFillUnitIndex) == "function" and vehicle:getConsumerFillUnitIndex(fillType) ~= nil
end

function fillCollector:addFillLevel(fillType, fillLevel, capacity)
    if self.found or type(fillLevel) ~= "number" or type(capacity) ~= "number" or capacity <= 0 then return end
    local unknown = fillType == nil or fillType == engine("FillType").UNKNOWN
    if not unknown and isConsumedBy(self.vehicle, fillType) then return end
    self.found = true
    self.fillType = not unknown and fillType
    self.fillLevel, self.capacity = fillLevel, capacity
end

local function readFillLevels(vehicle)
    fillCollector.vehicle, fillCollector.found, fillCollector.fillType = vehicle, false, false
    if type(vehicle.getFillLevelInformation) == "function" and type(engine("FillType")) == "table" then
        vehicle:getFillLevelInformation(fillCollector)
    end
end

local function writeMainFillLevel(self, vehicle)
    local ok, err = pcall(readFillLevels, vehicle)
    fillCollector.vehicle = nil
    if not ok then return logOnce("fill level", err) end
    local typeIndex, percent = false, false
    if fillCollector.found then
        percent = percentOf(fillCollector.fillLevel, fillCollector.capacity) or false
        if percent then typeIndex = fillCollector.fillType end
    end
    if typeIndex == state.fillType and percent == state.fillPercent then return end
    local text = ""
    if percent then
        local built, result = pcall(lineText, self, typeIndex, percent)
        if not built then return logOnce("fill level", result) end
        text = result
    end
    state.fillType, state.fillPercent = typeIndex, percent
    writeLine(3, text)
end

local function writeVehicle(self, vehicle)
    if state.money ~= nil then
        state.money = nil
        writeLine(2, "")
    end
    writeFuel(self, vehicle)
    writeMainFillLevel(self, vehicle)
end

local function leaveVehicle()
    if state.fuelType == nil and state.fillType == nil then return end
    state.money = nil
    state.fuelType, state.fuelPercent = nil, nil
    state.fillType, state.fillPercent = nil, nil
    writeLine(2, "")
    writeLine(3, "")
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
    local vehicle = self:getControlledVehicle()
    if vehicle ~= nil then
        writeVehicle(self, vehicle)
    else
        leaveVehicle()
        writeMoney(self)
    end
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
