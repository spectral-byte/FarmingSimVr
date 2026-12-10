# Farming Simulator VR (FS25 VR)

A high-performance virtual reality modding architecture for Farming Simulator 25 running on GIANTS Engine 10 under Direct3D 12.

## Language

**Injector**:
The native library, loaded by the game process as its `version.dll`, that hooks DXGI in the system's `dxgi.dll`, interacts with the OpenXR runtime and intercepts swapchain presentation.
_Avoid_: Wrapper, loader, hook DLL

**Companion Mod**:
The in-engine Luau script mod executing inside GIANTS Engine 10 that manipulates camera transforms.
_Avoid_: Script hook, Lua plugin

**Subsystem**:
A feature of the Companion Mod that lives in its own file and registers itself with the core by name when the file loads, with the hooks it needs: map load, map unload, update, and its console commands. The core runs the hooks in registration order (map unload in reverse), catches a hook that raises and logs it once by subsystem and hook name.
_Avoid_: Module, plugin, component

**Installer**:
The setup program a player runs to place the Injector into a chosen game installation and the Companion Mod into their mods folder, and to remove both again. Besides those files it changes two settings, each recorded so the uninstall can undo it while the setting is still what the Installer wrote: the Render Resolution in the player's `game.xml`, and the Windows Crash Dump Setting. Never part of the running game.
_Avoid_: Injector installer, setup script, launcher

**Crash Line**:
The line the Injector adds at the end of `fs25_vr.log` when the game process crashes. It names the exception code, the faulting address as module and offset, the crashing thread, the Injector's version, the VR state (the Injector's lifecycle phase and the OpenXR session state), and the Injector Crash Dump's file name or the reason there is none.
_Avoid_: Crash report, stack trace

**Injector Crash Dump**:
The minidump the Injector writes as `fs25_vr_crash.dmp` next to `fs25_vr.log` when the game process crashes: every thread's stack, the modules (the unloaded ones too), thread information and the memory the stacks point at, not the whole process. The next crash replaces it. Not the dump Windows writes (see Windows Crash Dump Setting).
_Avoid_: Core dump, memory dump, crash report

**Windows Crash Dump Setting**:
The key for the game's exe under Windows Error Reporting's `LocalDumps` key that makes Windows write its own small dump of the game, in the player's `CrashDumps` folder, for every crash, including those the Injector cannot see. The Installer writes it with the same contents as the Injector Crash Dump and keeps the last 3, unless the player unticks the box on the Crash Dumps Page or passes `/FS25VR_NOCRASHDUMPS`. A key that was already there is never touched.
_Avoid_: WER setting, crash handler registration

**Crash Dumps Page**:
The Installer's wizard page, after the Render Resolution page, with one box, ticked, that turns the Windows Crash Dump Setting on. Offered only in an administrative install; a silent install is answered by the command line alone.
_Avoid_: Crash reporting page, telemetry

**VRBridge**:
The global Luau table injected into GIANTS Engine 10 by the Injector that exposes OpenXR view state, asymmetric projection parameters, and frame synchronization flags to the Companion Mod.
_Avoid_: Tracking bridge, shared memory buffer, IPC pipe

**Alternate Frame Rendering (AFR)**:
A stereoscopic rendering technique where the engine renders left and right eye perspectives on alternating sequential frames.
_Avoid_: Alternate eye rendering, frame interlacing

**Sequential Dual-Pass (SDP)**:
A stereoscopic rendering technique where left and right eye perspectives are rendered sequentially within the same logical frame tick and submitted synchronously to the VR compositor.
_Avoid_: Dual rendering, double pass, simultaneous pass, split-frame stereo

**Stereo Presentation Mode**:
The selectable operational pipeline governing how stereoscopic views are rendered and paced (Alternate Frame Rendering or Sequential Dual-Pass).
_Avoid_: 3D mode, render method, stereo toggle, vr mode

**Pass-Through Mode**:
The inert operational state where the Injector forwards all DXGI calls to the system library without initiating an OpenXR session when no VR runtime is detected.
_Avoid_: Bypass mode, fallback state

**Recenter Action**:
The bindable in-engine input action that makes where the player's head is now the head's rest position, facing forward, relative to the active vehicle camera (in-cab or Outside Camera) or player camera. In a cab, that rest position is the vehicle's own in-cab eye point moved by the Seat Offset.
_Avoid_: Reset view, camera zeroing

**Seat Offset**:
How far the player's head rest position in a cab is moved from the vehicle's own in-cab eye point, forward or back, up or down and left or right, measured in the cab, so it stays put through a Snap Turn. Each in-cab camera of each vehicle model keeps its own, across sessions, so a passenger seat has one apart from the driver's; there is none for an Outside Camera or on foot. The Recenter Action never changes it. The player sets it with the Seat Set Action or by typing it in metres, up to half a metre each way, and resets it with the Seat Reset Action or by typing `reset`. It is part of the head-tracked view only: 2D Floating Window Mode, menus and lost head tracking show the game's own camera as before. The Virtual Hands move with the head, so they stay where the player's real hands are.
_Avoid_: Cab offset, head offset, eye offset, seat position

**Seat Set Action**:
The bindable in-engine input action that, in a cab, makes where the player's head is now the head's rest position: the Seat Offset takes up how far the head is from where it would rest, and the view is recentered as the Recenter Action does, in either Recenter mode. The player leans to where they want their eyes and presses it; the jump of the view is the only confirmation. Leaned further than the Seat Offset allows, the offset stops at its limit, the head rests as near as it can, and a short notification names the axis that stopped. It does nothing outside an in-cab camera, in 2D Floating Window Mode or while a menu is shown.
_Avoid_: Lean and set, set seat, seat adjust

**Seat Reset Action**:
The bindable in-engine input action that, in a cab, sets the Seat Offset of the in-cab camera the player is in back to nothing, so the head rests at the vehicle's own eye point, and recenters the view as the Recenter Action does. The offsets of other cameras and vehicles are kept. A short notification confirms it, unlike the Seat Set Action. It does nothing outside an in-cab camera, in 2D Floating Window Mode or while a menu is shown, and it is unbound until the player binds it in the Controls screen.
_Avoid_: Clear seat, seat default

**Outside Camera**:
Any camera of the controlled vehicle other than its in-cab camera, whether the rotatable orbit camera around the vehicle or a fixed mount such as a hitch or header camera. It receives the same 6DOF head tracking and stereoscopic presentation as the in-cab camera.
_Avoid_: Third-person view, exterior view, chase cam, outside view

**HUD Safe Area**:
The normalized viewport margin applied to the engine's global HUD anchors (`g_hudAnchor*`) that keeps 2D interface elements outside the HUD Groups, such as warnings, notifications, and other mods' HUDs, within the optical sweet spot of the VR headset.
_Avoid_: VR HUD Inset, UI padding, screen margin, HUD border

**HUD Convergence Offset**:
The alternating horizontal screen-space displacement applied across Alternate Frame Rendering (AFR) frames to render 2D interface elements at a comfortable stereoscopic depth.
_Avoid_: 3D HUD shift, eye disparity offset, stereo HUD hack

**HUD Depth**:
How far away, in metres, the HUD Groups are in the headset, 2.5 by default on a new install. The groups move back or forward together as one panel straight ahead: their layouts are set for 1.8 m, and at another depth they are drawn smaller or bigger and nearer to or further from the middle of the view by the same factor, while the HUD Convergence Offset gives them that depth. A nearer HUD Depth never pushes a group past the screen's edge. The HUD Safe Area does not move with it.
_Avoid_: HUD distance, convergence depth, HUD scale

**HUD Toggle Action**:
The bindable in-engine input action that toggles or pulses the visibility of the in-game HUD between hidden and visible states.
_Avoid_: Show HUD button, HUD keybind, UI switch

**HUD Group**:
One of the four independently placed clusters of engine HUD elements, each fixed to a home screen corner: the Map group (bottom-left), the Speedometer group with its fill levels (bottom-right), the Info group with clock and money (top-right), and the Controls group of input help (top-left). Each has its own HUD Group Margin, scale, and visibility in the Streamlined and Full HUD. The Controls group also keeps whether the player has it maximized or minimized with the game's help toggle (F1), across HUD states and sessions.
_Avoid_: HUD element, HUD panel, widget

**HUD Group Margin**:
The normalized horizontal and vertical distance from a HUD Group's home screen corner to the group's outer edges.
_Avoid_: Offset, XY position, inset

**Streamlined HUD**:
The decluttered VR presentation state that shows only the HUD Groups the player has enabled for it, by default the speedometer group.
_Avoid_: Vehicle HUD, mini HUD, compact UI, lite HUD

**Full HUD**:
The VR presentation state that shows every HUD Group the player has enabled for it, by default all four.
_Avoid_: All-on HUD, complete HUD

**Snap Turn**:
An instantaneous rotational increment applied to the player's body, the in-cab gaze angle, or an Outside Camera's orbit around the vehicle to reorient view direction without vestibular motion sickness.
_Avoid_: Quick turn, instant rotation, snap rotate, flick turn

**VR View Toggle Action**:
The bindable in-engine input action that toggles presentation between immersive stereoscopic 3D VR view and 2D Floating Window Mode.
_Avoid_: 2D toggle, screen switch, VR off button, flat toggle

**2D Floating Window Mode**:
The presentation state where in-engine 3D gameplay is rendered monoscopically to the backbuffer and presented on a 6DOF floating quad layer in front of the player.
_Avoid_: Theater mode, flat mode, cinema view, 2D mode

**Desktop Mirror Window**:
The Win32 desktop window displaying a scaled presentation of the game backbuffer while the player is in VR. The player can turn it off to save GPU time (on by default, saved): while the headset is in use it then shows black and its title says it is off and how to turn it back on, and nothing changes in the headset, menus and 2D Floating Window Mode included. It shows again by itself while the headset is asleep or not yet ready, before a savegame has loaded, and always in Pass-Through Mode.
_Avoid_: Companion window, flat window, monitor mirror, game screen, physical monitor

**Resolution Decoupling**:
The operational state where the in-engine Direct3D 12 swapchain rendering resolution is decoupled from the physical Win32 Desktop Mirror Window dimensions.
_Avoid_: Resolution override, window scaling hack, virtual resolution

**Dual Feature Context**:
A pair of independent temporal upscaler runtime handles (one dedicated to the left eye and one to the right eye) maintained by the Injector to isolate history buffers across Alternate Frame Rendering (AFR) cycles.
_Avoid_: Dual DLSS instances, stereo history buffers, split upscaler

**Per-Eye Motion Vector Correction**:
The re-aiming of the engine's motion vectors, before each per-eye upscaler evaluation, from the previous rendered frame's camera (the other eye under Sequential Dual-Pass) to the same eye's previous camera, keeping the engine's object motion. It applies to DLSS and FSR3 alike, and the `vrDlssMv*` console names cover both. See ADR-0020.
_Avoid_: MV fix, motion vector hack, MV scaling

**Cross-Eye History Poisoning**:
The corruption of temporal antialiasing and upscaling history buffers caused by alternating between left and right stereoscopic viewpoints across successive frames.
_Avoid_: Interlaced ghosting, AFR smearing, stereo trail artifact

**Eye-Stride Motion Vectors**:
Screen-space velocity vectors computed across a two-frame interval ($2\Delta t$) representing the motion of a single eye perspective rather than the inter-eye camera jump.
_Avoid_: 2-frame velocity, stride vectors, eye-hop delta

**Virtual NGX Handle**:
An opaque proxy struct allocated by the Injector that encapsulates paired underlying `NVSDK_NGX_Handle` instances for left and right eye DLSS evaluation.
_Avoid_: Dummy handle, shadow DLSS handle, fake handle

**Dual Eye Camera Nodes**:
The left- and right-eye rendering cameras of the Companion Mod, registered with the game's camera manager so the engine renders through them. Both eyes share one camera node, moved to each eye's position on alternate frames, because the temporal upscalers drop their history whenever the rendering camera changes.
_Avoid_: Split cameras, twin cameras, alternating cameras

**Discontinuity Flush**:
The deliberate signalling of the temporal upscaler reset parameter (`Reset = 1`) to discard history upon camera teleports, snap turns, recentering, or 2D/3D presentation transitions.
_Avoid_: History purge, buffer clear, DLSS reset trigger

**Cyclopean Audio Listener Node**:
The stationary in-engine transform node positioned at the midpoint between the player's eyes to which the spatial audio listener is bound, isolating spatial acoustics from alternating eye camera hops.
_Avoid_: Neutral audio node, center ear node, mono listener node

**Render Resolution**:
The width and height the engine allocates its backbuffer at, taken from the game's display settings. Under Resolution Decoupling it is independent of the Desktop Mirror Window size, so it can match the headset's per-eye resolution even when no monitor supports that size.
_Avoid_: Game resolution, screen resolution, window size

**FOV Overscan**:
The extra field of view, in percent, that the eyes are rendered with beyond what is needed to cover the headset's own FOV, so a frame the VR runtime turns to follow the head still covers the display. The HUD Groups, the HUD Safe Area and the HUD Convergence Offset shrink toward the screen centre by the same factor, so the HUD keeps its angular size, position and depth.
_Avoid_: FOV boost, zoom, border padding, supersampling

**Headset-Native Target Upscaling**:
The operational configuration where temporal upscaler output dimensions are matched directly to the decoupled OpenXR recommended eye resolution rather than the desktop mirror window.
_Avoid_: VR DLSS resolution, mirror scaling, headset supersampling target

**Single-Context Bypass**:
The operational state where dual upscaler multiplexing is suspended during monoscopic presentation (such as 2D Floating Window Mode or GUI menus) and all frames are routed to a single feature handle.
_Avoid_: Mono upscaler fallback, 2D bypass, menu pass-through

**Motion Controller**:
A tracked handheld VR input device, one per hand. The player may set it down at any time and keep driving with a Wheel Peripheral, gamepad, or keyboard.
_Avoid_: VR controller, wand, hand controller, controller (in the Interactive Control mod a "controller" is a switch or lever)

**Virtual Gamepad**:
The Xbox-style gamepad the game sees in place of the Motion Controllers' triggers, grips, thumbsticks and buttons, so that every one of them is bound in the game's own Controls screen like any gamepad. Each physical control on each hand is its own gamepad input; a binding stays with the physical hand, never with the Pointer Hand. Hand poses never go through it. While the mod itself is using an input (a menu is showing, except the pause menu's Settings page, where the player binds the pad in the Controls screen, and a Stereo Dialog, which is answered with the pad's own menu buttons, so only an input already held when it opens reads as released, until it is let go, because the answer buttons act on release; the Pointer Ray is on a Click Point, a Coupling Point or an Animated Object, the grip of a hand pointing at an object Object Grab can pick up and of a hand carrying a Held Object, a Virtual Hand is holding the Steering Wheel or a Cab Joystick, or its hand is hovering inside a Cab Joystick's grab zone with the grip released, the Tool Hand's trigger while it holds a Hand Tool), that input reads as released on it, except that an input already held when that use begins keeps its binding until it is let go. Out of the box its bindings are VR-comfortable (Snap Turn on the right stick instead of smooth look); the Recenter Action keeps the game's default, the left stick click, because the game does not fire it while it is bound to the right stick click. It is on by default; the player can turn it off, and the Motion Controllers then bind nothing.
_Avoid_: Emulated controller, fake pad, XInput pad, virtual controller

**D-pad chord**:
How the Virtual Gamepad gives the game a D-pad: while the click of the chord stick is held, pushing that stick is the D-pad in that direction and the stick reads centred. A click let go without a push is that stick's plain click (RS, or LS on the left), sent on release. The chord stick is the right stick by default; the player can move it to the left stick or turn the chord off, and then both sticks stay analog and both clicks are plain buttons. Back and a second Start do not come from it: they come, when the player turns them on, from the Valve Index trackpad press.
_Avoid_: D-pad mode, stick D-pad

**Wheel Peripheral**:
A physical steering wheel connected to the PC as a game input device.
_Avoid_: Wheel, racing wheel, steering wheel (that is the Steering Wheel in the cab)

**Steering Wheel**:
The modelled wheel in a vehicle's cab that turns as the vehicle steers. Not every vehicle has one.
_Avoid_: Wheel, cab wheel, steering (alone)

**Wheel Grab**:
Holding the Steering Wheel with a Motion Controller to steer the vehicle being driven, from its in-cab camera, by squeezing the grip with the Virtual Hand at the rim, with one hand or both. By default the Steering Wheel turns exactly as far as the hands do, so full lock may take turning hand over hand; an optional saved gain (`vrWheelGrabGain`, 0.5 to 3.0, 1.0 by default) scales how far the Steering Wheel turns for each turn of the hands, so a higher gain needs less hand-over-hand turning; while it is held, the hand's steering wins over every other steering input, and letting go hands steering back to the game, which centres the wheel as it does for any other input. It can be switched off on its own.
_Avoid_: Grab steering, hand steering, VR steering, wheel grip

**Cab Joystick**:
A joystick or lever modelled in a vehicle's cab that the game tilts to show the input of a moving tool, such as the arm or bucket of a front loader or a crane axis; the tool may belong to an attached implement instead of the vehicle. Found from the controlled vehicle's moving-tool dashboards, which name its node and its axis; the dashboards of one stick (a node per tilt direction, nested, or both on one node) make one Cab Joystick with an axis for each, so a loader joystick has the arm and the tool, and a crane joystick its crane axes. Not an Interactive Control Click Point, and not the Virtual Gamepad's thumbsticks.
_Avoid_: Controller (that is a Motion Controller), joystick (alone, a physical one), lever (alone)

**Cab Lever Grab**:
Holding a Cab Joystick with a Motion Controller, from the in-cab camera, by squeezing the grip with the Virtual Hand at the joystick and tilting it forward, back or to either side: each direction moves its own axis of the loader or crane, nothing inside a deadzone and the full movement at a full-deflection angle, both set with `vrCabControlsDeadzone` and `vrCabControlsFullDeflection`, and letting go of the grip returns the tool's input to neutral. Taking hold gives a short pulse in the hand, and the moving tool reaching its end stop a firmer one; letting go gives none. It follows the game's own rules for which tools respond (control group, Easy Arm Control, a powered vehicle, no hired helper) and is off until switched on with `vrCabControls`, independently of Wheel Grab. A hand holds one control, the Steering Wheel, a Cab Joystick or the Drive Joystick, never two: a squeeze takes the nearer of the rim and the joystick, and the other hand is free to take another. One hand can steer while the other works a joystick, and two hands hold two Cab Joysticks, such as the left and the right of a forwarder, independently.
_Avoid_: Joystick grab, lever grip, cab controls (alone, that is the switch)

**Drive Joystick**:
A vehicle's own drive stick that the game declares as its steering node (the Drivable Steering Wheel) and turns by only a small angle at full lock: the left stick of the New Holland L318, the Kubota SVL972 and John Deere's 843L and 848L. A controlled vehicle has one when its Drivable steering node turns at most 30 degrees at full lock and its rotation axis lies within 45 degrees of horizontal in the vehicle's frame; a handlebar, a steering knob or a Steering Wheel turns about a near-vertical axis or its column and has none. It always has a steering axis, and a drive axis when a `speedDir` dashboard tilts the stick or one of its ancestors (the L318 and SVL972, not the 843L and 848L): tilted forward it sends the accelerator pedal input and tilted back the brake pedal input, and it never changes cruise control itself. Part of Cab Controls (`vrCabControls`). Not a Steering Wheel, so Wheel Grab steps aside for it, and not a Cab Joystick, which moves a tool, although a hand holds it the same way: the hooks named for the Cab Joystick (`isHandHoldingCabJoystick`, `isCabJoystickHeld`, `getCabJoystickHandPose`, `getCabJoystickGrabDistance`) answer for it too, and so do the Pointer Hand and the Virtual Hand.
_Avoid_: Steering stick, drive lever, left joystick

**Pointer Hand**:
The Motion Controller currently pointing. It moves on its own to whichever Motion Controller the player is using, so neither hand is fixed as the pointer. Only the Pointer Hand casts a Pointer Ray. A hand holding the Steering Wheel, a Cab Joystick or the Drive Joystick is never the Pointer Hand, nor is the Tool Hand while it holds a Hand Tool, nor a hand carrying a Held Object, except in a menu. Squeezing the grip on foot with empty hands, while that hand points at an object Object Grab can pick up, makes it the Pointer Hand (see Object Grab).
_Avoid_: Dominant hand, main hand, laser hand

**Pointer Ray**:
The ray from the Pointer Hand that selects what the player is aiming at: a Click Point, a Coupling Point, an Animated Object, an object Object Grab can pick up, or the cursor position on a menu or 2D Floating Window Mode quad. A Click Point or Coupling Point it is aimed near comes first, the one nearest its centre when there are several; otherwise it selects the first Animated Object or object Object Grab can pick up that it hits. It starts at the index fingertip of the Pointer Hand's Virtual Hand and runs along the finger, in the world and on a menu or 2D Floating Window Mode quad alike, whether or not the Virtual Hand is drawn; it uses the relaxed finger, so curling the finger on the trigger does not move it. (Only while the Motion Controller's grip pose is not tracked does it start at the aim pose instead.) It is shown only while the Pointer Hand is tracked and in use and there is something it could select.
_Avoid_: Laser, beam, raycast, gaze pointer

**Hover Label**:
The short text drawn in the world just above the end point of the Pointer Ray, facing the head, that tells the player what the ray is on: for every target but Object Grab's, what a pull of the trigger would do to it. It exists only while the Pointer Ray is drawn and its end point is in front of the head, and it is drawn at the end point's true depth in both eyes. An Animated Object's label is its own open or close text, whichever a pull would do now, also while it moves. A Click Point's label is the action text Interactive Control itself shows for it, which follows the Click Point's state. A Coupling Point's label is Manual Attach's own action text for it, its words verbatim, then the name of the Implement it acts on, so the three close Coupling Points can be told apart. An Object Grab target's label is the name of the object, or the game's own pick-up prompt when the object has none.
_Avoid_: Tooltip, caption, hint, floating text

**Desk Mouse**:
The physical mouse on the player's desk. It and the Pointer Ray both move the cursor on a menu or 2D Floating Window Mode quad; whichever moved last controls it.
_Avoid_: Mouse (alone), PC mouse, real mouse

**Mouse Confinement**:
Keeping the Desk Mouse on the game picture while the headset is in use, so it cannot wander onto the desktop, the taskbar or another monitor and click there unseen. It holds whatever is showing (the main menu, any menu, 2D Floating Window Mode; in gameplay the game holds the mouse itself), and also while the VR runtime's dashboard is open over the game, so the dashboard's desktop view cannot take the cursor out of the game window either. It lets go while the game window does not have focus (Alt+Tab, the Win key, Ctrl+Alt+Del), while the headset is asleep or not yet ready, and in Pass-Through Mode, and holds again once the game window has focus; a Desk Mouse that is off the picture when it starts to hold comes to the middle of the picture. The title bar is not part of the game picture, so while it holds, the Desk Mouse cannot move, minimize or close the window. Nothing on screen says it holds. The player can turn it off (on by default, saved); like the Desktop Mirror Window's setting, that takes effect once a savegame has loaded, so it holds in the main menu before then.
_Avoid_: Mouse lock, cursor lock, pointer lock, mouse grab

**Stereo Dialog**:
A game dialog, named in a short list the Companion Mod keeps (for now only the fish catch dialog of the Highlands Fishing DLC), that stays in the stereoscopic view instead of getting the menu quad, so the player keeps the 3D world, head tracking, the Virtual Hands and the Tool Hand while it waits. It is a menu for the input: locomotion, Snap Turn and Wheel Grab are refused, and the Virtual Gamepad sends the Motion Controllers' buttons to it (or, without Motion Controllers, the player's own gamepad or keyboard answers it), so the dialog's own button hints answer it. The Pointer Ray does not reach it. It is drawn at a depth of its own, set by `vrDialogDepth` (2.5 m by default, apart from the HUD Depth): its root is shifted by the disparity of that depth on alternating eye frames, like the HUD Groups, and put back after each draw. In 2D Floating Window Mode, when it opens over another menu or dialog, and for any dialog not on the list, the menu quad is used as for any menu. See ADR-0032.
_Avoid_: Stereo menu, 3D dialog, in-world dialog, VR dialog

**Virtual Hand**:
A gloved hand drawn in the 3D world where a Motion Controller is held (or, while it holds the Steering Wheel, on the rim where it grabbed, turning with the wheel, or while it holds a Cab Joystick or the Drive Joystick, on the handle where it grabbed, tilting with the joystick and closed around it; while it is the Tool Hand holding a Hand Tool, closed around the tool's handle with only the index finger following the trigger), its fingers curling with the trigger and grip, one per Motion Controller, shown while that Motion Controller is in use and Motion Controllers are switched on. Like the Pointer Ray, it appears on foot, in the cab and in an Outside Camera, never in a menu or 2D Floating Window Mode; a Stereo Dialog is not a menu in this sense, so the Virtual Hands stay. Only the player holding the Motion Controllers sees their Virtual Hands; other players in multiplayer do not. The Pointer Ray of the Pointer Hand starts at the index fingertip of its Virtual Hand.
_Avoid_: Hand model, controller model, avatar hand

**Wrist Watch**:
A digital watch worn on the back of the wrist of the Virtual Hand that is not the Tool Hand (the left one by default, the right one after `vrToolHand left`; it changes wrist the moment the Tool Hand is swapped), so the player can read what they need often while keeping the HUD Hidden. It is part of the 3D world: its face is lit, so it reads in the dark, and whatever is in front of it hides it. It is worn whenever that Virtual Hand is drawn, in every HUD state, also on the Steering Wheel's rim or a joystick's handle, and so never in a menu or 2D Floating Window Mode, and only the player wearing it sees it. Its face shows the game time (24 h) and beside it the speed the game time runs at (such as `x5`); below it, while the player controls a vehicle, in any camera, the vehicle's fuel as a percentage followed by the percentages of any further fill levels, and below that its first fill level by the game's own name with a percentage (a seeder's selected seed), and on foot the farm's money instead. The fill levels are those the game's HUD lists (the vehicle's own, then its Implements' in attach order) that are not a consumable such as fuel, DEF or air, as many as fit; a line with nothing to show is left off. It is not part of the HUD: not a HUD Group or HUD state, and the HUD Toggle Action does not change it. It is switched on and off with the saved setting and console command `vrWristWatch` (on by default), and its text in the game is "VR Wrist Watch".
_Avoid_: Wrist HUD, watch HUD, smartwatch, wrist display

**Click Point**:
A clickable target the Interactive Control mod places in a cab or on a vehicle's exterior, shown as an icon. A building's doors and gates are not Click Points.
_Avoid_: IC button, hotspot, interactive point

**Animated Object**:
A door, roller door or gate of a building, or a barrier placed on the map, that the game opens and closes with an action prompt while the player stands on foot in the zone around it; the game's own term. It is not a Click Point. The player can also work it with the Pointer Ray: while standing in its zone, the Pointer Ray on one of its moving parts (touching it up close is the same as pointing at it) and a pull of the trigger does what its prompt does, opening it, closing it, or turning it back while it moves. Standing in the zones of several, the player works whichever one they point at, not only the nearest one the game's prompt offers. The ray lands with one light pulse and the pull gives a firmer one, as on a Click Point. Only one that opens and closes with a single press can be pointed at; one moved by holding a button stays on its buttons. The prompt and its bound button keep working as in the game.
_Avoid_: Door (alone), gate (alone), IC door, interactive door

**Implement**:
A machine or trailer that is hitched to a vehicle to work or be towed, such as a plough, a mower or a trailer; the game's own term. The Manual Attach mod calls them tools, but a tool here is a Hand Tool.
_Avoid_: Tool, attachment, equipment

**Coupling Point**:
One of the three places on the vehicle an Implement hitches to where the player, on foot, works the Manual Attach mod with the Pointer Ray: the hitch itself, the vehicle's PTO stub for that hitch, and its hose couplers. A pull of the trigger does one thing, what Manual Attach's own key would do for that hitch's Implement: at the hitch it attaches the Implement lined up there or detaches the one on it; at the PTO stub it connects or disconnects the PTO; at any hose coupler it connects or disconnects all the hoses together. It can be pointed at only within Manual Attach's own reach of the hitch and only where Manual Attach would offer that action; within that reach the player works the one they point at, not only the nearest one Manual Attach offers, and while the ray is on one, Manual Attach's prompts describe that hitch's Implement. A pull Manual Attach refuses (an Implement not lowered, or with its PTO or hoses still connected) shows Manual Attach's own warning. The ray lands with one light pulse and the pull gives a firmer one, as on a Click Point; nothing is drawn at it but its Hover Label. A hitch whose vehicle has no PTO stub or hose coupler of its own for it has no Coupling Point for that action, which stays on Manual Attach's key. In the cab, Manual Attach works as before. It is not a Click Point. See ADR-0035.
_Avoid_: Attach point, hitch point (the hitch is one of the three), Manual Attach Click Point

**Hand Tool**:
A tool the player carries and uses on foot, such as the flashlight, the chainsaw, the pressure washer lance, the spray can (which marks trees), the horse brush or the fishing rod (from the Highlands Fishing DLC; not "fishing pole"); the game's own term. The player gets and switches Hand Tools the game's way. Empty hands, which the game also counts as a hand tool, is not a Hand Tool here.
_Avoid_: Handtool, equipment, item, tool (alone)

**Tool Hand**:
The Motion Controller that holds the Hand Tool the player is carrying: the right one, unless the player chooses the left. While it is tracked, the Hand Tool sits in its Virtual Hand, closed around the handle, and follows it: the player aims the Hand Tool, and whatever they would otherwise target by looking, with the tool itself (the chainsaw finds a trunk the bar is laid against or into and, as in the game, one further away, a reach the player can limit to a hand's width past the tip, and cuts where the bar meets it, at the angle the wrist is rolled to; the spray can marks a tree up to about a metre from its nozzle; the horse brush cleans an animal it is touching; the fishing rod casts the way it points), its trigger uses the Hand Tool (one pull, one tree marker; hold to charge a cast, let go to throw it), and it vibrates while the chainsaw runs, the lance or the spray can sprays, the brush cleans an animal, or a fish bites or pulls on the line. A chainsaw cut keeps the height and angle it started with; taking the bar off the trunk stops it. While it holds a Hand Tool, no crosshair is drawn in the middle of the view; instead the spray can ticks when its nozzle comes onto a tree it can mark, and names its marker type when it is taken in hand or the type is changed. The fishing rod keeps its own cast meter and bite prompts. While it holds a Hand Tool it is never the Pointer Hand in the world. While it is set down or not tracked, the Hand Tool goes back to where the game itself puts it, in front of the view, and is aimed by looking again; holding the fishing rod still while its line is out does not count as setting it down. Only the flashlight, the chainsaw, the pressure washer lance, the spray can, the horse brush and the fishing rod go into the Tool Hand; every other Hand Tool, such as another mod's, stays where the game puts it. It can be switched off on its own, and Hand Tools then behave as in the game.
_Avoid_: Dominant hand, main hand, tool controller

**Cut Ring**:
The game's ring around a trunk or branch at the height the chainsaw will cut there, as wide as the cut: green where a cut is possible, red where it is not. It shows while the chainsaw has found a tree to cut and is not cutting.
_Avoid_: Cutting circle, ring selector, ring indicator, target ring

**Object Grab**:
Picking up and carrying an object with a Motion Controller, on foot with empty hands, by squeezing the grip while the Pointer Ray is on the object (touching it is the same as pointing at it from up close) and holding the grip to keep it. Either hand can grab, whichever squeezes first, even while both are in use: squeezing the grip of a hand pointing at an object that can be grabbed makes it the Pointer Hand and grabs at once; the game lets the player hold one object at a time. What can be picked up, how heavy it may be and how far away it may be are the game's own rules, including super strength. While the Pointer Hand aims with empty hands, everything the player would otherwise target by looking (picking up, the prompts on animals, vehicles and trees, the holders Hand Tools are taken from) follows the Pointer Ray instead of the head, and no crosshair is drawn in the middle of the view; the Pointer Ray shows on an object that can be grabbed, with one light pulse as it lands. A grab gives one pulse, and the hold snapping gives a sharp one; carrying gives none. Letting go while the hand swings throws the Held Object the way the hand was moving, no harder than the game's full throw; letting go of a still hand drops it. The game's own pick-up, throw, rotate and level actions keep working as bound; the game's pick-up picks up what the Pointer Ray is on and holds it the game's way, level and at its distance along the Pointer Ray, until it is pressed again, with no grip held. A grip squeezed while the Pointer Ray is on nothing that can be grabbed reaches the game as the Virtual Gamepad's binding. It can be switched off on its own; while it is off, or before a grab while the Motion Controller is set down or not tracked, the player picks up by looking, as in the game.
_Avoid_: Pickup (the baler's and loader wagon's pickup in the game), hand pickup, carry, grab (alone)

**Held Object**:
The object the player is carrying with Object Grab, such as a small bale, a bag or a pallet. It keeps the place and angle it had relative to the hand when it was grabbed, and moves and turns with the hand; a heavy one trails behind it, and pulled too hard without super strength, the hold snaps and it falls. The game's rotate and level actions turn it on top of how the wrist holds it. While the hand is not tracked it stays where the hand last was, until tracking comes back or the grip is let go. To grab again after a drop, a throw or a snap, the grip is let go and squeezed again. The game still drops it itself, such as when the player enters a vehicle or takes a Hand Tool. A hand carrying a Held Object is never the Pointer Hand.
_Avoid_: Held item, carried object, pickup
