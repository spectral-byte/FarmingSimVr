VRCompanion = VRCompanion or {}

VRCompanion.modDirectory = VRCompanion.modDirectory or g_currentModDirectory or ""
VRCompanion.WRIST_WATCH_MODEL = "models/WristWatch.i3d"
VRCompanion.WRIST_WATCH_FONT = "DIGIT"
VRCompanion.WRIST_WATCH_TEXT_SIZE = 0.005
VRCompanion.WRIST_WATCH_TEXT_COLOR = { 0.85, 0.95, 0.9 }
VRCompanion.WRIST_WATCH_TEXT_EMISSIVE = 0.6
VRCompanion.WRIST_WATCH_LINE_CHARACTERS = 12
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

VRCompanion.DEFAULT_WRIST_WATCH_WRIST = "left"
VRCompanion.wristWatchWrist = VRCompanion.DEFAULT_WRIST_WATCH_WRIST

local SETTING_KEY_WRIST = "vrSettings.wristWatch"
local CONSOLE_USAGE = "vrWristWatch <off|left|right>"
local WRIST_HANDS = { left = 0, right = 1 }
local WRISTS = { off = "off", left = "left", right = "right" }
local SAVED_WRISTS = { off = "off", left = "left", right = "right", ["false"] = "off", ["true"] = VRCompanion.DEFAULT_WRIST_WATCH_WRIST }

local function newReadings()
    return { inVehicle = false, time = {}, money = {}, fuel = {}, fill = { percents = {} } }
end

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
        readings = newReadings(),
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
    state.readings = newReadings()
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

local function wristHand(self)
    return WRIST_HANDS[self.wristWatchWrist]
end

local function wearOnWrist(self, hand, holder)
    local placement = self.WRIST_WATCH_PLACEMENT[VRCompanion.Grab.HAND_NAMES[hand]]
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

local function logOnce(key, err)
    if state.logged[key] then return end
    state.logged[key] = true
    print("[FS25_VR] Wrist Watch: reading the " .. key .. " raised: " .. tostring(err))
end

local function readTimeScale(mission)
    if type(mission.getEffectiveTimeScale) ~= "function" then return false end
    local ok, scale = pcall(mission.getEffectiveTimeScale, mission)
    if not ok then
        logOnce("time scale", scale)
        return false
    end
    if type(scale) ~= "number" or scale ~= scale or scale < 0 then return false end
    return scale
end

local function timeText(self, hour, minute, scale)
    local clock = string.format("%02d:%02d", hour, minute)
    if not scale then return clock end
    local multiplier = scale == math.floor(scale) and string.format("x%d", scale) or string.format("x%.1f", scale)
    local room = self.WRIST_WATCH_LINE_CHARACTERS - #clock
    if #multiplier < room then return clock .. " " .. multiplier end
    if #multiplier == room then return clock .. multiplier end
    return clock
end

local function writeTime(self)
    local mission = engine("g_currentMission")
    local environment = type(mission) == "table" and mission.environment or nil
    if type(environment) ~= "table" then return end
    local hour, minute = environment.currentHour, environment.currentMinute
    if type(hour) ~= "number" or type(minute) ~= "number" then return end
    hour, minute = math.floor(hour), math.floor(minute)
    local scale = readTimeScale(mission)
    local reading = state.readings.time
    if hour == reading.hour and minute == reading.minute and scale == reading.scale then return end
    reading.hour, reading.minute, reading.scale = hour, minute, scale
    writeLine(1, timeText(self, hour, minute, scale))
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

local function formattedNumber(i18n, value, decimals)
    local text = i18n:formatMoney(value, decimals, false)
    text = text:gsub("\194\160", " "):gsub("\226\128\175", " "):gsub("[^%d%.,%s]", "")
    return (text:match("^%s*(.-)%s*$"))
end

local function moneyText(self, i18n, balance)
    local whole = math.floor(math.abs(balance) + 0.5)
    local sign = (balance < 0 and whole > 0) and "-" or ""
    local text = sign .. formattedNumber(i18n, whole, 0)
    if #text <= self.WRIST_WATCH_LINE_CHARACTERS then return text end
    return sign .. formattedNumber(i18n, whole / 1000000, 2) .. "M"
end

local function readMoney(self)
    local balance = currentBalance()
    if balance == nil or balance == state.readings.money.balance then return nil end
    local i18n = engine("g_i18n")
    if type(i18n) ~= "table" or type(i18n.formatMoney) ~= "function" then return nil end
    return balance, moneyText(self, i18n, balance)
end

local function writeMoney(self)
    local ok, balance, text = pcall(readMoney, self)
    if not ok then return logOnce("money", balance) end
    if balance == nil then return end
    state.readings.money.balance = balance
    writeLine(2, text)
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

local function drawableLetters(title)
    return (title:gsub("[\128-\255][\128-\191]*", transliteratedSequence))
end

local function fillLineText(self, typeIndex, percent)
    local suffix = string.format("%d%%", percent)
    local manager = engine("g_fillTypeManager")
    local title = typeIndex and type(manager) == "table" and manager:getFillTypeTitleByIndex(typeIndex) or nil
    if type(title) ~= "string" then return suffix end
    local room = self.WRIST_WATCH_LINE_CHARACTERS - #suffix - 1
    title = drawableLetters(title):sub(1, room):gsub("%s+$", "")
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

local function updateFuel(vehicle)
    local ok, typeIndex, level, capacity = pcall(readFuel, vehicle)
    if not ok then
        logOnce("fuel", typeIndex)
        return false
    end
    local percent = typeIndex and percentOf(level, capacity) or false
    local reading = state.readings.fuel
    if percent == reading.percent then return false end
    reading.percent = percent
    return true
end

local fillCollector = { vehicle = nil, limit = 0, count = 0, types = {}, percents = {} }

local function isConsumedBy(vehicle, fillType)
    return type(vehicle.getConsumerFillUnitIndex) == "function" and vehicle:getConsumerFillUnitIndex(fillType) ~= nil
end

function fillCollector:addFillLevel(fillType, fillLevel, capacity)
    if self.count >= self.limit then return end
    local percent = percentOf(fillLevel, capacity)
    if percent == nil then return end
    local unknown = fillType == nil or fillType == engine("FillType").UNKNOWN
    if not unknown and isConsumedBy(self.vehicle, fillType) then return end
    self.count = self.count + 1
    self.types[self.count] = not unknown and fillType
    self.percents[self.count] = percent
end

local function readFillLevels(self, vehicle)
    fillCollector.vehicle, fillCollector.count = vehicle, 0
    fillCollector.limit = 1 + math.floor((self.WRIST_WATCH_LINE_CHARACTERS + 1) / 3)
    if type(vehicle.getFillLevelInformation) == "function" and type(engine("FillType")) == "table" then
        vehicle:getFillLevelInformation(fillCollector)
    end
end

local function firstFillLevelChanged(reading)
    if reading.count == nil then return true end
    local count = fillCollector.count
    if (count > 0) ~= (reading.count > 0) then return true end
    if count == 0 then return false end
    return fillCollector.types[1] ~= reading.typeIndex or fillCollector.percents[1] ~= reading.percents[1]
end

local function furtherFillLevelsChanged(reading)
    local count = fillCollector.count
    if count ~= reading.count and (count > 1 or (reading.count or 0) > 1) then return true end
    for index = 2, count do
        if fillCollector.percents[index] ~= reading.percents[index] then return true end
    end
    return false
end

local function updateFillLevels(self, vehicle)
    local ok, err = pcall(readFillLevels, self, vehicle)
    fillCollector.vehicle = nil
    if not ok then
        logOnce("fill level", err)
        return false
    end
    local reading = state.readings.fill
    local firstChanged, furtherChanged = firstFillLevelChanged(reading), furtherFillLevelsChanged(reading)
    if not firstChanged and not furtherChanged then return false end
    if firstChanged then
        local text = ""
        if fillCollector.count > 0 then
            local built, result = pcall(fillLineText, self, fillCollector.types[1], fillCollector.percents[1])
            if not built then
                logOnce("fill level", result)
                return false
            end
            text = result
        end
        writeLine(3, text)
    end
    reading.count, reading.typeIndex = fillCollector.count, fillCollector.types[1]
    for index = 1, fillCollector.count do reading.percents[index] = fillCollector.percents[index] end
    return furtherChanged
end

local function fuelLineText(self)
    local fuel, fill = state.readings.fuel, state.readings.fill
    local text = fuel.percent and string.format("%d%%", fuel.percent) or ""
    for index = 2, fill.count or 0 do
        local piece = string.format("%d%%", fill.percents[index])
        if text ~= "" then piece = " " .. piece end
        if #text + #piece > self.WRIST_WATCH_LINE_CHARACTERS then break end
        text = text .. piece
    end
    return text
end

local function enterVehicle()
    local readings = state.readings
    readings.inVehicle = true
    readings.money = {}
    writeLine(2, "")
end

local function writeVehicle(self, vehicle)
    if not state.readings.inVehicle then enterVehicle() end
    local fuelChanged = updateFuel(vehicle)
    local furtherChanged = updateFillLevels(self, vehicle)
    if fuelChanged or furtherChanged then writeLine(2, fuelLineText(self)) end
end

local function leaveVehicle()
    local readings = state.readings
    readings.inVehicle = false
    readings.fuel, readings.fill = {}, { percents = {} }
    writeLine(2, "")
    writeLine(3, "")
end

function VRCompanion:updateWristWatch(dt)
    if state.template == nil or state.failure ~= nil then return end
    local hand = wristHand(self)
    if hand == nil then return hideWatch() end
    local holder = self:getVirtualHandHolder(hand)
    if holder == nil then return end
    if not nodeExists(state.root) and not buildWatch(self) then return end
    if hand ~= state.hand or engine("getParent")(state.root) ~= holder then wearOnWrist(self, hand, holder) end
    writeTime(self)
    local vehicle = self:getControlledVehicle()
    if vehicle ~= nil then
        writeVehicle(self, vehicle)
    else
        if state.readings.inVehicle then leaveVehicle() end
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

function VRCompanion:setWristWatchWrist(wrist, save)
    if WRISTS[wrist] == nil then return end
    self.wristWatchWrist = wrist
    self:updateWristWatch(0)
    if save then
        self:saveConfiguration()
    end
end

function VRCompanion:saveWristWatchSetting(xmlFile, xml)
    if type(xml.setString) == "function" then
        xml.setString(xmlFile, SETTING_KEY_WRIST, WRISTS[self.wristWatchWrist] or self.DEFAULT_WRIST_WATCH_WRIST)
    end
end

function VRCompanion:loadWristWatchSetting(xmlFile, xml)
    if type(xml.getString) ~= "function" then return end
    local saved = xml.getString(xmlFile, SETTING_KEY_WRIST)
    local wrist = type(saved) == "string" and SAVED_WRISTS[string.lower(saved)] or nil
    if wrist ~= nil then
        self.wristWatchWrist = wrist
    end
end

function VRCompanion:describeWristWatch()
    local hand = wristHand(self)
    local parts = {
        hand ~= nil and string.format("Wrist Watch is on the %s wrist.", VRCompanion.Grab.HAND_NAMES[hand]) or "Wrist Watch is off.",
    }
    for index = 1, self.WRIST_WATCH_LINE_COUNT do
        local entry = state.lines[index]
        parts[#parts + 1] = string.format("Line %d: \"%s\".", index, entry ~= nil and entry.text or "")
    end
    parts[#parts + 1] = "Usage: " .. CONSOLE_USAGE .. " (saved)"
    return table.concat(parts, " ")
end

local function wristText(wrist)
    if wrist == "left" then return VRCompanion.getLocalisedText("vrHandTools_left", "left") end
    if wrist == "right" then return VRCompanion.getLocalisedText("vrHandTools_right", "right") end
    return VRCompanion.onOffText(false)
end

local function showSetBanner(mission, wrist)
    mission:showBlinkingWarning(VRCompanion.formatLocalisedText("vrWristWatch_set", "VR Wrist Watch: %s (Saved)", wristText(wrist)), 2500)
end

function VRCompanion:consoleCommandSetWristWatch(arg)
    local argument = string.lower(tostring(arg or ""))
    if argument == "" or argument == "status" then
        return self:describeWristWatch()
    end
    local wrist = WRISTS[argument]
    if wrist == nil then
        return "Usage: " .. CONSOLE_USAGE
    end
    self:setWristWatchWrist(wrist, true)
    local mission = g_currentMission or _G.g_currentMission
    if mission ~= nil and type(mission.showBlinkingWarning) == "function" then
        pcall(showSetBanner, mission, wrist)
    end
    print(string.format("[FS25_VR] Wrist Watch set to: %s", wrist))
    return string.format("Wrist Watch set to: %s (Saved)", wrist)
end
VRCompanion:registerSubsystem("wristWatch", {
    mapLoad = function(self) self:loadWristWatch() end,
    mapUnload = function(self) self:resetWristWatch() end,
    update = function(self, dt) self:updateWristWatch(dt) end,
    saveSettings = function(self, xmlFile, xml) self:saveWristWatchSetting(xmlFile, xml) end,
    loadSettings = function(self, xmlFile, xml) self:loadWristWatchSetting(xmlFile, xml) end,
    resetSettings = function(self) self.wristWatchWrist = self.DEFAULT_WRIST_WATCH_WRIST end,
    consoleCommands = {
        { name = "vrWristWatch", description = "Choose the wrist the Wrist Watch is worn on, left or right, or turn it off (saved; left by default); without an argument report its wrist or that it is off and the text of each line: vrWristWatch [off|left|right]", method = "consoleCommandSetWristWatch" },
    },
})
