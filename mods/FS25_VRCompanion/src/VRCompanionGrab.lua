VRCompanion = VRCompanion or {}

VRCompanion.GRAB_GRIP_PRESS = 0.6
VRCompanion.GRAB_GRIP_RELEASE = 0.4

local Grab = {}
VRCompanion.Grab = Grab

local engine = VRCompanion.getEngineGlobal

local HANDS = { 0, 1 }

Grab.HAND_NAMES = { [0] = "left", [1] = "right" }
Grab.HAND_LABELS = { [0] = "Left", [1] = "Right" }

function Grab.newGrips()
    return {
        [0] = { gripDown = false, pressed = false, tracked = false },
        [1] = { gripDown = false, pressed = false, tracked = false },
    }
end

function Grab.updateGrips(mod, grips)
    for _, hand in ipairs(HANDS) do
        local entry = grips[hand]
        local pose = mod:getHandState(hand)
        local squeezed = false
        if pose.tracked == true then
            local threshold = entry.gripDown and mod.GRAB_GRIP_RELEASE or mod.GRAB_GRIP_PRESS
            squeezed = (pose.grip or 0) >= threshold
        end
        entry.pressed = squeezed and not entry.gripDown and entry.tracked
        entry.gripDown = squeezed
        entry.tracked = pose.tracked == true
    end
end

function Grab.locateHand(mod, hand, world)
    local pose = mod:getHandState(hand)
    if pose.tracked ~= true or pose.gripPoseTracked ~= true then return false, "grip pose not tracked" end
    return mod:headRelativePoseToWorld(pose.gripPoseX, pose.gripPoseY, pose.gripPoseZ,
        pose.gripPoseQx, pose.gripPoseQy, pose.gripPoseQz, pose.gripPoseQw, world)
end

function Grab.reserveGrip(mod, hand)
    return mod:takeVirtualGamepadInput(hand, "grip") == true
end

function Grab.isHoverCandidate(mod, hand, grips)
    return mod:isHandInUse(hand) and not grips[hand].gripDown
end

function Grab.chooseControl(wheelDistance, joystickDistance)
    if wheelDistance == nil and joystickDistance == nil then return nil end
    if joystickDistance == nil then return "wheel" end
    if wheelDistance == nil then return "joystick" end
    if joystickDistance < wheelDistance then return "joystick" end
    return "wheel"
end

function Grab.anyHolding(hands)
    return hands[0].holding or hands[1].holding
end

function Grab.wrapAngle(angle)
    return (angle + math.pi) % (2 * math.pi) - math.pi
end

function Grab.askVehicle(vehicle, method, ...)
    if type(vehicle[method]) ~= "function" then return nil end
    local ok, answer = pcall(vehicle[method], vehicle, ...)
    if ok then return answer end
    return nil
end

function Grab.reportAvailability(label, state, reason)
    local text = reason ~= nil and ("unavailable (" .. reason .. ")") or "available"
    if text ~= state.reported then
        state.reported = text
        print("[FS25_VR] " .. label .. ": " .. text)
    end
    state.reason = reason
end

function Grab.readOnOffSetting(xmlFile, xml, key)
    local loaded = nil
    if type(xml.getBool) == "function" then
        loaded = xml.getBool(xmlFile, key)
    end
    if loaded == nil and type(xml.getString) == "function" then
        local str = xml.getString(xmlFile, key)
        if str ~= nil then loaded = VRCompanion.parseOnOffArgument(str) end
    end
    return loaded
end

function Grab.writeOnOffSetting(xmlFile, xml, key, value)
    if type(xml.setBool) == "function" then
        xml.setBool(xmlFile, key, value)
    end
end

local function showSetBanner(mission, command, enabled)
    mission:showBlinkingWarning(
        VRCompanion.formatLocalisedText(command.textKey, command.textFallback, VRCompanion.onOffText(enabled)), 2500)
end

function Grab.consoleCommandOnOff(mod, arg, command, isOn)
    local enabled = VRCompanion.parseOnOffArgument(arg)
    if arg == nil or arg == "" or string.lower(tostring(arg)) == "status" then
        return string.format("%s %s %s. Usage: %s <on|off> (saved)", command.name, command.verb or "is", isOn and "on" or "off", command.console)
    end
    if enabled == nil then
        return "Usage: " .. command.console .. " <on|off>"
    end
    mod[command.setter](mod, enabled, true)
    local mission = g_currentMission or _G.g_currentMission
    if mission ~= nil and type(mission.showBlinkingWarning) == "function" then
        pcall(showSetBanner, mission, command, enabled)
    end
    print(string.format("[FS25_VR] %s set to: %s", command.name, enabled and "on" or "off"))
    return string.format("%s set to: %s (Saved)", command.name, enabled and "on" or "off")
end

local function poseInNode(worldToLocal, getWorldQuaternion, node, x, y, z)
    local lx, ly, lz = worldToLocal(node, x, y, z)
    local qx, qy, qz, qw = getWorldQuaternion(node)
    return lx, ly, lz, qx, qy, qz, qw
end

local function poseInWorld(localToWorld, getWorldQuaternion, node, x, y, z)
    local wx, wy, wz = localToWorld(node, x, y, z)
    local qx, qy, qz, qw = getWorldQuaternion(node)
    return wx, wy, wz, qx, qy, qz, qw
end

function Grab.pin(node, world)
    local worldToLocal, getWorldQuaternion = engine("worldToLocal"), engine("getWorldQuaternion")
    if type(worldToLocal) ~= "function" or type(getWorldQuaternion) ~= "function" then return nil end
    local ok, lx, ly, lz, nx, ny, nz, nw = pcall(poseInNode, worldToLocal, getWorldQuaternion, node, world.x, world.y, world.z)
    if not ok or type(lx) ~= "number" then return nil end
    local qx, qy, qz, qw = VRCompanion.multiplyQuaternions(-nx, -ny, -nz, nw, world.qx, world.qy, world.qz, world.qw)
    return { node = node, x = lx, y = ly, z = lz, qx = qx, qy = qy, qz = qz, qw = qw }
end

function Grab.pinInTheWorld(pin)
    local localToWorld, getWorldQuaternion = engine("localToWorld"), engine("getWorldQuaternion")
    if pin == nil or type(localToWorld) ~= "function" or type(getWorldQuaternion) ~= "function" then return nil end
    local ok, x, y, z, nx, ny, nz, nw = pcall(poseInWorld, localToWorld, getWorldQuaternion, pin.node, pin.x, pin.y, pin.z)
    if not ok or type(x) ~= "number" then return nil end
    local qx, qy, qz, qw = VRCompanion.multiplyQuaternions(nx, ny, nz, nw, pin.qx, pin.qy, pin.qz, pin.qw)
    return x, y, z, qx, qy, qz, qw
end

function Grab.distanceToPin(pin, world)
    local x, y, z = Grab.pinInTheWorld(pin)
    if x == nil then return nil end
    local dx, dy, dz = world.x - x, world.y - y, world.z - z
    return math.sqrt(dx * dx + dy * dy + dz * dz)
end

function Grab.isFartherThan(away, distance)
    return away ~= nil and away > distance
end

function Grab.isPulledAway(pin, world, distance)
    return Grab.isFartherThan(Grab.distanceToPin(pin, world), distance)
end
