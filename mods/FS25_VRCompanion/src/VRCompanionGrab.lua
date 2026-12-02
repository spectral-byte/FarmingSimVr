VRCompanion = VRCompanion or {}

VRCompanion.GRAB_GRIP_PRESS = 0.6
VRCompanion.GRAB_GRIP_RELEASE = 0.4

local Grab = {}
VRCompanion.Grab = Grab

local engine = VRCompanion.getEngineGlobal

local HANDS = { 0, 1 }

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

function Grab.pin(node, world)
    local worldToLocal, getWorldQuaternion = engine("worldToLocal"), engine("getWorldQuaternion")
    if type(worldToLocal) ~= "function" or type(getWorldQuaternion) ~= "function" then return nil end
    local ok, lx, ly, lz, nx, ny, nz, nw = pcall(function()
        local x, y, z = worldToLocal(node, world.x, world.y, world.z)
        local qx, qy, qz, qw = getWorldQuaternion(node)
        return x, y, z, qx, qy, qz, qw
    end)
    if not ok or type(lx) ~= "number" then return nil end
    local qx, qy, qz, qw = VRCompanion.multiplyQuaternions(-nx, -ny, -nz, nw, world.qx, world.qy, world.qz, world.qw)
    return { node = node, x = lx, y = ly, z = lz, qx = qx, qy = qy, qz = qz, qw = qw }
end

function Grab.pinInTheWorld(pin)
    local localToWorld, getWorldQuaternion = engine("localToWorld"), engine("getWorldQuaternion")
    if pin == nil or type(localToWorld) ~= "function" or type(getWorldQuaternion) ~= "function" then return nil end
    local ok, x, y, z, nx, ny, nz, nw = pcall(function()
        local px, py, pz = localToWorld(pin.node, pin.x, pin.y, pin.z)
        local qx, qy, qz, qw = getWorldQuaternion(pin.node)
        return px, py, pz, qx, qy, qz, qw
    end)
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

function Grab.isPulledAway(pin, world, distance)
    local away = Grab.distanceToPin(pin, world)
    return away ~= nil and away > distance
end
