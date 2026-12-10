    StubEnvironment = {}

    function StubEnvironment.set(hour, minute)
        _G.g_currentMission = _G.g_currentMission or {}
        _G.g_currentMission.environment = _G.g_currentMission.environment or {}
        _G.g_currentMission.environment.currentHour = hour
        _G.g_currentMission.environment.currentMinute = minute
    end

    function StubEnvironment.setTimeScale(scale)
        _G.g_currentMission = _G.g_currentMission or {}
        if scale == "raises" then
            _G.g_currentMission.getEffectiveTimeScale = function() error("time scale stub raised") end
        elseif scale == nil then
            _G.g_currentMission.getEffectiveTimeScale = nil
        else
            _G.g_currentMission.getEffectiveTimeScale = function() return scale end
        end
    end

    function StubEnvironment.remove()
        _G.g_currentMission = _G.g_currentMission or {}
        _G.g_currentMission.environment = nil
    end
