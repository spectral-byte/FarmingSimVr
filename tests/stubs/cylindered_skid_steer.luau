    function StubCyl.skidSteerCab(options)
        options = options or {}
        StubCyl.install(options.variant)
        local cab = StubScene.cab({})
        StubCyl.equip(cab.vehicle, { parent = cab.parent, powered = options.powered })
        local joint = StubScene.newNode("attacherJointDummy", cab.parent, 0, 0.4, 1.9)
        cab.vehicle.spec_attacherJoints.attacherJoints[1] = { jointTransform = joint }
        if not options.noOwnTools then
            StubCyl.addTool(cab.vehicle, { axis = "AXIS_FRONTLOADER_ARM" })
            StubCyl.addTool(cab.vehicle, { axis = "AXIS_FRONTLOADER_TOOL", invertAxis = true })
        end
        local stick = StubCyl.addJoystick(cab.vehicle, { name = "joystickRight", x = 0.30, y = 0.72, z = 0.40 })
        local range = options.rangeDegrees or 15
        local minRot, maxRot = math.rad(-range), math.rad(range)
        local armDashboard = StubCyl.addDashboard(cab.vehicle, { node = stick, axis = "AXIS_FRONTLOADER_ARM", rotAxis = 1,
            minRot = minRot, maxRot = maxRot, jointIndex = 1 })
        local toolDashboard = StubCyl.addDashboard(cab.vehicle, { node = stick, axis = "AXIS_FRONTLOADER_TOOL", rotAxis = 3,
            minRot = minRot, maxRot = maxRot, jointIndex = 1 })

        local hands = options.hands or "ik"
        local enterable = { characterTargetNodeReferenceToState = {}, vehicleCharacter = { ikChainTargets = {} } }
        local handle, hand
        if hands ~= "none" then
            handle = StubScene.newNode("handleRight", stick, -0.023, 0.431, 0.112)
            StubScene.newNode("handleRight_decals", handle, 0.009, 0.060, 0.007)
        end
        local targets = enterable.vehicleCharacter.ikChainTargets
        if hands == "ik" then
            hand = StubScene.newNode("player_rightHand", stick, -0.034, 0.419, 0.085)
            targets.rightArm = { targetNode = hand }
        elseif hands == "state" then
            hand = StubScene.newNode("playerRightHandTargetJoystick", stick, -0.034, 0.419, 0.085)
            targets.rightArm = { targetNode = StubScene.newNode("playerRightHandTarget", cab.parent, 0.3, 1.1, 0.4) }
            enterable.characterTargetNodeReferenceToState[stick] = { { node = hand, referenceNode = stick } }
        elseif hands == "stateAndIk" then
            hand = StubScene.newNode("playerRightHandTargetJoystick", stick, -0.034, 0.419, 0.085)
            targets.rightArm = { targetNode = StubScene.newNode("playerRightHandTarget", stick, 0.0, 0.1, 0.0) }
            enterable.characterTargetNodeReferenceToState[stick] = { { node = hand, referenceNode = stick } }
        elseif hands == "outside" then
            hand = StubScene.newNode("playerRightHandTarget", cab.parent, 0.3, 1.1, 0.4)
            targets.rightArm = { targetNode = hand }
        elseif hands == "far" then
            hand = StubScene.newNode("playerRightHandTarget", stick, 0.0, 1.2, 0.0)
            targets.rightArm = { targetNode = hand }
        elseif hands == "left" then
            hand = StubScene.newNode("player_leftHand", stick, -0.034, 0.419, 0.085)
            targets.leftArm = { targetNode = hand }
        end
        if hands ~= "none" then cab.vehicle.spec_enterable = enterable end

        _G.cab = cab
        _G.stick = stick
        _G.handle = handle
        _G.handTarget = hand
        _G.armDashboard = armDashboard
        _G.toolDashboard = toolDashboard
        return cab
    end
