    _G.getUserProfileAppPath = function() return "C:/mockAppPath/" end
    _G.createFolder = function() end
    _G.SETTINGS_PATH = "C:/mockAppPath/modSettings/FS25_VRCompanion/settings.xml"

    _G.xmlFiles = {}
    local handles = {}
    _G.createXMLFile = function(_, path)
        local store = {}
        handles[#handles + 1] = { path = path, store = store }
        return #handles
    end
    _G.loadXMLFile = function(_, path)
        if _G.xmlFiles[path] == nil then return 0 end
        local store = {}
        for k, v in pairs(_G.xmlFiles[path]) do store[k] = v end
        handles[#handles + 1] = { path = path, store = store }
        return #handles
    end
    _G.saveXMLFile = function(h) _G.xmlFiles[handles[h].path] = handles[h].store end
    _G.delete = function() end
    local function setter(kind)
        return function(h, key, value)
            assert(type(value) == kind, "set " .. key .. " with a " .. type(value))
            handles[h].store[key] = value
        end
    end
    _G.setXMLFloat = setter("number")
    _G.setXMLInt = setter("number")
    _G.setXMLBool = setter("boolean")
    _G.setXMLString = setter("string")
    local function getter(kind)
        return function(h, key)
            local value = handles[h].store[key]
            if type(value) == kind then return value end
            return nil
        end
    end
    _G.getXMLFloat = getter("number")
    _G.getXMLInt = getter("number")
    _G.getXMLBool = getter("boolean")
    _G.getXMLString = function(h, key)
        local value = handles[h].store[key]
        if type(value) == "string" then return value end
        if type(value) == "boolean" then return tostring(value) end
        return nil
    end
    _G.hasXMLProperty = function(h, key)
        for k in pairs(handles[h].store) do
            if string.sub(k, 1, #key) == key then return true end
        end
        return false
    end
