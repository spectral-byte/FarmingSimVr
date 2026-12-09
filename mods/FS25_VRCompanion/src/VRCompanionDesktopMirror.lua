VRCompanion = VRCompanion or {}

VRCompanion.DEFAULT_DESKTOP_MIRROR = true
VRCompanion.desktopMirror = VRCompanion.DEFAULT_DESKTOP_MIRROR

VRCompanion.registerBooleanSetting({
    name = "DesktopMirror",
    field = "desktopMirror",
    default = VRCompanion.DEFAULT_DESKTOP_MIRROR,
    key = "vrSettings.desktopMirror",
    bridgeSetter = "setDesktopMirror",
    label = "Desktop Mirror",
    usage = "Usage: vrDesktopMirror [on|off] (saved, on by default)",
    consoleCommand = { name = "vrDesktopMirror", description = "Turn the Desktop Mirror Window on or off while the headset is in use (saved; on by default; untested with frame generation): vrDesktopMirror [on|off]", method = "consoleCommandSetDesktopMirror" },
})
