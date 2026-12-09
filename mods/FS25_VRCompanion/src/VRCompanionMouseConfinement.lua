VRCompanion = VRCompanion or {}

VRCompanion.DEFAULT_MOUSE_CONFINEMENT = true
VRCompanion.mouseConfinement = VRCompanion.DEFAULT_MOUSE_CONFINEMENT

VRCompanion.registerBooleanSetting({
    name = "MouseConfinement",
    field = "mouseConfinement",
    default = VRCompanion.DEFAULT_MOUSE_CONFINEMENT,
    key = "vrSettings.mouseConfinement",
    bridgeSetter = "setMouseConfinement",
    label = "Mouse Confinement",
    usage = "Usage: vrMouseConfinement [on|off] (saved, on by default)",
    consoleCommand = { name = "vrMouseConfinement", description = "Keep the Desk Mouse on the game picture while the headset is in use (saved; on by default): vrMouseConfinement [on|off]", method = "consoleCommandSetMouseConfinement" },
})
