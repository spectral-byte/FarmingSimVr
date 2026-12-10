# Decisions behind Virtual Hands and the Shipped Hand Models

Moved out of the code under [ADR-0041](0041-code-carries-no-comments.md). Related: [ADR-0025](0025-motion-controller-input-reaches-lua-as-raw-per-hand-state.md).

## Context and Decision
This record holds the non-obvious decisions behind the Virtual Hands: where they are drawn and why there, the finger curl, the fitted numbers, and the rig and export of the shipped models. They used to be comments next to the code. Each entry names the symbol or the line its comment stood at, so that a search for the symbol finds it. The wording is the comment's own: "below", "above" and "this file" mean the file in the heading, and a bare ticket number (`#164`) is a number of the old issue tracker.

### `mods/FS25_VRCompanion/src/VRCompanionVirtualHands.lua`

- **the file**:

  ```text
  FS25 VR Companion Mod: Virtual Hands

  Draws a gloved hand in the 3D world where each Motion Controller is held. The player alone
  sees them: nothing here is synchronised in multiplayer, and the hands have no collision, physics or
  shadow.

  A Virtual Hand is SHOWN exactly while all of these hold, otherwise it is hidden (never deleted, so it
  is back at once):
    * Motion Controllers are on (`vrMotionControllers`, there is no separate setting),
    * that hand is in use (VRCompanion:isHandInUse: tracked and moved within the in-use timeout),
    * its grip pose is tracked (the aim pose alone being tracked is not enough),
    * the head is placed in the world, the check the Pointer Ray uses (no menu, no 2D Floating Window
      Mode, the tracked camera is shown, no Pass-Through Mode). The engine's own head-tracking setting
      is not a gate: it reads false in the real game.

  WHERE: the hand's GRIP pose (not its aim pose, which is only the Pointer Ray's fallback: the ray starts at this
  hand's index fingertip, VRCompanion.VIRTUAL_HAND_POINTER), carried into the world by
  VRCompanion:headRelativePoseToWorld, the same transform the Pointer Ray uses. That world pose is then taken into the
  space of the ANCHOR and the hand's holder is linked below it, so the hand rides with whatever carries the head: the
  game moves a vehicle, and the camera chain with it, after the mod's update, and a hand left at a world position was
  drawn a frame's travel behind the cab (a ghost trailing the direction of travel). The anchor is the topmost node
  above the Cyclopean Audio Listener Node (the head) below the scene root: in a cab the vehicle's component (the game
  links components to the root), on foot the player's root; the scene root itself when that node is hidden. NOT the
  head or its camera nodes: hung below the head the hands vanished in the cab (headset check), and the nodes below a
  component are moved by camera logic (rotate nodes, seat suspension, the mod's own head placement) and may sit in a
  group a vehicle file marks invisible, which hides every shape below it but no camera. A change-only
  `[FS25_VR] Virtual Hands ride on <node>` line names the anchor (and why, when it is the scene root), and each hand
  logs its geometry again on a new one.
  It is placed in the update and AGAIN BEFORE EVERY RENDERED FRAME (VRCompanion:placeVirtualHandsForRender, called by
  the camera path once it placed the head), from the grip pose relative to the head as the update found it and the
  head's world pose then: the game renders some frames with no update before them (under Alternate Frame Rendering one
  update serves both eyes, a headset trace showed), so a hand placed in the update alone was a sharp copy lagging
  behind in the second eye. Placing it in the draw was too late: the hand was right at draw time and still lagged.
  Under Sequential Dual-Pass both eye passes see the same placement.
  A hand that holds the Steering Wheel (Wheel Grab, VRCompanion:getWheelGrabHandPose) or a Cab Joystick (Cab Controls, VRCompanion:getCabJoystickHandPose) is not placed at its grip pose but
  pinned to the rim point or handle point where it grabbed, turning with the wheel or joystick node's actual rotation (taken into the anchor's
  space like the grip pose, so it rides with the cab too); it stays shown however long it
  is held still (the Motion Controller module keeps a holding hand in use), and its fingers still curl with the real grip.
  A hand that holds a Hand Tool (Hand Tools, VRCompanion:isHandHoldingHandTool) has the tool's root linked below its holder
  (the tool rides along on every placement above, including the one before a rendered frame with no update), and is drawn
  closed around the handle: the middle, ring and little fingers at VRCompanion.HELD_TOOL_GRIP_CURL whatever the real grip is,
  the index finger still following the trigger. The holder is deleted only with the hands, and the tool is given back to the
  game's placement first (VRCompanion:releaseHandToolsFromHands).
  A holder deleted with the node it hung below (a vehicle deleted with the player in it) is made again, model and all.

  THE MODELS: the Gloved Hand work glove (CC BY, see models/VirtualHand_ATTRIBUTION.txt), two i3d files at
  VRCompanion.modDirectory .. VRCompanion.VIRTUAL_HAND_MODEL_LEFT / VIRTUAL_HAND_MODEL_RIGHT: the glove as a left
  hand and the same glove mirrored as a right hand (scripts/export_virtual_hand.py makes both). Both are rigged
  the same way: Wrist > Hand > one base bone per finger (VRCompanion.VIRTUAL_HAND_FINGERS), each with three curl
  joints below it, the same bone names in both. The file's first child is the hand's root node. Each file is
  loaded once per map load (on the first update with Motion Controllers on) and cloned for its hand. Each hand is
  a chain  holder -> offset node -> model clone  with the holder linked to the scene root until it is first placed,
  and below the anchor from then on (see WHERE):
    * the holder carries the placement (the grip pose) and the visibility;
    * the offset node carries the model onto the grip pose frame: VRCompanion.VIRTUAL_HAND_MODEL_TO_GRIP (a
      rotation and a translation, derived and documented there, one for each hand).
  NO NODE ABOVE OR ON THE MODEL CARRIES A SCALE. The engine skins a mesh by its bones' positions but ignores a
  scale (or a negative scale, a mirror) on an ancestor of the skinned mesh: it drew the glove at its raw size,
  about 2.5 m, while the bones were scaled. So the real-world size (the models are in metres) and the handedness
  (a mirrored second file) are in the files, and this module never calls setScale.
  Shadow casting is off on every shape of the clones. Everything is deleted again when the map unloads.
  A missing or failing model file logs one `[FS25_VR] Virtual Hands: ...` line (naming the first file that
  failed) and leaves Virtual Hands off; the Pointer Ray, Click Points and menus do not depend on it.

  FINGER CURL: each time a hand is shown, its index finger joints are rotated in proportion to the trigger and
  its middle, ring and little finger joints in proportion to the grip, both 0..1 as VRBridge.getHandState
  reports them. The thumb is never touched. The joints are those of VRCompanion.VIRTUAL_HAND_FINGERS, each found
  below its finger's base bone. The rotation a joint has when found is the model's relaxed rest pose, and the
  curl is applied on top of it: the joint's rest rotation turned about the joint's own X axis by
  FINGER_CURL_DIRECTION * value * VRCompanion.FINGER_CURL_DEGREES[segment]. FINGER_CURL_DIRECTION is -1 for this
  model: toward the palm is a NEGATIVE rotation about local X. 0 is therefore exactly the rest pose. The right
  file's bones are the left file's mirrored with their local frames kept proper rotations (the local X axis is
  negated by the mirror, so a joint's X rotation is unchanged and its Y and Z rotations change sign), so the same
  local rotation about X curls the right hand's fingers toward its palm the same way (checked offline on both
  files by scripts/check_virtual_hand_rig.ps1 -Curl). A hand that is hidden is not updated: its fingers are set again the moment it is shown. A bone the model lacks keeps its
  finger segment still (a finger without its base bone stays still altogether); the missing names are logged
  once per map, and the other fingers still curl.

  LOG: a change-only `[FS25_VR] Virtual Hands: <reason>` line says why Virtual Hands are unavailable
  (Motion Controllers off, model not loaded, head not placed in the world) and when they become
  available. Whether one hand is shown or why not is in the diagnostics only.

  PUBLIC SURFACE
    VRCompanion.VIRTUAL_HAND_MODEL_LEFT      left hand model path inside the Companion Mod
    VRCompanion.VIRTUAL_HAND_MODEL_RIGHT     right hand model path inside the Companion Mod
    VRCompanion.modDirectory                 the Companion Mod's folder (set when the mod is loaded)
    VRCompanion.VIRTUAL_HAND_FINGERS         the joint table: per curling finger its input, base bone and three joints
    VRCompanion.VIRTUAL_HAND_MODEL_TO_GRIP   { left = , right = } rotation and grip origin (metres) that carry each model onto the grip frame
    VRCompanion.VIRTUAL_HAND_POINTER         { left = , right = } index fingertip and finger direction in the grip frame: where the Pointer Ray starts and runs
    VRCompanion.FINGER_CURL_DEGREES          full curl (value 1) of segment 1, 2 and 3 of a finger, in degrees
    VRCompanion.FINGER_CURL_DIRECTION        -1: toward the palm is a negative rotation about a joint's local X
    VRCompanion.HELD_TOOL_GRIP_CURL          0..1: how far the grip fingers close around a Hand Tool's handle
    VRCompanion:getVirtualHandHolder(hand)   the node that carries a hand's placement (the grip frame), or nil: what a Hand Tool is linked below
    VRCompanion:updateVirtualHands(dt)       once per update, called by updateMotionControllers
    VRCompanion:placeVirtualHandsForRender() before every rendered frame, called by placeAndBindEyes: places the shown hands again
                       (and then placeHandToolsForRender, so the flashlight's light node follows its hand)
    VRCompanion:drawVirtualHands()           called by VRCompanion:draw: the vrVirtualHandsTrace line at draw time
    VRCompanion:resetVirtualHands()          map unload: deletes the hands and the model, forgets everything
    VRCompanion:getVirtualHandsDiagnostics() -> string   the reason and each hand's state, one line
    Console: vrVirtualHandsDiagnostics       prints the same line (also part of vrPointerDiagnostics)
    Console: vrVirtualHandsTrace [frames]    logs each shown hand relative to the rendering camera, after the update and
                                             at draw time (in VRCompanion:drawVirtualHands)
  ```

- **`VRCompanion.FINGER_CURL_DEGREES`**: The curl of one finger joint at a full pull, base to tip, in degrees, ADDED to the glove's relaxed pose (which already flexes the joints by about 3 to 9, 15 to 21 and 14 to 21 degrees). A real fist flexes a finger about 80, 100 and 65 degrees from straight; on top of the relaxed pose that would drive the fingertips into the palm, so these are less. Checked offline on the composed bones of the corrected rig (models/VirtualHandLeft.i3d and VirtualHandRight.i3d, scripts/check_virtual_hand_rig.ps1 -Curl, identical for both): at 1 the bone through each fingertip ends 0.007 to 0.026 m (0.08 to 0.30 of the glove's original units) in front of the knuckle line, and the palm plane is 0.015 m (0.17 units) in front of it, so the fingertips come to rest on the palm. The earlier 80, 100, 65 put the index tip end 0.03 BEHIND the knuckle line, 0.2 inside the hand.
- **`VRCompanion.HELD_TOOL_GRIP_CURL`**: THE HELD-TOOL POSE: a hand that holds a Hand Tool (VRCompanion:isHandHoldingHandTool) has its middle, ring and little fingers closed around the handle by this much of a full grip (0..1), whatever the real grip is; the index finger still follows the trigger. Full: the fingers rest on the palm as for a squeezed grip.
- **`METRES_PER_MODEL_UNIT`**:

  ```text
  THE MODEL-TO-GRIP OFFSET: how the model as the file holds it is carried onto the OpenXR grip pose frame (origin
  at the centre of the tube the closed non-thumb fingers form, -Z along that tube from the little finger toward
  the thumb, +X the palm normal: into the palm for a right hand, out of the palm for a left hand, so -Y runs
  toward the fingertips). One rotation and one model-space point (in metres) that must land on the grip origin,
  for each hand. No scale: the models are already real-world size (see THE MODELS above). A node between the
  holder and the model carries it (see buildHands).

  Derived from the Blender source (Gloved Hand LP.blend, inspected headless with Blender 5.2), in the
  file's own axes (the exporter's Y-up axes: x right, y up, z = -Blender y). The numbers below are in the
  glove's ORIGINAL units, the arbitrary units it was modelled in; the exported files are those units times
  0.0875 m per unit (scripts/export_virtual_hand.py, METRES_PER_UNIT), which is why the table at the end holds the
  origin as 0.0875 times the units written here:
    * AXES. The model is a LEFT hand. Its fingers run along -Z, the palm faces -Y (the back of the hand is +Y) and
      the thumb is on the +X side, so little finger -> thumb is +X. With the grip frame of a LEFT hand (+X out of
      the palm, -Z little finger -> thumb, so Y = Z x X points toward the wrist): grip X = model -Y, grip Y =
      model +Z, grip Z = model -X. That rotation is the quaternion below (qx, qy, qz, qw = -0.5, 0.5, 0.5, 0.5);
      its determinant is +1.
    * THE RIGHT HAND. Both hands' grip frames have the same axes; the right hand is the mirror image of the left
      across the grip frame's X plane (grip x -> -x). The right MODEL file is the left model mirrored across the
      model's own X = 0 plane (S = diag(-1, 1, 1), thumb on -X, palm still toward -Y, fingers still along -Z). So a
      point p of the right model is the point S p of the left model, which is at  r = R (S p - o)  in the left grip
      frame (R the rotation above, o the left grip origin), and at  S r  in the right grip frame (the grip mirror
      is the same S). The right hand therefore carries  p -> S R S (p - S o): the rotation  R' = S R S  and the
      grip origin  o' = S o  (x negated). S R S is a proper rotation (determinant (-1)(+1)(-1) = +1), and for a
      quaternion (x, y, z, w) it is (x, -y, -z, w): here (-0.5, -0.5, -0.5, 0.5), the cyclic permutation
      model (x, y, z) -> grip (y, z, x): grip X = model +Y (into the palm, the palm faces -Y), grip Y = model +Z
      (toward the wrist), grip Z = model +X (the thumb is on -X, so -Z runs little finger -> thumb). The node
      translation is -R' o' = S (-R o): the left node's translation with x negated, "the left offset mirrored
      across the grip X plane".
    * SCALE. The file is in arbitrary units: from the Hand bone (the wrist crease, z 0.525) to the tip of the middle
      finger (mesh, z -1.622) it is 2.147 units; the knuckle row of the four fingers is about 0.99 units across
      (x -0.458 .. 0.527 at the metacarpals). A real hand is about 0.19 m long and 0.085 m across, which gives
      0.0885 m and 0.0863 m per unit. 0.0875 m per unit makes it 0.188 m long and 0.086 m across. The glove mesh
      is then 0.245 m long including 0.03 m of cuff and arm stub, 0.149 m wide with the thumb and 0.057 m thick.
    * ORIGIN. The model-space point that becomes the grip origin is (x 0.04, y -0.30, z -0.40):
        - across the hand, x 0.04, the middle of the four knuckles (x -0.458 .. 0.527 at the metacarpals);
        - out of the palm, y -0.30: the palm surface is at about y -0.115 in the middle of the palm (-0.147 average
          over the palm; the back of the hand is at about +0.22), and a controller handle about 33 mm across
          (radius about 0.19 units) lies in front of it, so the tube centre is the palm surface minus 0.19;
        - along the hand, z -0.40: the knuckle joints are at z -0.62 .. -0.73 and the wrist crease at z 0.525; the
          tube lies under the proximal finger segments, about 0.25 units (2 cm) on the wrist side of the knuckles.
      The grip origin is then 0.081 m from the wrist crease and 0.02 to 0.03 m behind the knuckle row.
  UNCERTAINTY: the scale is good to about 5 percent (hands differ). The origin is an estimate of where the tube is
  for a Touch, Index or Vive controller: expect +-0.02 m along the hand (z) and +-0.01 m out of the palm (y); the
  headset check tunes it. Written below as original units times the 0.0875 m per unit the files were scaled by,
  so it can be nudged in the glove's units without redoing the arithmetic.
  ```

- **`LEFT_POINTER`**: THE POINTER RAY ON THE HAND: the Pointer Ray starts at the index fingertip of the Virtual Hand and runs along the index finger. Both are a FIXED offset in the grip frame of a hand (so they ride on the GRIP pose, through the same head-relative-to-world transform as the hand itself): the tip is the end of the glove's index finger and the direction is the unit vector from the index knuckle joint (the Lower.001 bone) to that tip. It is the RELAXED rest pose of the glove that is measured, never the curled bones, so the ray does not twitch when the trigger curls the finger. Metres, in the grip frame of the LEFT hand; the right hand is the left with grip-frame X negated, the same mirror as VIRTUAL_HAND_MODEL_TO_GRIP (grip X = out of a left palm, -Y toward the fingertips, -Z little finger to thumb). The ray applies this whenever it is placed, whether or not Virtual Hands are shown or their model loaded.

  Derived by scripts/derive_virtual_hand_pointer.py (Blender 5.2, headless, on Gloved Hand LP.blend, the same file and the same model-to-grip rotation and origin as above; re-run it when VIRTUAL_HAND_MODEL_TO_GRIP changes):

  - the index finger is the set of mesh vertices whose strongest skin weight is Lower.001, Middle.001 or Top.001 (188 vertices); every pose bone is the identity, so the mesh is the relaxed rest pose the .i3d bones compose to;
    - the tip is the centre of the last 3 mm of that mesh along the finger (9 vertices; the single furthest vertex is 1.3 mm from it), at model (0.0476, -0.0210, -0.1255) m in the file's axes; the knuckle joint (Lower.001) is at model (0.0330, 0.0048, -0.0543) m, so the finger from knuckle to tip is 0.077 m long (a real index finger from the knuckle joint is 0.07 to 0.08 m);
    - both carried onto the grip frame by R (p - o) with the LEFT_MODEL_TO_GRIP rotation and origin below: the tip at (-0.0052, -0.0905, -0.0441) and the knuckle at (-0.0311, -0.0193, -0.0295) (the model's bone, as the Virtual Hand puts it there), the direction (0.3349, -0.9232, -0.1885). The finger therefore runs 22.6 degrees off the grip frame's -Y toward +X, because the relaxed glove finger is curled a little toward the palm.

  UNCERTAINTY: the direction does not depend on how the tip is defined to within about 1.4 degrees (to the furthest vertex 0.7, to the end of the Top.001 bone 1.4); measured to the Top.001 joint origin instead it would be 6.4 degrees off, which is why the joint is not used. The tip is good to about 5 mm (the glove finger is 10 mm across). Whether the glove's fingertip sits where the player's real fingertip is depends on the same estimate of the grip origin as the hand itself (+-0.02 m along the hand, +-0.01 m out of the palm, see above), which the headset check tunes. A test checks this table against the model's knuckle bone in the grip frame.

- **`VRCompanion.FINGER_CURL_DIRECTION`**: Which way a curl turns a joint about its own X axis for THIS model: -1, a NEGATIVE rotation about local X is toward the palm (+1 would be the opposite model). The Gloved Hand's bones run along their local -Z, each bone's X axis is the side axis of its finger (perpendicular to the segment, in the plane of the palm), and its relaxed rest pose already flexes every finger joint a little in the NEGATIVE direction (index Lower.001 -5.9, Middle.001 -14.8, Top.001 -21.2 degrees about X relative to the parent). The Blender file agrees: the same bends are toward the side the palm faces (-Z in Blender, -Y in the file). Checked offline on the composed bone transforms of the file: turning a joint by a NEGATIVE angle about its local X moves the rest of the finger toward -Y, the palm side, for all four fingers (the local X axes lie within 25 degrees of the file's X axis, the most for the splayed little finger, and are exactly perpendicular to their segments). Flip this one number if a headset check shows fingers bending back. The right file's bones are the left's mirrored with proper-rotation frames, so the sign is the same for both hands: the offline check folds the fingers of both files and both go toward the palm.
- **`VRCompanion.VIRTUAL_HAND_FINGERS`**: THE JOINT TABLE: the fingers that curl, the analog input of the Motion Controller that drives each, and the model's own names for the bones. `base` is the finger's base bone and `joints` are its three curl joints, base to tip (segment 1, 2 and 3). The thumb is left out on purpose: it stays as the model rests. The thumb's own bones are called Lower, Middle and Top, so a joint is only ever looked for below its finger's base bone, never by its name across the whole hand. A test checks this table against models/VirtualHandLeft.i3d.
- **`discardScene`**: Drops everything this module put into the scene. A Hand Tool hangs below a holder (VRCompanionHandTools.lua): it goes back to the game's placement first, so that deleting the holder does not delete the tool with it.
- **`applyModelToGrip`**: Sets a node to carry a hand's model onto the grip pose frame (VRCompanion.VIRTUAL_HAND_MODEL_TO_GRIP): the model point gripOrigin ends at the node's origin and the model's axes are turned onto the grip axes. The node carries only a rotation and a translation, never a scale: the models are in metres.
- **`applyModelToGrip`, `local tx, ty, tz = VRCompanion.rotateVectorByQuaternion(...)`**: a point of the model is carried to rotation \* (point - gripOrigin) in the grip frame, so the node's own translation is -rotation \* gripOrigin
- **`buildHands`, `offset`**: holder (the grip pose) -> offset node -> model clone. No node carries a scale (see THE MODELS): the offset node only turns and moves the model onto the grip frame, with the offset of this hand.
- **`curlFingers`, `if holdsTool and joint.input == "grip" then value = VRCompanion.HELD_TOOL_GRI...`**: Closed around a Hand Tool's handle, or a held Cab Joystick's (`updateHand` passes `holdsTool` for both), whatever the real grip is; the index finger still follows the trigger.
- **`bodyAnchor`**: The node the hands ride on (see WHERE): the topmost node above `head` (the listener) below the scene root, a vehicle's component in a cab and the player's root on foot; the scene root when that node is hidden or there is none. Also why it is the scene root, or nil.
- **`pinToHeldControl`**: A hand holding the Steering Wheel (Wheel Grab) or a Cab Joystick (Cab Controls) is drawn pinned to the rim or handle where it grabbed: its world pose replaces the grip pose's in `world`. The Steering Wheel is asked first (which hand takes which is the arbitration of Wheel Grab and Cab Controls, ADR-0061).
- **`updateHand`, `relative`**: The grip pose relative to the head, for the draws until the next update (VRCompanion:drawVirtualHands).
- **`VRCompanion:getVirtualHandHolder`**: The node of a hand's Virtual Hand that carries its placement (the grip pose frame): what a Hand Tool is linked below (VRCompanionHandTools.lua). nil without the hand (the model is not loaded, or the node is gone). The node is there whether or not the hand is shown.
- **`describeEngineGeometry`**: What the engine itself reports about one hand's nodes (world positions and scale), for a headset check that finds the hand the wrong size or in the wrong place. Needs the engine's node query functions; says so when it has none.
- **`traceHands`**: vrVirtualHandsTrace [frames] For the next frames (default 16), logs each shown hand's position in the space of the camera rendering the frame, at the end of the update, after the camera path placed it for a rendered frame (placeVirtualHandsForRender) and at draw time (VRCompanion:drawVirtualHands), with the eye the frame renders, the camera's position in the anchor's space and the frame counter. A hand drawn stale in one eye shows as a hand-in-camera position that differs between the eyes, or between the update and the draw.
- **`VRCompanion:placeVirtualHandsForRender`**: Called by VRCompanion:placeAndBindEyes once it has placed the head (the Cyclopean Audio Listener Node) for a frame, which happens before every frame the engine renders. The game may render a frame with no update before it (under AFR the mod's update runs once per eye pair, so the second eye is rendered after the vehicle moved again: a hand placed only in the update was a sharp copy lagging behind in that eye; placed in the draw it was right at draw time but still lagged, so the draw comes too late for the frame). So each shown hand is placed again here, from its grip pose relative to the head as the update found it (head and hand poses are one snapshot per eye pair) and from where the head is in the world now; a hand holding the Steering Wheel from the rim as it is now.
- **`VRCompanion:placeVirtualHandsForRender`, `self:placeHandToolsForRender()`**: What rides in a hand and is placed by the game's update (the flashlight's light node) follows the hand for this frame too.
- **`registerSubsystem "virtualHands"`**: Registered with the core (the registry is documented in VRCompanionCore.lua). No update hook: updateVirtualHands runs from the Motion Controller poll (after the Menu Pointer, before the Virtual Gamepad's uses). Unload runs in reverse file order: after the Virtual Gamepad and Wheel Grab, which do not touch the hands, and after Hand Tools (their file follows this one, so they reset first), so a tool is given back before the hands it hangs below are deleted; discardScene gives it back too (releaseHandToolsFromHands).

### `scripts/check_virtual_hand_rig.ps1`

- **the file**:

  ```text
  .SYNOPSIS
      Offline check of the Virtual Hand models' skeletons: composes the bone transforms of both .i3d files the way the
      engine does and compares them with the armature of the source Blender file, scaled to metres and, for the right
      hand, mirrored.

  .DESCRIPTION
      The engine takes the bind pose of a skinned shape from the world transforms of its bone nodes as loaded
      (the .shapes file holds no bind matrices), so the skeleton the .i3d composes to must be the skeleton the mesh
      was modelled around. The first export of the Gloved Hand was not: the GIANTS Blender exporter wrote every
      bone with 90 degrees too little about X, the 90 degree turns piled up down each finger, and the composed
      wrist-to-fingertip chain was 0.46 model units long instead of 2.25 (0.040 m instead of 0.197 m in the game).

      The engine also ignores a scale (or a mirror) on a node above a skinned mesh, so the models carry their size
      and handedness themselves: VirtualHandLeft.i3d is the glove scaled to metres (0.0875 m per model unit) and
      VirtualHandRight.i3d is that mirrored across the model's X = 0 plane, with the same bone names.

      This script reads each model, composes every bone's world matrix (Euler angles in degrees, R = Rz * Ry * Rx, the
      convention the exporter writes; the check also composes R = Ry * Rx * Rz and reports how far the two disagree),
      and checks:
   every bone is within -Tolerance metres of where the Blender armature has it at rest (the numbers are the
          bone heads of "Gloved Hand LP.blend" in the exporter's Y-up axes: x, z, -y, times 0.0875, with x negated
          for the right hand),
   the wrist to the first joint of the index and middle fingertip segments ("Top.001", "Top.002") is about
          0.197 and 0.204 m,
   no finger spirals: its chain runs nearly straight from the Hand bone to its Top joint,
   every bone's local rotation is a proper rotation with small bends: the right file's rotations are the left
          file's with the Euler Y and Z angles negated (a mirrored rig), and no rotation is a 90 degree pile-up.
      It exits with 1 when a check fails. With -Curl it also folds the fingers by VRCompanion.FINGER_CURL_DEGREES
      (read from VRCompanionVirtualHands.lua) and prints where the fingertips end up relative to the palm for each
      hand; a curl that does not move the fingertips toward the palm (-Y) fails.

      Run it from the repository root:  powershell -File scripts\check_virtual_hand_rig.ps1 [-Curl] [-Quiet]
      The same expectations are asserted by CompanionModTest (test_virtual_hands.cpp), which runs in CI.
  ```

- **`$limit`**: the thumb base is turned about 106 degrees about Y by the glove's modelling
- **`$expectedDeg`**: the mirror D R D: Euler X stays, Y and Z change sign
- **`Check (($tips[0.2][1] - $tips[0.0][1]) -lt -0.0005 -and ($tips[0.2][2] - $tip...`**: a fifth of a curl is a small bend: the tip must move toward the palm (-Y) and toward the wrist (+Z)

### `scripts/export_virtual_hand.py`

- **`METRES_PER_UNIT`**: the model's units to metres: 0.188 m Hand bone to middle fingertip, 0.086 m across the knuckles
- **`settings.i3D_binaryFiles = False`**: the converter is run below, after the text is adjusted
- **`dcc.isNodeVisible = lambda name: not bpy.data.objects[name].hide_get() and no...`**: Headless Blender has no 3D viewport for the exporter's visibility query.
- **`transform_model`, `linear = matrix.to_3x3()`**: Everything is read before any bone moves (moving a bone moves the heads of its connected children, so reading a head afterwards would transform it twice). z_axis is the bone's roll axis in armature space.
- **`transform_model`, `bone.align_roll(planned[bone.name][2])`**: the mirror maps Y (along the bone) and Z; the bone's X is then fixed by Y x Z = -S x, a proper rotation
- **`report_size`, `length = (bones["Top.002"] - bones["Wrist"]).length`**: Blender Z-up: fingers along +Y; the metric of the file is the same (rotations only)

### `tests/test_virtual_hands.cpp`

- **`CompanionModTest.AVirtualHandRidesWithTheCabWhenTheVehicleMovesAfterTheModsUpdate`**: In the game the vehicle moves AFTER the Companion Mod's update in a frame, and its camera (and the head with it) follows before the frame is drawn. A hand placed at a world position in the update would then be drawn where the cab was, a frame's travel behind: a ghost trailing along the direction of travel. The hand must ride with the cab.
- **`CompanionModTest.AVirtualHandIsShownAndRidesWithTheCabWhenTheCabCamerasHangInAnInvisibleGroup`**: A vehicle file may keep its cameras in a transform group marked invisible: a camera there still renders, but a shape below it is hidden. The head hangs below the cab camera's parent, so a hand linked below the head would vanish in such a cab. It hangs below the deepest visible node above the head instead, and still rides with the cab.
- **`CompanionModTest.AVirtualHandIsStillShownWhenTheNodeCarryingTheHeadIsHidden`**: A component hidden as a whole leaves the hands nothing visible to ride on in the vehicle: they stay at the scene root.
- **`CompanionModTest.AVirtualHandIsPlacedAgainWhenAFrameIsRenderedWithoutAnUpdateAfterTheVehicleMoved`**: The game runs the mod's update once per AFR pair but renders each eye: the second eye's frame is rendered after the vehicle moved again with no update between (vrVirtualHandsTrace, headset check). A hand placed only in the update was a sharp copy lagging behind in that eye, and placing it in the draw came too late for the frame (the hand was right at draw time in both eyes, the copy stayed). The camera update, which places the eyes before every rendered frame, places the hands too.
- **`CompanionModTest.VrVirtualHandsTraceLogsEachShownHandRelativeToTheRenderingCameraAfterTheUpdateAndAtDrawTime`**: A hand drawn stale in one eye only (a headset check under AFR) is found by where it is relative to the camera that renders each frame: vrVirtualHandsTrace logs that after the update and again at draw time, with the eye, for the frames asked for, then stops by itself.
- **`CompanionModTest.TheRightVirtualHandIsTheLeftHandMirroredAcrossTheGripFrameWithNoScaleAnywhereAndNeitherCastsShadows`**: The engine ignores a scale (a size or a mirror) on a node above a skinned mesh, so the hands are real-world size and handed in the FILES: the left Virtual Hand is the left file, the right one the right file (the left model mirrored across the model's X plane). The result in the grip pose frame is still the mirror image across the grip frame's X plane (both hands' grip frames have the same axes), which turns a left hand into a right hand and leaves the finger and thumb directions of the frame alone. Nothing at or above a model is scaled, and nothing is mirrored by a negative scale.
- **`CompanionModTest.BothVirtualHandsSitInTheGripPoseFrameAtRealHandSize`**: The grip pose frame (OpenXR, as ticket #84 states it): origin at the centre of the tube the closed non-thumb fingers form, -Z from the little finger toward the thumb, +X the palm normal pointing INTO the palm for a right hand (so out of the palm for a left hand). The fingers then point along -Y. The hand is real-world size.
- **`ComposedBonePositions`**: The world position of every bone of an .i3d's scene, composed the way the engine composes node transforms: translation and rotation in degrees (Euler, R = Rz \* Ry \* Rx when zyx is true, the convention the GIANTS exporter writes, else R = Ry \* Rx \* Rz) of each TransformGroup below its parent. The scene's first group (the hand's root) is the identity. The skinned mesh's bind pose is this composed skeleton (the .shapes file holds no bind matrices), so it is the skeleton the mesh was modelled around or the hand is distorted in the game. extraXDegrees turns the named bones further about their own X axis (a finger curl). Besides each bone's position the result holds the point endLength along its -Z axis (the way the bones run) under "\<bone>@end". The models are in metres, so positions and lengths are metres.
- **`kMetresPerUnit`**: The shipped models are the Gloved Hand in metres: its original units times this (VRCompanion's scale is gone, the files carry the size). The right file is the left one mirrored across X = 0.
- **`CompanionModTest.TheShippedModelsBoneTransformsComposeToTheSkeletonTheMeshWasModelledAroundInMetres`**: The Gloved Hand's bones as the Blender armature has them at rest ("Gloved Hand LP.blend": each bone's head, in the exporter's Y-up axes x, z, -y), in the mesh's original units. The models' bone transforms must compose to these times 0.0875 m per unit, mirrored across X = 0 for the right hand.
- **`CompanionModTest.TheShippedModelsAreRealHandSizeWristToFingertipChainAsLongAsTheMeshAndNoFingerSpirals`, `EXPECT_NEAR(Distance(bones.at("Wrist"), bones.at("Top.001")), 0.197, 0.005);`**: 2.25 and 2.33 units times 0.0875 m per unit: 0.197 and 0.204 m, the length of a real hand from the wrist to the middle fingertip joint. The first export of the model composed to 0.46 units (0.040 m): a fifth of the mesh.
- **`CompanionModTest.TheRightModelFileIsTheLeftOneMirroredWithTheSameBonesAndNoNodeOfEitherCarriesAScale`**: The size and the handedness are in the files: no node of either model carries a scale (the engine ignores one above a skinned mesh), and the right model is the left one mirrored across X = 0 with the same bone names and the same parents, each bone's rotation D R D (Euler X as it was, Euler Y and Z negated: a proper rotation, a small bend like the left one's, never a 90 degree pile-up) and each position with its x negated.
- **`CompanionModTest.AFullCurlOfEachShippedModelFoldsEveryFingerTowardThePalmAndRestsItsTipOnIt`**: The curl the mod applies (VRCompanion.FINGER_CURL_DIRECTION \* FINGER_CURL_DEGREES about each joint's own X), played on the shipped models' composed bones, for both hands. The models' axes: fingers run along -Z, the palm faces -Y in BOTH files (the right file is mirrored across X, which leaves Y and Z alone). The knuckle line of the fingers is 0.17 units (0.015 m) behind the palm plane (the palm surface is at y -0.115, the knuckles at 0.055). One direction number serves both hands because the right file's bone frames are proper-rotation mirrors of the left's.
- **`CompanionModTest.AFullCurlOfEachShippedModelFoldsEveryFingerTowardThePalmAndRestsItsTipOnIt`, `tipFront`**: the tip rests on the palm: 0.05 to 0.45 units (0.004 to 0.039 m) in front of the knuckle line (the palm plane is at 0.17 units), not through the back of the hand (an earlier 80, 100, 65 degrees ended the index tip behind the line)
- **`CompanionModTest.TheRaysFingertipAndDirectionAreTheIndexFingerOfTheGloveFromItsKnuckleInBothGripFrames`**: The Pointer Ray starts at the index fingertip of the glove and runs along its finger from the knuckle (VRCompanion.VIRTUAL_HAND_POINTER). The table is derived offline from the glove's mesh with the same model-to-grip offset the hand is drawn with, so it must still agree with the knuckle bone, as the hand puts it into the grip frame, and with the glove's mesh. Nudging VIRTUAL_HAND_MODEL_TO_GRIP without deriving the table again fails here.

### `mods/FS25_VRCompanion/models/WristWatch.i3d`

The Wrist Watch's model (spectral-byte/FarmingSimVr-issues#339 of spec spectral-byte/FarmingSimVr-issues#338): a case, a dark face and a strap, built from boxes and an elliptical band by `scripts/build_wrist_watch.py` and checked by `scripts/check_wrist_watch_model.ps1`. Our own work under the project's licence, so it has no attribution file. Every number below is provisional until the headset check.

- **The frame.** In the file's own axes (the engine's, Y up as the exporter writes them):
  - the scene's first node is the root `wristWatch`, with no translation, rotation or scale: the model's frame is the file's;
  - the origin is the centre of the strap loop, the axis of the wrist, straight below the centre of the face;
  - +X runs along the forearm (across the strap's width); the text lines read along +X;
  - +Y runs across the wrist and up the face: the top of the text points to +Y;
  - +Z points out of the face: the face looks along +Z, and its surface is at z 0.0415.
- **One model for both wrists.** The case, the face and the strap are centred on the origin in X and Y, so the model is symmetric about its X = 0 and Y = 0 planes. Turned 180 degrees about Z it is the same shape, so the placement on a wrist can make the text read either way along the arm by a rotation alone, with no scale and no mirror. Nothing in the file carries a scale, a mirror or a skin: the size is in the vertices (the engine ignores an ancestor's scale on skinned meshes, see THE MODELS above, and the same rule is kept here).
- **The sizes** (metres, measured on the built mesh):
  - face 0.040 along X by 0.034 along Y, a 0.0005 plate on the case top (z 0.041 to 0.0415);
  - case 0.044 by 0.038 (a 0.002 bezel round the face), z 0.029 to 0.041;
  - strap: an elliptical band round the X axis, inner semi-axes 0.039 across (Y) and 0.0305 deep (Z), 0.0025 thick and 0.020 wide along X;
  - the whole watch 0.044 (X) by 0.083 (Y) by 0.0745 (Z).
- **Why the strap is that size.** It fits over the Gloved Hand's cuff with about 2 mm to spare. Measured headless in Blender 5.2 on `Gloved Hand LP.blend` scaled by 0.0875 m per unit, in the left model file's axes (fingers along -Z, back of the hand +Y, thumb on +X): the cuff's flared rim, the widest part of the glove at z 0.068 to 0.077, spans x -0.031 to 0.043 (0.073 across) and y -0.025 to 0.032 (0.057 deep); just in front of it, z 0.059 to 0.068, it is 0.072 by 0.050; the wrist crease (the Hand bone) is at z 0.046. The starting point of the placement: the watch origin on the left glove model point (0.006, 0.004, 0.064), the watch's +Z along the glove's +Y (the back of the hand), its X along the glove's Z and its Y along the glove's X. The right glove is the left mirrored in X, so the point is (-0.006, 0.004, 0.064) there.
- **The text-line nodes.** Three TransformGroups, direct children of the root, with no rotation and no scale. Each is the centre of its line's box, 0.0003 above the face surface so the glyphs do not fight it for depth:
  - `textLine1` at (0, 0.010, 0.0418), the top line;
  - `textLine2` at (0, 0, 0.0418), the middle line;
  - `textLine3` at (0, -0.010, 0.0418), the bottom line.

  Each line's box is 0.036 along X (about 10 characters at 3.6 mm, 12 at 3.0 mm; see `WRIST_WATCH_LINE_CHARACTERS` below) and up to 0.0085 along Y (the lines are 0.010 apart). The game's `CharacterLine.setText` lays the characters of a string out at increasing x below its root, sized in x and y and at z 0, so a character line linked below one of these nodes lies in the face's plane, reads along +X with its top toward +Y, and reads unmirrored from +Z, the side the face looks to. Its default alignment is `RenderText.ALIGN_RIGHT` and `VERTICAL_ALIGN_BOTTOM`: text centred on the node needs `ALIGN_CENTER` and `VERTICAL_ALIGN_MIDDLE`; `ALIGN_LEFT` starts the text at the node, so a left-aligned line starts 0.018 to the -X side of it.
- **The materials.** `watchCase` (grey 0.06), `watchFace` (0.01, near black) and `watchStrap` (0.02), none of them emissive: only the text is lit. No shape casts shadows.
- **The measured size as user attributes.** The `.i3d.shapes` file is GIANTS' binary shapes format, which a script cannot read, and the `.i3d` holds no vertices. So the build script measures the mesh it built (the face, and the whole watch, in the file's axes) and writes those numbers as float user attributes on the root: `faceWidth`, `faceHeight`, `faceSurface` (z of the face's surface), `sizeX`, `sizeY`, `sizeZ`. The check reads them.

### `scripts/build_wrist_watch.py`

- **the file**: builds the Wrist Watch in an empty scene and exports it with the GIANTS exporter, headless. Run it with Blender 4.4 or newer (5.2 is what built the shipped files) with the GIANTS exporter add-on (`io_export_i3d_10_0_2`) installed and enabled:

  ```text
  blender -b --python scripts/build_wrist_watch.py -- <output folder>
  ```

  It deletes every object, mesh and material of the startup scene, builds the watch, prints the sizes it measured and writes `<output folder>/WristWatch.i3d` and `WristWatch.i3d.shapes` (the converter, `i3dConverter.exe` from the add-on's folder, packs the shapes). Check the output with `powershell -File scripts\check_wrist_watch_model.ps1 -ModelsDirectory <output folder>`, then copy both files to `mods/FS25_VRCompanion/models`. A rebuild writes the same `.i3d` byte for byte; the `.shapes` bytes differ from run to run though the shapes do not.
- **`to_blender`, `to_file`**: the geometry is written in the file's axes and turned into Blender's (Z up) for the build: file (x, y, z) is Blender (x, -z, y), and the exporter turns it back.
- **`make_material`, `principled.inputs["Emission Color"]`**: Blender's Principled BSDF has a white emission colour with a strength of 0, and the exporter writes the colour without the strength (`emissiveColor="1 1 1 1"`), which would light the whole watch. Black writes no emissive colour.
- **`make_object`, `bmesh.ops.recalc_face_normals`**: every part is a closed solid, so recalculating the normals turns every face outward whatever order its corners were listed in.
- **`export`, `castsShadows`**: the exporter writes `castsShadows="true"` on every shape; the watch casts none, so the text is changed before the converter runs (the same change the Virtual Hand export makes).

### `scripts/check_wrist_watch_model.ps1`

- **the file**: the offline check of the shipped Wrist Watch, run like the Virtual Hand rig check (`powershell -File scripts\check_wrist_watch_model.ps1 [-ModelsDirectory <folder>] [-Quiet]`, and in CI). It reads `WristWatch.i3d` and fails, naming the node, the material or the number, when:
  - the shapes file it names is missing or empty;
  - the scene's first node is not the TransformGroup `wristWatch`, or that root is moved or turned;
  - the root lacks a direct child Shape `case`, `face` or `strap`, or TransformGroup `textLine1`, `textLine2` or `textLine3`;
  - any node carries a scale other than 1;
  - any shape casts shadows, or any material is emissive;
  - a measured size is missing, the face is not 0.040 by 0.034 within 0.002 (`-FaceWidth`, `-FaceHeight`, `-Tolerance`), or the whole watch is smaller than its face or larger than 0.12 in any axis (a model in the wrong units);
  - a text line is turned, does not fit a 0.006 high line on the face, is not just above the face surface (by more than 0 and at most 0.001), or is not above the next one by at least a line.

  `scripts/test_check_wrist_watch_model.ps1` runs it on the shipped files and on altered copies. When Blender is found (`BLENDER`, the PATH, or a `Blender Foundation` folder under Program Files) its last case runs `scripts/build_wrist_watch.py` into a scratch folder, runs the check on the output and compares the rebuilt `WristWatch.i3d` with the shipped one, line endings aside (a checkout may turn them into CRLF); without Blender it prints a `SKIP` line naming the reason, so CI, which has no Blender, is unaffected.

### `mods/FS25_VRCompanion/src/VRCompanionWristWatch.lua`

The Wrist Watch worn and showing the game time (spectral-byte/FarmingSimVr-issues#340 of spec spectral-byte/FarmingSimVr-issues#338). Every number below is provisional until the headset check.

- **the file**: the `wristWatch` Companion Mod Subsystem, listed after `VRCompanionVirtualHands.lua` in `modDesc.xml` and in `CompanionModLoadOrder()`, so that its `update` hook runs after the `motionControllers` update has placed the hands, and its `mapUnload` runs before theirs. `mapLoad` loads the model file once; `update` is `VRCompanion:updateWristWatch`; `mapUnload` deletes the clone and the file. The switch `vrWristWatch` (spectral-byte/FarmingSimVr-issues#343) is in the file too: see the entries below.
- **`updateWristWatch`, `link`**: the watch is linked below the Virtual Hand's holder, the node `placeVirtualHandsForRender` moves before every rendered frame, and is never placed by this file. So it follows the hand in both eyes, under Alternate Frame Rendering and Sequential Dual-Pass, on a frame rendered with no update, and on the Steering Wheel's rim and a Cab Joystick's handle (the holder is pinned there), and it is shown and hidden by the holder's visibility, for every reason the hand is. While the watch is on, nothing in this file shows or hides it: `wearOnWrist` and `hideWatch` call `setVisibility` for the switch only (see `setWristWatchEnabled`).
- **`updateWristWatch`, `wristHand`, `wristWatchWrist`**: the watch is worn on the wrist the player chose with `vrWristWatch left` or `right` (left by default), and the Tool Hand does not move it. It first followed the Tool Hand (the wrist the Tool Hand left free, `1 - self:getToolHand()`); after the first headset check the user asked for a fixed wrist chosen by the command, so a watch can be worn on the Tool Hand's wrist too. The wrist is read every update, so a load of the saved setting moves the watch within the update that follows. The watch is relinked only when the hand changed or its parent is not the holder (`wearOnWrist`: `link`, `setTranslation`, `setQuaternion`): an update that changes nothing relinks and places nothing, and asks the engine only `getParent` and `entityExists`. `wristHand` is the one function that turns the setting into a hand (`WRIST_HANDS`; `nil` for `off`), for the update and for the report of `vrWristWatch`; the hand names come from `VRCompanion.Grab.HAND_NAMES`, looked up when used because the Grab file loads after this one.
- **`WRIST_WATCH_PLACEMENT`**: the watch's pose in the grip frame (the holder's), worked out from the model's frame and the glove suggestion in the model's entry above and the model-to-grip offset of `VIRTUAL_HAND_MODEL_TO_GRIP`:
  - position: the glove point (0.006, 0.004, 0.064) of the left file, which the offset takes to (-0.03025, 0.099, -0.0025) in the grip frame;
  - axes, in the left file's own axes: the face looks out of the back of the hand (+Y), the text top is away from the thumb (-X) and the text reads toward the fingers (-Z); in the grip frame that is the quaternion (0.5, -0.5, -0.5, 0.5), the face looking along grip -X;
  - the right wrist is `mirroredAcrossX` of that: the position with x negated and the rotation (x, -y, -z, w), which is (0.5, 0.5, 0.5, 0.5). A mirror image of a frame is improper, so one axis has to flip to keep the text unmirrored; the flipped one is the reading direction, which on the right wrist runs toward the elbow. That is what reads left to right with the right forearm across the chest and the hand pointing left, as the left one does with the hand pointing right, and the text is upright (its top away from the body) on both.
  - the model carries no scale, and neither do the placement, the holder or the offset nodes: the rule of the Virtual Hand models (the engine ignores an ancestor's scale on a skinned mesh). The glyph shapes of a `CharacterLine` are scaled by the engine itself in `setText`; they are below the text-line nodes, which are not.
- **`buildWatch`, `fontMaterial`**: the face's text is the game's `CharacterLine` on the `DIGIT` font material, linked below the model's `textLine1..3` nodes, three lines of twelve characters (`WRIST_WATCH_LINE_CHARACTERS`) centred on their nodes (`ALIGN_CENTER`, `VERTICAL_ALIGN_MIDDLE`), 0.005 m high (`WRIST_WATCH_TEXT_SIZE`), in a pale colour with an emissive scale of 0.6 so the glyphs stay lit in the dark (the weighing station's display uses 0.2 for a sunlit scale). All three lines are made when the face is built; the time, the money and the vehicle lines only write text into them. `DIGIT` and not `GENERIC` because the numbers of the face are what it is for and it draws a lowercase letter as the uppercase one; the glyph set has no `$`, no umlaut and no `/` in any font, which the tickets that show money and fill type names have to deal with (spectral-byte/FarmingSimVr-issues#341, spectral-byte/FarmingSimVr-issues#342).
- **`WRIST_WATCH_TEXT_SIZE`, `WRIST_WATCH_LINE_CHARACTERS`: 5 mm and 12 characters (the user's choice after the first headset check, 2026-12-10)**: the first build had 6 mm text and 10 characters. The character count is the number of glyphs a `CharacterLine` is made with, not a limit of the game; 10 came from the model's 0.036 m line box and a guessed glyph advance of 0.6 of the text height (3.6 mm), which was never measured on the DIGIT font. At 5 mm the same guess gives 3.0 mm a glyph and twelve in the box, so a full line (`14:35 x120` is ten) should come near the edges of the 0.040 m face without running past them; the headset check (spectral-byte/FarmingSimVr-issues#344) is where the guess is confirmed or the count adjusted. Every rule that fits text to a line (the fill line's cut, the money's shortening, the time scale's room) reads `WRIST_WATCH_LINE_CHARACTERS`, so the count is changed in one place.
- **`buildWatch`, `state.fontLogged`**: `g_materialManager:getFontMaterial` answers nil until the game has loaded its fonts after the map, so a missing font is not a failure: there is no watch, one line `[FS25_VR] Wrist Watch: the font DIGIT is not available (yet)...` is logged, and every update asks again until the font is there. The model file is loaded in `mapLoad`, the clone and the lines only when the font exists.
- **`loadModel`, `fail`**: a missing engine function, a missing file, a file that fails to load or holds no node, and a clone that fails each log one line `[FS25_VR] Wrist Watch: <cause>` once and leave no watch; the Virtual Hands and the Pointer Ray do not depend on it. A build of the face that raises deletes the clone and is the same kind of failure.
- **`writeTime`, `writeLine`**: the face is rewritten only when it changed. `writeTime` compares the integer hour, the minute and the time scale with the last ones written and builds the line only when one differs; `writeLine` compares the text with the one the line holds and calls `setText` only when it differs, so each source of text calls `writeLine(index, text)` after its own cheap comparison of raw values. An update in which nothing changed allocates nothing (`test_per_update_allocations.luau`). No environment, or an hour or minute that is not a number, leaves the face as it was.
- **`readTimeScale`, `timeText`, the speed of the game time beside the clock (asked for by the user after the first headset check, 2026-12-10; not in spectral-byte/FarmingSimVr-issues#338)**: line 1 is `HH:MM`, a space and `x` with the speed the game time runs at, `14:35 x5`, the way the game's own HUD names it. The speed is `g_currentMission:getEffectiveTimeScale()`, the value the game's own scripts multiply their time by (`BaleManager`, `VehicleSystem`, `LoadTrigger`); the HUD's clock code is stripped from the readable source, so whether it shows the same value (it may differ while the player sleeps or the game is paused) is to be seen in the headset. A whole scale is written without decimals (`x120`), any other with one (`x0.5`); the DIGIT font draws the lowercase `x` as the capital. `14:35 x120` takes ten of the twelve characters; a scale that leaves no room for the space drops it (`14:35x600000`) and a longer one leaves the time alone, so the time is never cut. A game that has no such function, or one that answers something that is not a number of zero or more, shows the time alone; a call that raises does too and is logged once as `reading the time scale raised`.
- **`updateWristWatch`, `nodeExists(state.root)`**: the Virtual Hands delete their holders, and the watch below them, when they rebuild their scene (`discardScene`). The watch notices its clone is gone, clones the template it kept again, builds its lines again and starts new readings (`newReadings`), so the face is written afresh on the new holder. The model file is not loaded again.
- **`vrWristWatch`, `wristWatchWrist`, `vrSettings.wristWatch`** (spectral-byte/FarmingSimVr-issues#343): one saved setting with three values, `off`, `left` and `right` (`WRISTS`), default `left` (`DEFAULT_WRIST_WATCH_WRIST`), written as that word by `saveSettings` and read by `loadSettings` with `getString`, like the Tool Hand's `vrSettings.toolHand`. It replaced an on/off switch (a copy of the Wheel Grab one, ADR-0049) when the wrist stopped following the Tool Hand: a separate wrist setting beside an on/off switch would have been two commands for one choice. The key stayed `vrSettings.wristWatch`, so a file saved by the on/off switch still loads: `SAVED_WRISTS` reads its `false` as `off` and its `true` as the default wrist (the game's `getXMLString` returns a boolean value as `"true"` or `"false"`). A missing or unreadable key leaves the default, and `resetSettings` puts it back. It does not use `registerBooleanSetting`, which pushes the value to the VR Bridge; the watch is the Companion Mod's alone. `on` is not accepted: it would not say which wrist.
- **`setWristWatchWrist`, `hideWatch`, `state.hidden`**: switching off hides the clone with `setVisibility(root, false)` and takes it out of the scene with `unlink(root)`; the setter runs `updateWristWatch` itself, so the change is made in the same update as the command and not at the next one, in either direction. While off the update does nothing after the first call (`state.hidden`), builds no clone and writes no line, so a switched-off watch allocates nothing. Naming a wrist makes `wearOnWrist` show the clone again and link it below that wrist's holder, and naming the other wrist while it is worn moves it there in the same update; the same clone and the face it already has come back, none is built. `wearOnWrist` (to show again) and `hideWatch` are the only places the file calls `setVisibility`: while on, the watch is shown and hidden by its Virtual Hand alone. The loaded setting is not applied by the setter: the update that follows the load hides or wears the watch.
- **`consoleCommandSetWristWatch`, `describeWristWatch`, `wristText`**: an argument, in any case, that is not `off`, `left` or `right` is answered `Usage: vrWristWatch <off|left|right>` and nothing changes, is saved or is shown; the command is written out here rather than through `Grab.consoleCommandOnOff`, which knows on and off only, but answers like it. No argument, or `status`, answers one line: the wrist the watch is on (`wristHand`) or that it is off, the text of each of the three lines as the face holds it, and the usage. The line texts are read from what `writeLine` cached in `state.lines[index].text`, the text last given to each `CharacterLine`, so whatever another ticket writes with `writeLine` is in the report without a change here. The text is not asked of the engine. A change shows one notification, `vrWristWatch_set` ("VR Wrist Watch: %s (Saved)" and "VR-Armbanduhr: %s (Gespeichert)" in German; the German names the watch in German like its neighbours do), filled with the game's word for off (`vrNotification_off`) or the Tool Hand's words for left and right (`vrHandTools_left`, `vrHandTools_right`: "links", "rechts"), reused rather than copied, and prints a log line in English.
- **`writeMoney`, `readMoney`, `moneyText`, `formattedNumber`**: the money line of spectral-byte/FarmingSimVr-issues#342, on line 2 while the player is on foot (`getControlledVehicle() == nil`). The balance is read as a raw number (`g_currentMission:getFarmId()`, `g_farmManager:getFarmById`, `farm:getBalance()`), compared with the last one written (`readings.money.balance`), and a string is built, through the game's own `g_i18n:formatMoney`, only on a difference, as `writeTime` does; an update in which nothing changed allocates nothing. A spectator (`FarmManager.SPECTATOR_FARM_ID`), a missing farm or a missing formatter leaves the line as it is: blank before the first reading, the last amount after one. The read and the format run through `pcall` (`readMoney`), like the vehicle reads: a call that raises leaves the line as it was and is logged once as `reading the money raised` (`logOnce`), and the balance is remembered only after the text was built, so the line catches up on the first update that reads without an error.
- **`formattedNumber`, the currency symbol is left out (departs from the wording of spectral-byte/FarmingSimVr-issues#338 and #342, which keep the game's symbol)**: no font the game ships has a glyph for `$`, a euro sign or a pound sign (`fonts.xml`, FontMaterial: a missing character draws as a blank gap that still takes its width), and the Wrist Watch's DIGIT font has `0-9 - , . : ! ? % & # +` and the capitals only. A `$1.25M` would show as a gap and `1.25M`. Replacing the symbol with letters (`USD`, `EUR`) would cost three of the twelve characters the line has, needs a currency table the game does not give us (it has the symbol, not the code), and a mod map can have its own currency. So the money is asked of the formatter without the symbol (`addCurrency` false) and every character that is not a digit, `.` or `,` is dropped from the answer, which also throws away a symbol a formatter adds anyway. A formatter that groups thousands with a space, a no-break space (U+00A0) or a narrow no-break space (U+202F), as several languages do, keeps its grouping: the two no-break spaces become a plain space, which the font draws as a gap of the right width, and spaces left at either end by a dropped symbol are trimmed. The face shows digits in the game's own separators, so a German game reads `1.234.567` and an English one `1,234,567`; the currency is the one the player's menus show. To be checked in the headset (spectral-byte/FarmingSimVr-issues#344): the real formatter's output in more languages, and whether a printed symbol on the model's face is wanted.
- **`moneyText`, the sign and the shortening**: the sign is the mod's, not the formatter's: the amount is rounded to whole units first, the formatter is given its absolute value, and `-` is put in front only if the rounded amount is below zero (so `-0.4` shows `0`, not `-0`). An amount whose text is longer than `WRIST_WATCH_LINE_CHARACTERS` (12, the minus and the separators counted) is shortened to millions: the formatter is asked for the whole amount divided by a million with two decimals, which gives the game's decimal separator, and `M` is appended (`1,234.57M`, `1.234,57M`, `-1.234,57M`). With the symbol gone, twelve characters hold `-123,456,789`, and `1,234,567,890` shortens. There is no third tier (billions): `2,147.48M`, the top of a 32-bit amount, is 9 characters, and no balance past that is expected (not checked in the game's source); a longer text would lose its left end in the engine's right-to-left fill.
- **`writeVehicle`, `enterVehicle`, `leaveVehicle`, `updateWristWatch`**: while `getControlledVehicle()` answers a vehicle, in any camera, line 2 is its fuel, followed by any further fill levels, and line 3 its first fill level (spectral-byte/FarmingSimVr-issues#341, and the layout below); line 3 is never written on foot, where line 2 is the money (spectral-byte/FarmingSimVr-issues#342). Whether the player is in a vehicle is `readings.inVehicle`, set by the first update that finds a vehicle and cleared by the first that finds none, and not inferred from whether a vehicle line holds a value, because every vehicle read may raise and the face must still be cleared. The first update in a vehicle (`enterVehicle`) takes the money line off the face (`writeLine(2, "")`, the money record replaced by an empty one) before the fuel is written, so the money does not stay when the fuel read raises. The first update on foot after a vehicle (`leaveVehicle`) clears lines 2 and 3 and replaces the fuel and fill records, and `writeMoney` runs right after it in the same update, so the amount the farm has is on the face on the first on-foot update even when the balance did not change while the player drove. `buildWatch` starts new readings (`newReadings`: one record of raw values each for the time, the money, the fuel and the fill level, and `inVehicle`), so a rebuilt face is written afresh. With the switch off, `updateWristWatch` returns through `hideWatch` before any of this.

The vehicle lines of the face (spectral-byte/FarmingSimVr-issues#341 of spec spectral-byte/FarmingSimVr-issues#338), in the same file:

- **`updateFuel`, `readFuel`, `FUEL_FILL_TYPE_NAMES`**: the consumer fill unit for diesel, else electric charge, else methane, in the order of the game's own speedometer (`SpeedMeterDisplay.getVehicleFuelLevelAndCapacity`), found with `getConsumerFillUnitIndex`. A vehicle without that function (a trailer) or without any of the three leaves the line blank. The fuel line is its percentage alone (`78%`), with no name: asked for by the user after the first headset check (2026-12-10), departing from spectral-byte/FarmingSimVr-issues#338 and #341, which named it (`Diesel 78%`). The vehicle's own fuel is known to the player, and the name cost the line most of its characters (`Electr 91%`). `updateFuel` keeps the percentage alone in `readings.fuel`, so the line is rewritten only when the percentage (or a further fill level beside it) changed, and a change of fuel at the same percentage writes nothing, as the text is the same.
- **`fillCollector`, `readFillLevels`**: the fill levels are the entries of `vehicle:getFillLevelInformation(display)` with a capacity above 0 whose fill type the controlled vehicle does not consume, in the order the game lists them: the vehicle's own fill units, then its Implements' in attach order. The collector is one table made at load, with an `addFillLevel` method that reads only the first three arguments (other callers of the game's function pass three) and writes the fill type and the integer percentage of each entry into two tables it reuses, so an update allocates nothing. It keeps no more entries than the face can show (`limit`: the first, and as many more as a line holds with each taking at least two characters and a space, five on twelve characters). Entries of one fill type are not merged, which the real HUD does: two trailers of wheat are two percentages.
- **`updateFillLevels`, `fuelLineText`, `firstFillLevelChanged`, `furtherFillLevelsChanged`: several fill levels (asked for by the user after the first headset check, 2026-12-10, for a seeder's seed and fertilizer; spectral-byte/FarmingSimVr-issues#338 and #341 showed only the first)**: line 3 is always the first fill level by name and percentage (`fillLineText`, `Wheat 64%`), so a seeder's line names the seed: the game shows the seed unit as the selected seed's fill type (`SowingMachine:setSeedIndex` sets `setFillUnitFillTypeToDisplay`, which `FillUnit:getFillLevelInformation` reports), and choosing another seed renames the line. Every further fill level is its percentage alone on line 2, after the fuel, separated by spaces, in the game's order (`78% 30%` for a seeder's fertilizer, `60% 25%` for a combine's trailer), as many as fit whole (`78% 30% 12%`, but `100% 100%` with the next left off, never cut); the rest are left off without a sign. With no fuel the further fill levels have line 2 to themselves. A first layout put every fill level's percentage on line 3 without names; the user dropped it in the headset because the line no longer said which seed was selected. `readings.fill` keeps the count, the first entry's fill type and the percentages last written; line 3 is built, and a title asked for, only when the first entry changed, and line 2 only when the fuel or a further entry changed, so a fertilizer change asks for no title. A fill level read that raises leaves both lines' fill parts as they were, while the fuel part of line 2 still follows the fuel.
- **`isConsumedBy`**: "consumes" is `getConsumerFillUnitIndex(fillType) ~= nil` for the entry's own fill type, not a list of five names, so the vehicle's diesel, DEF, air, electric charge and methane are all left out, and so is the same type on an Implement (a sprayer's DEF is skipped when the tractor takes DEF, and shown when it does not). A fuel unit is also a fill unit the HUD lists; this is what keeps it from being the "main" level.
- **`fillCollector:addFillLevel`, `FillType.UNKNOWN`**: an entry with no fill type (the game reports one for an empty unit that takes several) is chosen like any other and shown as its percentage alone. A unit that takes one fill type reports that type even when empty, which the game decides, not the mod.
- **`percentOf`**: `floor(level * 100 / capacity + 0.5)`, so a half rounds up (5 of 200 is 3%), clamped to 0 to 100 so that an overfull unit still fits the line. A capacity that is not a number above 0 is no entry.
- **`fillLineText`**: the title is the game's (`g_fillTypeManager:getFillTypeTitleByIndex`, localised), then a space, then the integer percentage and `%`. The line has `WRIST_WATCH_LINE_CHARACTERS` (12) characters, so the title is cut to what the percentage leaves (12 less the percentage and the space) and a space the cut ends on is dropped: `Soybeans 64%` fits, `Liquid manure` at 64% is `Liquid m 64%`, at 100% `Liquid 100%`. The cut is by characters, not words. It builds line 3; the further fill levels on line 2 have no names. The percentage is never cut. With no title, or one that has nothing the font can draw, the percentage stands alone.
- **`TRANSLITERATION`, `drawableLetters`**: the DIGIT font has no umlaut, sharp s or accent (an unknown glyph is invisible and still takes its width, so a cut would also be wrong). German titles are written as the letters a German text uses without them: a, o, u with umlaut to `ae`, `oe`, `ue` (capitals `Ae`, `Oe`, `Ue`), the sharp s to `ss`, so the German titles of sugar beet and liquid manure read `Zuckerruebe` and `Guelle`. The accented letters of the other languages the game ships (Latin-1: grave, acute, circumflex, tilde, ring, cedilla, diaeresis on a, c, e, i, n, o, u, y, and the ligatures ae and oe) drop to their plain letter. Any other non-ASCII sequence (Cyrillic, Greek, Polish letters outside Latin-1) is left out, so a title in a script the font cannot draw is shown as its percentage alone. The font draws a lowercase letter as the uppercase one, so the title keeps its case.
- **`updateFuel`, `updateFillLevels`, `writeVehicle`: raw values**: each vehicle line keeps its raw values in its own record (`readings.fuel`: the integer percentage it last wrote, `false` for nothing to show, `nil` for not written; `readings.fill`: see above), and builds its string, and line 3 looks up a title, only when one differs. An update in a vehicle in which nothing changed makes the game calls and writes nothing and allocates nothing (`test_per_update_allocations.luau`). A rebuilt face starts new readings, so it is written afresh.
- **`logOnce`, `state.logged`**: each line reads through `pcall` (the time scale, the fuel, the fill level information, the title and the money all may raise). An error leaves the line as it was (the time scale: the time alone), does not touch the other lines or the time, and is logged once per line as `[FS25_VR] Wrist Watch: reading the time scale raised: ...`, `reading the fuel raised: ...`, `reading the fill level raised: ...` and `reading the money raised: ...`; the line catches up on the first update that reads without an error. The logged flag is reset with the map (`newState`).

### `tests/test_wrist_watch.cpp`

- **the file**: the Wrist Watch of spectral-byte/FarmingSimVr-issues#340 through the real Companion Mod: `StartMod` installs the scene graph, the model loading stub (which now also loads `WristWatch.i3d`), `wrist_watch_text.luau` and `mission_environment.luau`, and `PICK_UP_BOTH_HANDS` makes both Virtual Hands appear. The tests assert what is on screen or asked of the engine, the parent of the watch, its visibility, and the text each character line was handed, never the mod's own state.
- **`CompanionModTest.TheWristWatchSitsOnTheBackOfEachWristFacingOutAndReadingAlongTheArmWithoutAnyScale`**: the expected pose is not read from `WRIST_WATCH_PLACEMENT`: each of the watch's axes and its origin are taken in the grip frame and compared with the glove model's own points taken through the stub's real node chain (the back of the hand is the glove's +Y, the reading direction the glove's -Z on the left and +Z on the right, the top of the text away from the thumb, the origin the glove point of the model's entry above), and the frame's determinant is 1. The right placement is checked to be the left one with x negated.
- **`CompanionModTest.TheWristWatchShowsTheGameTimeScaleBesideTheTimeAndWritesItAgainOnlyWhenItChanged`**: the clock stub answers no time scale until the test sets one (`StubEnvironment.setTimeScale`), so the other tests keep `HH:MM` alone and this one walks the scales by hand: 5, 120 (the line full), 0.5, 1, 6000 (no space) and 60000 (the time alone), then a raising call (the time alone, one log line) and back.
- **`CompanionModTest.TheWristWatchIsShownAndHiddenExactlyWithItsVirtualHand`**: the cases of the Virtual Hands' own test, plus a hand set down and one whose grip pose is untracked; the hand and the watch have to agree in every one.
- **`CompanionModTest.TheWristWatchComesBackOnTheNewHandWhenTheVirtualHandsAreDeletedAndRebuilt`**: deleting a holder kills the watch below it; the test deletes it and expects the watch back below the new holder, from the model already loaded.
- **`CompanionModTest.AMissingFontLogsOnceLeavesNoWristWatchAndTheWristWatchAppearsWhenTheFontsHaveLoaded`**: the font stub answers nil at first, as the game's does until its fonts have loaded.
- **`CompanionModTest.OnFootTheWristWatchShowsTheFarmsMoneyOnItsSecondLineInTheGamesFormatWithoutTheCurrencySymbol`, `...AnAmountTooLongForTheLineIsShortenedToMillions...`, `...NoCurrencySymbolReachesTheWristWatchFace...`**: the expected strings are literals worked out by hand (`1,234,567`, `1.234.568`, `123,456,789`, `-123,456,789`, `1,234.57M`, `1.234,57M`, `-1.234,57M`, `-1.234`, `0`), including the edges where twelve characters still fit and where thirteen do not. The English stub formatter puts `$` in front and the German one a euro sign behind, so the symbol-free result shows that the mod drops it; the last test runs both languages over positive and negative amounts and requires that every character on the face is a digit, `.`, `,`, `-` or `M` and that the text fits the line.
- **`CompanionModTest.TheMoneyLineFollowsTheFarmsMoneyAndIsWrittenOnlyWhenTheAmountChanged`, `...EnteringAVehicleTakesTheMoneyLineOffTheFace...`, `...AWatchWithoutAFarmToReadLeavesTheMoneyLineBlank...`**: 30 frames with the same amount leave the `setText` count and the formatter's call count unchanged; a vehicle blanks line 2 and keeps the time, and an amount earned in the vehicle shows on leaving it; a spectator, a farm manager that does not know the farm, and a farm that appears later.
- **`CompanionModTest.VrWristWatchOffHidesAndUnlinksTheWatchInTheSameUpdateAndAWristNamedShowsItAgainOnThatWrist`, `AWristWatchSwitchedOffBeforeTheHandsAppearIsNeverBuiltAndAWristNamedPutsItThere`**: the switch through the command, with no frame between the command and the assertion; a Tool Hand swap while off does not bring the watch back, and `right` links the same clone below the right holder.
- **`CompanionModTest.TheWristWatchStaysOnItsWristWhenTheToolHandIsSwappedAndMovesAtOnceWhenVrWristWatchNamesTheOtherWrist`**: the wrist is the command's alone. A `vrToolHand` swap leaves the watch where it is, also when that puts it on the Tool Hand's wrist, and `vrWristWatch` moves the same clone in the same update.
- **`CompanionModTest.VrWristWatchWithoutAnArgumentReportsItsWristOrOffAndTheTextOfEachLineAndChangesNothing`, `VrWristWatchRefusesAnInvalidArgumentWithTheUsageAndChangesNothingSavesNothingAndShowsNothing`, `VrWristWatchShowsOneNotificationForEachChangeAndSavesTheSetting`**: `showBlinkingWarning` is replaced by a recorder and the saved file is the xml settings stub's; the report is read for the words that name the state, the wrist and a line's text, not compared whole. The report's line text comes from the clock stub, so the test changes the clock and runs a frame and expects the new text, not the old one.
- **the money line through the real formatter shapes**: `CompanionModTest.TheMoneyLineKeepsTheGamesThousandsGroupingWhenItIsASpaceANoBreakSpaceOrANarrowNoBreakSpaceAndStillDropsTheSymbol` runs French (a narrow no-break space), Polish (a no-break space, with a symbol the formatter adds anyway) and Czech (a plain space) and expects `1 234 567` in all three, `-123 456 789` for twelve characters, `1 234,57M` for ten digits and no byte above 127 on the face; `ARaisingMoneyReadLeavesTheSecondLineAsItWasAndIsLoggedOnce` makes the formatter and then the balance raise, and expects the old amount, one log line for both causes, no hook error and the new amount when they stop.

### `tests/test_wrist_watch_controls.cpp`

- **the file**: the watch on the controls that pin a Virtual Hand to something: the Steering Wheel's rim and a Cab Joystick's handle, and the Stereo Dialog that keeps the hands. It starts with the support headers of those features and runs the watch stubs as their extra stubs.
- **`CompanionModTest.TheWristWatchStaysOnTheWristWhileItsHandHoldsTheSteeringWheelRimAndTurnsWithTheWheel`**: the test asserts the watch's pose in its holder's frame is the same before and after the hand grabs, and while the wheel turns, instead of a world position: the holder moves, the watch rides with it.
- **`CompanionModTest.TheWristWatchStaysOnTheWristWhileItsHandHoldsTheDriveJoystick`**: started like the Drive Joystick tests (`steering_vehicle`, `cylindered_skid_steer`, `drive_joystick_vehicle`), with the watch stubs; the watch hand grips the handle and tilts it, and the watch keeps its parent, its visibility, its time and its pose in the holder's frame, as on the rim and on a Cab Joystick.
- **`CompanionModTest.TheWristWatchStaysWhileAStereoDialogShowsAndGoesWithTheHandsInAnyOtherDialog`**: the fish dialog keeps the Virtual Hands and so the watch; any other dialog or screen is a menu and hides both.

### `tests/test_wrist_watch_carry.cpp`

- **the file**: the watch on the hand that carries a Held Object, in the fixture of the Object Grab tests (`VirtualGamepadObjectGrabTest`) with the watch stubs as its extra stubs. Object Grab and the Hand Tools tests have their own support header and `FRAMES`, which cannot be mixed with the Steering Wheel's in one file, so it is a file of its own.
- **`VirtualGamepadObjectGrabTest.TheWristWatchStaysOnTheWristWhileItsHandCarriesAHeldObject`**: the left hand, the watch hand, points at a bale and squeezes; after the pick-up (the game was asked once) and a move of the hand, the watch is still shown below the left holder with the time on its face, at the pose in its holder's frame it had before the grab. The bale is on the left (x 0.4 in the scene) for the left hand at x -0.4 in tracking space, the mirror of the right-hand tests.

### `tests/test_wrist_watch_vehicle.cpp`

- **the file**: the vehicle lines of the Wrist Watch (spectral-byte/FarmingSimVr-issues#341) through the real Companion Mod, started like `test_wrist_watch.cpp` with `wrist_watch_vehicle.luau` added. Each test sets a controlled vehicle up in Lua (`StubFill.tractor`, `StubFill.trailer`) and asserts the text each character line was handed.
- **`CompanionModTest.TheWristWatchShowsACombinesOwnTankByNameAndTheTrailerItPullsAsAPercentageBesideTheFuel`, `TheWristWatchShowsTheFirstImplementInAttachOrderByNameAndTheNextBesideTheFuel`**: the order the stub answers in is the order of the game's `getFillLevelInformation` (the vehicle's units, then each Implement's); the second test swaps the Implements and expects the name and the percentage swapped, so a test that ordered by fill type or by size would fail. The header has no fill unit, as a real one has none.
- **`CompanionModTest.TheWristWatchShowsASeedersSelectedSeedByNameAndItsFertilizerAsAPercentageBesideTheFuel`, `TheWristWatchPutsAsManyFurtherFillLevelsBesideTheFuelAsTheLineHoldsWholeInTheGamesOrder`, `TheWristWatchRewritesOnlyTheLineWhoseFillLevelChangedAndAsksForATitleOnlyForTheThirdLine`**: the seeder's seed unit is given the selected seed's fill type (`WHEAT`, then `BARLEY`), as the game's display fill type makes it; an emptied fertilizer still counts, one taken away leaves the fuel alone, German names the seed; two further levels that fit, two at 100% of which one fits, four of which three fit, and four with no fuel; 30 frames with nothing changed write nothing and ask for no title, a fertilizer change writes line 2 once and asks for no title, a seed change writes line 3 once.
- **`CompanionModTest.TheWristWatchNeverChoosesTheVehiclesOwnDefOrAirButChoosesAnImplementsAndSkipsUnitsWithoutCapacity`**: the Implement's DEF is skipped while the tractor consumes DEF and shown when it does not, which pins that the rule is the vehicle's consumers and not a fill type list.
- **`CompanionModTest.TheWristWatchRoundsHalvesUpKeepsTheEntriesOfTheThreeArgumentCallsAndNeverShowsMoreThanAHundredPercent`**: 5 of 200 is the half case (3%); 4 of 200 is 2%; the diesel level 78.4 is 78% and 100.2 is 100%. The unit with `threeArguments` calls `addFillLevel` with three arguments as the pallet filler and the tension belts do.
- **`CompanionModTest.TheWristWatchWritesGermanFillTypeTitlesWithTheirUmlautsAsLettersTheFontCanDraw`**: the expected texts are written out by hand from the transliteration rule and the 9 characters left by a one-digit percentage; the French and the Cyrillic titles are put into the stub's title table by the test.
- **`CompanionModTest.TheWristWatchWritesAVehicleLineOnlyWhenTheFillTypeOrThePercentageChangedAndBuildsNoTitleOtherwise`**: the stub counts title lookups and `getFillLevelInformation` calls: the game is asked each update, a title is asked for only on a change, and a change below one percent writes nothing.
- **`CompanionModTest.ARaisingGameCallLeavesTheWristWatchLineAsItWasAndIsLoggedOncePerLine`**: the fuel read, the fill level information and the title lookup each raise in turn; the other line and the time go on, one log line for each of the two lines, and the line catches up when the call stops raising.
- **`CompanionModTest.LeavingAVehicleWhoseEveryReadRaisedStillClearsTheFaceAndBringsTheMoneyBack`**: the fuel read and the fill level read raise from the first update in the vehicle, so no value of either line was ever stored: the face still has no money and nothing else, and on leaving the money is back; the second half lets them read, then raise, and expects the face to keep its text and be cleared on leaving. The test passed before `inVehicle` existed (the money record was cleared on entering); it pins the behaviour for the day the clearing moves.
- **`CompanionModTest.TheWristWatchHandsLine2OverBetweenTheMoneyOnFootAndTheFuelInAVehicleEvenWhenTheBalanceDidNotChange`**: both stub sets installed (`farm_money.luau` is added by the test), on foot -> vehicle -> on foot -> vehicle with the balance never changing: the first update after each change shows the new owner of line 2, which pins that leaving a vehicle rewrites the money.

### `tests/wrist_watch_test_support.h`

(`WatchStubs` does not install `farm_money.luau`; a test that wants the money line in another feature's fixture adds that chunk itself.)

- **`kWatchHelpers`, `WatchStubs`**: the Lua helpers the Wrist Watch tests share (`watchNode`, `watchParent`, `watchIsShown`, `watchInHolderFrame`, `handNode`, `handIsShown`) and the stub chunks a test that starts the mod through another feature's support header adds as its extra stubs. `watchIsShown` is true when the watch and every ancestor are visible and it hangs below the scene root.

### `tests/test_per_update_allocations.luau`

- **`TheWristWatchAllocatesNothingWhileTheTimeAndItsScaleStandStillAndOnAChangeItWritesTheNewTime`**: a watch on the left holder with a scene made of tables, the font and `CharacterLine` as bare fakes that only record the text, and a mission answering a time scale of 5. 300 updates in which the time and the scale did not change allocate under the slack and write nothing; the next minute is written, and then a new scale. The Virtual Hands are replaced by a fixed holder here (`getVirtualHandHolder`), because their own allocations are measured by their own case.
- **`withWristWatchScene`, `TheWristWatchSwitchedOffAllocatesNothingAndIsUnlinkedAndWritesNothingEvenWhenTheTimeMoves`**: the table scene of the case above is now a helper the switched-off case shares. With the watch off and the minute changing on every update, 300 updates allocate under the slack, nothing is written and nothing hangs below the hand.

- **`TheWristWatchInAVehicleAllocatesNothingWhileTheFuelAndTheFillLevelStandStillAndWritesTheNewFillLevelWhenItChanges`**: the same bare scene with a controlled vehicle made of tables: a diesel unit, a DEF unit and a trailer answering `getFillLevelInformation` with the eight arguments of the game. 300 updates in which no level changed allocate under the slack and write nothing; a new grain level is written. The trailer then gets a fertilizer unit with a capacity, which goes beside the fuel on line 2, and that face is measured the same way.

## Status
Accepted.

## Considered Options
- Leave the decisions next to the code (rejected, ADR-0041).
- Rewrite each one as a short record of its own (rejected: 46 entries for one area, and every rewrite could lose a measured fact).
- **Move them as they stand into one record for the area, under the file and symbol they belong to (selected).**

## Consequences
- A change to one of these files starts with a search of this record for the symbol it touches. A change that overturns an entry edits the entry in the same pull request.
- An entry whose symbol is renamed or deleted has to be renamed or deleted here by hand. Nothing checks it.
