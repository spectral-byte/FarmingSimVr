VRCompanion = VRCompanion or {}

VRCompanion.DEFAULT_MENU_DISTANCE = 1.5
VRCompanion.MIN_MENU_DISTANCE = 1.0
VRCompanion.MAX_MENU_DISTANCE = 5.0
VRCompanion.menuDistance = VRCompanion.DEFAULT_MENU_DISTANCE

VRCompanion.registerNumericSetting({
    name = "MenuDistance",
    field = "menuDistance",
    default = VRCompanion.DEFAULT_MENU_DISTANCE,
    min = VRCompanion.MIN_MENU_DISTANCE,
    max = VRCompanion.MAX_MENU_DISTANCE,
    key = "vrSettings.menuDistance",
    bridgeSetter = "setMenuDistance",
    label = "Menu distance",
    usage = "Usage: vrMenuDistance [1.0-5.0] (metres, saved, 1.5 by default)",
    describe = function(metres) return string.format("%g m", metres) end,
    consoleCommand = { name = "vrMenuDistance", description = "How far in front of you menus, the main menu included, and 2D Floating Window Mode are shown, in metres (saved; 1.5 by default; further away they fill less of the view): vrMenuDistance [1.0-5.0]", method = "consoleCommandSetMenuDistance" },
})
