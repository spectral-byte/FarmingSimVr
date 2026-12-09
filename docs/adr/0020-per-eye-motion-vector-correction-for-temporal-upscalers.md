# Per-Eye Motion Vector Correction for Temporal Upscalers

Amends [ADR-0015](0015-sequential-dual-pass-stereo-presentation-pipeline.md) and builds on [ADR-0016](0016-dual-feature-context-virtualization-for-temporal-upscalers.md).

## Context and Decision
Under Sequential Dual-Pass, the Dual Feature Context removed Cross-Eye History Poisoning, but DLAA/DLSS lost fine detail: gravel and distant texture turned to mush, even with the head perfectly still. Near objects such as the tractor stayed crisp.

**The engine's motion vectors cannot be used as they are with a Dual Feature Context.** The engine computes them against the previous *rendered* frame, which under Sequential Dual-Pass is the other eye's frame (the engine renders the eyes as consecutive frames through one pipeline). A shared history matches that, but mixes the eyes. A per-eye history is one same-eye frame back, so every pixel's vector is misregistered by the camera offset between the eyes (the IPD plus any head motion in between). The upscaler discards history for large errors, so near objects, whose offset is large, stayed sharp. It blends history for small errors, so distant detail, whose offset is a fraction of a pixel, was blurred. Setting the Sequential Dual-Pass motion vector scale to 0 with the head still made the image sharp, which confirmed the cause. Alternating the eye order (ADR-0015, since removed) did not fix this.

**The Injector corrects the motion vectors it hands to each per-eye upscaler context.** A compute pass recorded on the game's command list just before the upscaler evaluation writes motion vectors into a texture the Injector owns:

```
W      = unproject(pixel, depth, current camera)
MV_out = MV_engine + project(same eye's previous camera, W)
                   - project(previous frame's camera, W)
```

- The engine's motion vectors keep their object-motion component. The correction replaces only the camera part.
- The pixel is unprojected from the engine's reverse-Z depth. The sky is treated as a point on the far plane, so it still receives the camera rotation.
- The camera records (world transform and projection of the eye camera each sub-pass bound) come from the Companion Mod, are stamped with a rendered-frame counter, and the relative transforms are computed in double precision before being passed to the shader in single precision.
- The upscaler reads the corrected texture for that one call. The game's parameters are restored afterwards, so a reused parameter block never carries our texture into later calls.
- The correction is divided by the motion vector scale the upscaler receives, so it stays in the engine's vector units.
- **Missing camera records** (loading, menus, the first frames of a session), a zero scale, or an unusable projection: the engine's vectors pass through unchanged.
- The pass is skipped in monoscopic presentation (menus, 2D Floating Window Mode), where Single-Context Bypass applies.
- Any failure (shader compile, unsupported format, resource creation) disables the pass for the session with a logged reason. The upscaler then keeps the engine's vectors.
- `vrDlssMvFix on|off` switches the correction for A/B comparison. `vrDlssSdpMvScale` stays at 1.0 and is no longer part of the fix.

**The self-check.** The pass can predict the engine's motion vectors for static geometry from depth and the camera records, and score them under both sign conventions on a sparse grid. Results are read back a few frames later and logged through `vrDlssDiag`, so the depth mapping, projection, units and sign are proven in game rather than assumed. Run alongside the correction, it scores the *corrected* vectors against the same eye's previous camera, where a sub-pixel error means the vectors land on the same eye's previous frame.

## Status
Accepted. The shader and its CPU mirror (`mv_reprojection`) are unit tested. The GPU path is verified in game only, through the self-check log and a visual A/B with `vrDlssMvFix`.

## FSR3
FSR3 under Sequential Dual-Pass goes through the same pass, recorded in the FidelityFX interceptor's dispatch hook before the upscale dispatch, with the same swap-and-restore of the game's dispatch description (its motion vector resource) and the same switch (`vrDlssMvFix`) and disable-on-failure (its own pass instance). Its conventions come from FSR3's own descriptors, not the DLSS creation flags: the motion vector scale from the dispatch description; the camera near, far, vertical FOV and view-space-to-metres factor from the dispatch description (near and far normalised, since reverse-depth callers pass them either way round; the camera record's projection is the fallback when they are unusable); the depth convention from the context creation flags (reverse-Z with a finite far plane, or with an infinite one, where view depth is near over the depth value, the sky sits at a very large fixed distance, and only the near plane is read from the dispatch). The motion vector scale may be negative: its sign converts stored vectors to pixels and back like any other value. Conventions the pass cannot honour (forward-Z, display-resolution motion vectors, jitter-cancelled motion vectors) keep the engine's vectors and are named in the `vrDlssDiag` trace. The self-check runs for FSR3 dispatches too. Under AFR, FSR3 gets the same correction as DLSS, including the object-motion eye-stride factor (2.0) and the self-check. The console names keep the `vrDlssMv*` prefix for FSR3 as well: `vrDlssMvFix` and `vrDlssDiag` cover both upscalers, and `vrDlssMvScale` is DLSS only (FSR3 has no eye-stride scaling fallback).

## Static-Consistency Gate (NGX)
Camera-attached geometry (a vehicle cab) and genuinely moving objects violate the static-world assumption the correction makes. Each pixel's engine vector is compared with the static prediction toward the previous rendered frame's camera; when `|e - d| > max(2 px, 20% of |d|)` the pixel keeps the engine's vector (`mvreproj::IsStaticConsistent`, mirrored in the `correct` shader). A wrong near plane therefore degrades toward the uncorrected image instead of corrupting it. The automatic near estimator uses the same test to pick inliers and leaves out the near field. FSR3's correction is verified as it is and stays ungated (`MvCorrectionRequest::gateNonStatic`).

## Render Subrect
When the game hands DLSS a render subrect smaller than, or offset within, the depth and motion vector textures (Dynamic Resolution Scaling or a cropped viewport), the correction and the `vrDlssDiag` self-check work in that subrect: the dispatch covers only it, the pixel-to-NDC mapping and the aspect use its size, and the depth and motion vector reads and the output write add their own bases (`DLSS.Input.Depth.Subrect.Base.*` and `DLSS.Input.MV.Subrect.Base.*` differ in general). The size comes from `DLSS.Render.Subrect.Dimensions.*`; a missing or zero size means the whole texture and a missing base is zero. FSR3 hands its dispatch `renderSize` as the size with zero bases, to the correction and to the self-check; a zero or oversized `renderSize` (wider or taller than the textures) means the whole texture. The `vrDlssDiag` projection line reports the subrect size and both bases for both upscalers. Decisions: [ADR-0055](0055-upscaler-interception-decisions.md).

## Known Gap: Object Motion in the Second Sub-Pass
The eye rendered in the second sub-pass runs with the simulation frozen ($\Delta t = 0$), so its engine motion vectors carry no object motion. The correction cannot recover what the engine never wrote. DLSS recovers it from the first sub-pass (the DLSS interceptor; FSR3 follows):

- **Capture.** The first sub-pass's correction dispatch also writes two textures the Injector owns: the residual object motion (the engine's vector in pixels less the static prediction toward the previous rendered frame's camera, zero for static-consistent pixels and the sky) and a snapshot of the view depth (zero for the sky). It is the same dispatch, no extra pass.
- **Recovery.** For each pixel in the active render subrect the second sub-pass unprojects through its own camera, transforms the point into the first eye's camera (the previous rendered frame) and reads the first eye's depth snapshot at that pixel. When the pixel is inside the subrect and the predicted view depth is within `kObjectMotionDepthGate` (2%) of the snapshot, the first eye's residual, scaled by the ratio of the two eyes' tangent half fields of view and divided by the second eye's MV scale, is added to the corrected vector. A disoccluded background pixel sees a different surface at that pixel, fails the depth gate and gets no object motion, so a moving object leaves no halo on what it uncovers. The first eye's pixel is looked up by the texel the projected position falls in, so the gate has to absorb the half-texel depth change of slanted surfaces; 2% does that out to roughly 100 m over flat ground, beyond which a pixel's own motion is below the static gate anyway.
- **Camera-attached geometry.** The depth gate does not protect the cab: both eyes render the same simulation instant, so a cab pixel reprojects onto the cab in the other eye and is depth-consistent. The recovery is therefore also limited to pixels whose own engine vector is static-consistent with the prediction toward the first eye (a moving object with $\Delta t = 0$ is; a camera-attached pixel is not), whatever `gateNonStatic` says. A cab pixel's vector ends exactly where it would without recovery.
- **Lifetime.** The cache is stamped with the rendered frame of the first sub-pass and its subrect; the second sub-pass asks for the recovery of the frame its previous camera record carries, and the pass uses it only when stamp, subrect and texture size match. The interceptor drops it on a non-stereo present (menus under Single-Context Bypass, 2D Floating Window Mode), a Stereo Presentation Mode switch and a Discontinuity Flush; the pass drops it on a texture size change. Under Alternate Frame Rendering nothing is captured.
- **Failure.** If the extra textures or the two shader variants cannot be created, only the recovery turns off for the session, with a warning; Per-Eye Motion Vector Correction keeps running. Each upscaler's pass instance has its own cache and failure latch.

## Considered Options
- **Zero motion vectors under Sequential Dual-Pass** (rejected: sharp when still, but turning the head or moving smears the whole image).
- **Fix the motion vectors in the engine or Companion Mod** (rejected: the vectors are produced inside the engine's render pipeline, with no hook; a post-process on the Injector's side of the upscaler boundary needs no engine changes).
- **Per-eye previous-frame render** (rejected: it would mean rendering each eye twice per frame).
- **Correct only the translation difference** (rejected: head rotation moves distant detail the most, and the unproject/project formulation covers rotation and translation together).

## Consequences
- Sequential Dual-Pass with DLAA/DLSS is expected to be as sharp as the old shared-context image, with no cross-eye ghosting, standing still or turning the head.
- `vrDlssMvFix` is on by default; `vrDlssMvFix off` restores the uncorrected behaviour for A/B comparison. A pass failure turns the correction off for the session.
- One extra lightweight compute dispatch per upscaler evaluation.
- The correction reuses the camera records for AFR and for FSR3. FSR3 reads its conventions from its own dispatch description instead of the DLSS creation flags.
- A camera record is only a same-eye previous camera when every frame between it and the current one has a record of the other eye. A frame with no record could have been the eye's own render, so the previous camera is then reported missing rather than guessed. Camera records are dropped on a Stereo Presentation Mode switch as well as on non-stereo presents.
- **AFR** uses the same correction instead of eye-stride scaling. The previous rendered frame is the other eye and the same eye's previous camera is two frames back; the Companion Mod reports the bound eye camera from the AFR camera updates (keyed by the frame parity), as the Sequential Dual-Pass sub-passes do. Because the simulation advances every AFR frame, the engine's object motion covers one frame where the same-eye history is two frames back: the object-motion component (the engine's vector less the static-scene prediction toward the previous rendered frame's camera) is multiplied by the eye stride (2.0), and the camera component is not. `vrDlssMvScale` applies only while the correction is off or has disabled itself, and AFR with the correction off is unchanged. The self-check under AFR scores the corrected vectors against the same eye's camera two frames back; static geometry is unaffected by the object-motion factor.
- Projection offsets are not part of the camera record's projection used by the correction: the camera is always centered on the optical axis (ADR-0005).

More decisions about this area, from the code comments: [ADR-0055](0055-upscaler-interception-decisions.md).
