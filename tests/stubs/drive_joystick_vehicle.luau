    StubDrive = {}

    function StubDrive.cab(options)
        options = options or {}
        local cab = StubCyl.skidSteerCab({ hands = options.hands })
        local vehicle = cab.vehicle
        vehicle.rootNode = cab.parent
        StubSteer.install()
        StubSteer.equip(vehicle, { parent = cab.parent, noWheel = not options.normalWheel, bounds = options.bounds,
            turnedSeat = options.turnedSeat, helper = options.helper })
        if options.noLoaderStick then
            local dashboards = vehicle.spec_dashboard
            dashboards.criticalDashboards = {}
            dashboards.tickDashboards = {}
            dashboards.groupDashboards = {}
        end
        if options.normalWheel then
            _G.cab = cab
            return cab
        end

        local degrees = options.degrees or 10
        local orientation = { 0, -math.pi / 2, math.pi / 2 }
        if options.verticalAxis then orientation = { 0, 0, 0 } end
        local base = StubScene.newNode("joystickLeftRotRot", cab.parent, -0.30, 0.72, 0.40,
            orientation[1], orientation[2], orientation[3])
        local speedDirNode = StubScene.newNode("joystickLeftRot", base, 0, 0, 0)
        local steeringNode = StubScene.newNode("joystickLeft", speedDirNode, 0, 0, 0)
        StubScene.newNode("handleLeft", steeringNode, 0.43, -0.11, -0.02)
        local hand = nil
        if not options.noHandTarget then
            hand = StubScene.newNode("player_leftHand", steeringNode, 0.42, -0.09, -0.03)
            local enterable = vehicle.spec_enterable
            if enterable == nil then
                enterable = { characterTargetNodeReferenceToState = {}, vehicleCharacter = { ikChainTargets = {} } }
                vehicle.spec_enterable = enterable
            end
            enterable.vehicleCharacter.ikChainTargets.leftArm = { targetNode = hand }
        end
        if not options.noSpeedDir then
            StubCyl.addDashboard(vehicle, { node = speedDirNode, valueType = "motorized.speedDir" })
        end
        local rotation = math.rad(degrees)
        vehicle.spec_drivable.steeringWheel = { node = steeringNode, base = base, indoorRotation = rotation, outdoorRotation = rotation }
        StubSteer.shape(steeringNode, options.bounds)
        StubSteer.step(vehicle, 0)

        _G.cab = cab
        _G.driveStick = steeringNode
        _G.driveHandTarget = hand
        return cab
    end

    function StubDrive.handAt(degrees)
        local parent = getParent(driveStick)
        local pivotX, pivotY, pivotZ = getTranslation(driveStick)
        local handX, handY, handZ = getTranslation(driveHandTarget)
        local radius = math.sqrt(handX * handX + handZ * handZ)
        local angle = math.atan2(-handZ, handX) + math.rad(degrees)
        return localToWorld(parent, pivotX + radius * math.cos(angle), pivotY + handY, pivotZ - radius * math.sin(angle))
    end
