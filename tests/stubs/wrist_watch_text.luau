    StubWatchText = { fontAvailable = true, fontRequests = {}, lines = {}, glyphsLimited = true }
    local W = StubWatchText
    local nodes = StubScene.nodes

    _G.RenderText = _G.RenderText or { ALIGN_LEFT = 0, ALIGN_CENTER = 1, ALIGN_RIGHT = 2,
        VERTICAL_ALIGN_BASELINE = 0, VERTICAL_ALIGN_TOP = 1, VERTICAL_ALIGN_MIDDLE = 2, VERTICAL_ALIGN_BOTTOM = 3 }

    _G.g_materialManager = {
        getFontMaterial = function(self, name, customEnvironment)
            table.insert(W.fontRequests, name)
            if not W.fontAvailable then return nil end
            return { name = name, customEnvironment = customEnvironment }
        end,
    }

    local Line = {}
    Line.__index = Line

    function Line:setSizeAndScale(textSize, scaleX, scaleY)
        self.textSize, self.scaleX, self.scaleY = textSize, scaleX, scaleY
    end
    function Line:setTextAlignment(alignment) self.alignment = alignment end
    function Line:setTextVerticalAlignment(alignment) self.verticalAlignment = alignment end
    function Line:setColor(textColor, hiddenColor, emissiveScale, hiddenAlpha)
        self.textColor, self.hiddenColor, self.emissiveScale, self.hiddenAlpha = textColor, hiddenColor, emissiveScale, hiddenAlpha
    end
    function Line:setText(text, updateAlignment)
        assert(type(text) == "string", "a character line is given a string")
        self.setTextCalls = self.setTextCalls + 1
        table.insert(self.texts, text)
        local shown = text
        if W.glyphsLimited and #text > self.numCharacters then shown = text:sub(#text - self.numCharacters + 1) end
        self.shown = shown
    end

    _G.CharacterLine = {
        new = function(linkNode, fontMaterial, numCharacters)
            assert(type(fontMaterial) == "table", "a character line needs a font material")
            local line = setmetatable({
                linkNode = linkNode, fontMaterial = fontMaterial, numCharacters = numCharacters,
                texts = {}, setTextCalls = 0, shown = "",
            }, Line)
            line.rootNode = createTransformGroup("characterLine")
            link(linkNode, line.rootNode)
            table.insert(W.lines, line)
            line:setText("")
            return line
        end,
    }

    function W.line(index)
        local wanted = "textLine" .. index
        for position = #W.lines, 1, -1 do
            local line = W.lines[position]
            local parent = nodes[line.linkNode]
            if nodes[line.rootNode] ~= nil and parent ~= nil and parent.name == wanted then return line end
        end
        return nil
    end
    function W.shown(index)
        local line = W.line(index)
        return line ~= nil and line.shown or nil
    end
    function W.setTextCalls()
        local total = 0
        for _, line in ipairs(W.lines) do total = total + line.setTextCalls end
        return total
    end
    function W.liveLines()
        local count = 0
        for _, line in ipairs(W.lines) do
            if nodes[line.rootNode] ~= nil then count = count + 1 end
        end
        return count
    end
