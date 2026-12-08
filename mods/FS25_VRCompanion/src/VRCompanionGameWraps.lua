VRCompanion = VRCompanion or {}

local GameWraps = {}
VRCompanion.GameWraps = GameWraps

local function engine(name)
    return VRCompanion.getEngineGlobal(name)
end

function GameWraps.parameterCount(fn)
    local library = _G and _G.debug
    if type(library) ~= "table" then return nil end
    if type(library.info) == "function" then
        local ok, count, isVararg = pcall(library.info, fn, "a")
        if ok and type(count) == "number" then return (not isVararg) and count or nil end
    end
    if type(library.getinfo) == "function" then
        local ok, info = pcall(library.getinfo, fn, "u")
        if ok and type(info) == "table" and type(info.nparams) == "number" then
            return (not info.isvararg) and info.nparams or nil
        end
    end
    return nil
end

function GameWraps.shapeProblem(fn, parameters, describe, subject)
    subject = subject or "it"
    if fn == nil then return subject .. " is missing" end
    if type(fn) ~= "function" then return subject .. " is not a function" end
    local count = GameWraps.parameterCount(fn)
    if count ~= nil and count < parameters then
        return string.format("%s takes %d parameters, not %s", subject, count, describe)
    end
    return nil
end

local function classOf(spec)
    local class
    if type(spec.class) == "function" then class = spec.class() else class = engine(spec.class) end
    return type(class) == "table" and class or nil
end

local function classNameOf(spec)
    return spec.className or (type(spec.class) == "string" and spec.class) or "?"
end

-- sharedWraps[key] = { spec, wrap = { class, original, wrapper } | nil, holders = { [owner] = true } }
local sharedWraps = {}

function GameWraps.defineShared(key, spec)
    sharedWraps[key] = { spec = spec, wrap = nil, holders = {} }
end

local function sharedOf(key)
    local shared = sharedWraps[key]
    if shared == nil then error("no shared wrap '" .. tostring(key) .. "' is defined", 3) end
    return shared
end

local function sharedOriginalOn(key, class)
    local wrap = sharedOf(key).wrap
    return wrap ~= nil and wrap.class == class and wrap.original or nil
end

local function holdShared(key, owner)
    local shared = sharedOf(key)
    local class = classOf(shared.spec)
    if class == nil then return false end
    local fn = shared.spec.fn
    if shared.wrap == nil or shared.wrap.class ~= class then
        local original = class[fn]
        if type(original) ~= "function" then return false end
        local wrapper = shared.spec.make(original)
        shared.wrap = { class = class, original = original, wrapper = wrapper }
        class[fn] = wrapper
    end
    shared.holders[owner] = true
    return true
end

local function releaseShared(key, owner)
    local shared = sharedOf(key)
    shared.holders[owner] = nil
    if next(shared.holders) ~= nil or shared.wrap == nil then return end
    local wrap = shared.wrap
    shared.wrap = nil
    if wrap.class[shared.spec.fn] == wrap.wrapper then wrap.class[shared.spec.fn] = wrap.original end
end

local Set = {}
Set.__index = Set

local function checkGiveUpSentence(owner, sentence)
    if type(sentence) ~= "string" or string.find(sentence, "%s", 1, true) == nil then
        error("Subsystem '" .. tostring(owner) .. "': the give-up sentence must be a string with a %s for the reason, not "
            .. tostring(sentence), 3)
    end
end

local GiveUp = {}
GiveUp.__index = GiveUp

function GameWraps.newGiveUp(owner, sentence)
    checkGiveUpSentence(owner, sentence)
    return setmetatable({ sentence = sentence, because = nil }, GiveUp)
end

function GiveUp:giveUp(problem)
    if self.because ~= nil then return false end
    self.because = problem
    local at = string.find(self.sentence, "%s", 1, true)
    print("[FS25_VR] [Warning] " .. string.sub(self.sentence, 1, at - 1) .. problem .. string.sub(self.sentence, at + 2))
    return true
end

function GiveUp:problem()
    return self.because
end

function GiveUp:reset()
    self.because = nil
end

local function sortedNames(functions)
    local names = {}
    for name in pairs(functions) do names[#names + 1] = name end
    table.sort(names)
    return names
end

-- wraps[name] = { class, fn, original, wrapper } (or { ..., shared = key } for a held shared wrap); instance = { target, entries }
function GameWraps.newSet(declaration)
    local givingUp = GameWraps.newGiveUp(declaration.owner, declaration.giveUp)
    local order = declaration.order
    if order ~= nil then
        local listed = {}
        for _, name in ipairs(order) do
            if declaration.functions[name] == nil then
                error("Subsystem '" .. tostring(declaration.owner) .. "': the order names " .. tostring(name) .. ", which is not declared", 2)
            end
            listed[name] = true
        end
        for name in pairs(declaration.functions) do
            if not listed[name] then
                error("Subsystem '" .. tostring(declaration.owner) .. "': the order leaves out " .. tostring(name), 2)
            end
        end
    end
    return setmetatable({ declaration = declaration, givingUp = givingUp, wraps = {}, instance = nil,
        names = order or sortedNames(declaration.functions), whereNames = {} }, Set)
end

function Set:wrap(name)
    local spec = self.declaration.functions[name]
    local class = classOf(spec)
    if class == nil or (spec.make == nil and spec.shared == nil) then return end
    local current = self.wraps[name]
    if current ~= nil and current.class == class then return end
    local fn = spec.fn or name
    local original = spec.shared ~= nil and sharedOriginalOn(spec.shared, class) or class[fn]
    if GameWraps.shapeProblem(original, spec.parameters, spec.describe) ~= nil then return end
    if spec.shared ~= nil then
        if holdShared(spec.shared, self.declaration.owner) then
            self.wraps[name] = { class = class, fn = fn, original = sharedOriginalOn(spec.shared, class), shared = spec.shared }
        end
        return
    end
    local wrapper = spec.make(original)
    self.wraps[name] = { class = class, fn = fn, original = original, wrapper = wrapper }
    class[fn] = wrapper
end

function Set:wrapAll()
    if self.givingUp:problem() ~= nil then return end
    for _, name in ipairs(self.names) do self:wrap(name) end
end

function Set:liftInstance()
    local current = self.instance
    self.instance = nil
    if current == nil then return end
    for _, entry in pairs(current.entries) do
        if rawget(current.target, entry.fn) == entry.wrapper then
            current.target[entry.fn] = entry.hadOwn and entry.original or nil
        end
    end
end

function Set:wrapInstance(target, names)
    if self.givingUp:problem() ~= nil then return end
    if self.instance ~= nil and self.instance.target ~= target then self:liftInstance() end
    for _, name in ipairs(names) do
        local spec = self.declaration.functions[name]
        local fn = spec.fn or name
        local entry = self.instance ~= nil and self.instance.entries[name] or nil
        if entry == nil or rawget(target, fn) ~= entry.wrapper then
            local original = target[fn]
            local classWrap = self.wraps[name]
            if GameWraps.shapeProblem(original, spec.parameters, spec.describe) == nil
                and not (classWrap ~= nil and (original == classWrap.wrapper or (classWrap.class ~= nil and original == classWrap.class[fn]))) then
                local wrapper = spec.make(original)
                self.instance = self.instance or { target = target, entries = {} }
                self.instance.entries[name] = { fn = fn, original = original, hadOwn = rawget(target, fn) ~= nil, wrapper = wrapper }
                target[fn] = wrapper
            end
        end
    end
end

function Set:instanceTarget()
    return self.instance ~= nil and self.instance.target or nil
end

function Set:liftAll()
    self:liftInstance()
    for _, wrap in pairs(self.wraps) do
        if wrap.shared ~= nil then
            releaseShared(wrap.shared, self.declaration.owner)
        elseif wrap.class[wrap.fn] == wrap.wrapper then
            wrap.class[wrap.fn] = wrap.original
        end
    end
    self.wraps = {}
end

function Set:findProblem()
    local functions = self.declaration.functions
    for _, name in ipairs(self.names) do
        local spec = functions[name]
        local class = classOf(spec)
        if class == nil then
            if spec.missingClass ~= nil then return spec.missingClass end
        else
            local fn = spec.fn or name
            local current = self.wraps[name]
            local where = self.whereNames[name]
            if where == nil then
                where = classNameOf(spec) .. "." .. fn
                self.whereNames[name] = where
            end
            local found = current ~= nil and current.original or class[fn]
            if self.declaration.nameAsSubject then
                local problem = GameWraps.shapeProblem(found, spec.parameters, spec.describe, where)
                if problem ~= nil then return problem end
            else
                local problem = GameWraps.shapeProblem(found, spec.parameters, spec.describe)
                if problem ~= nil then return where .. ": " .. problem end
            end
        end
    end
    return nil
end

function Set:giveUp(problem)
    if self.givingUp:giveUp(problem) then self:liftAll() end
end

function Set:check()
    if self.givingUp:problem() ~= nil then return self.givingUp:problem() end
    local problem = self:findProblem()
    if problem ~= nil then self:giveUp(problem) end
    return problem
end

function Set:problem()
    return self.givingUp:problem()
end

function Set:reset()
    self:liftAll()
    self.givingUp:reset()
end

function Set:isWrapped(name)
    return self.wraps[name] ~= nil
end

function Set:original(name)
    local wrap = self.wraps[name]
    return wrap ~= nil and wrap.original or nil
end

function Set:wrapNames()
    local names = {}
    for _, name in ipairs(sortedNames(self.declaration.functions)) do
        local spec = self.declaration.functions[name]
        if spec.make ~= nil or spec.shared ~= nil then names[#names + 1] = name end
    end
    return names
end

function Set:status(name)
    if self.givingUp:problem() ~= nil then return name .. " wrap: gave up (" .. self.givingUp:problem() .. ")" end
    return name .. " wrap: " .. (self.wraps[name] ~= nil and "installed" or "not installed")
end

local function inheritedProvider(target, methodName)
    local mt = getmetatable(target)
    local index = type(mt) == "table" and mt.__index or nil
    local depth = 0
    while type(index) == "table" and depth < 16 do
        if rawget(index, methodName) ~= nil then
            return index
        end
        mt = getmetatable(index)
        index = type(mt) == "table" and mt.__index or nil
        depth = depth + 1
    end
    return nil
end

local Group = {}
Group.__index = Group

function GameWraps.newGroup(options)
    options = options or {}
    local weakTargets = options.weakTargets == true
    local targets = {}
    if weakTargets then setmetatable(targets, { __mode = "k" }) end
    return setmetatable({
        targets = targets,
        wrappers = setmetatable({}, { __mode = "k" }),
        weakTargets = weakTargets,
    }, Group)
end

function Group:wrap(target, methodName, make)
    if type(target) ~= "table" or type(methodName) ~= "string" or type(make) ~= "function" then
        return false, nil
    end
    local targetEntries = self.targets[target]
    local existing = targetEntries ~= nil and targetEntries[methodName] or nil
    if existing ~= nil and existing.active then
        return false, existing
    end
    local own = rawget(target, methodName)
    local current = own
    if current == nil then
        local provider = inheritedProvider(target, methodName)
        if provider ~= nil then
            local providerEntries = self.targets[provider]
            if providerEntries ~= nil and providerEntries[methodName] ~= nil and providerEntries[methodName].active then
                return false, nil
            end
        end
        current = target[methodName]
    end
    if type(current) ~= "function" then return false, nil end
    if self.wrappers[current] then return false, nil end
    for wrappedTarget, wrappedEntries in pairs(self.targets) do
        local wrappedEntry = wrappedEntries[methodName]
        if wrappedEntry ~= nil and wrappedEntry.active and wrappedTarget[methodName] == current then
            return false, nil
        end
    end
    local entry = {
        methodName = methodName,
        original = current,
        hadOwn = own ~= nil,
        active = true,
        wrapper = nil,
    }
    local wrapper = make(current, entry)
    entry.wrapper = wrapper
    if targetEntries == nil then
        targetEntries = {}
        self.targets[target] = targetEntries
    end
    targetEntries[methodName] = entry
    self.wrappers[wrapper] = true
    target[methodName] = wrapper
    return true, entry
end

function Group:liftAll()
    for target, entries in pairs(self.targets) do
        for _, entry in pairs(entries) do
            entry.active = false
            if rawget(target, entry.methodName) == entry.wrapper then
                target[entry.methodName] = entry.hadOwn and entry.original or nil
            end
        end
    end
    local targets = {}
    if self.weakTargets then setmetatable(targets, { __mode = "k" }) end
    self.targets = targets
    self.wrappers = setmetatable({}, { __mode = "k" })
end

GameWraps.defineShared("lookRay", {
    class = "Player", fn = "getLookRay",
    make = function(original)
        return function(player, ...)
            if type(player) == "table" then
                local x, y, z, dx, dy, dz = VRCompanion:getAimedLookRay(player)
                if x ~= nil then return x, y, z, dx, dy, dz end
            end
            return original(player, ...)
        end
    end,
})
