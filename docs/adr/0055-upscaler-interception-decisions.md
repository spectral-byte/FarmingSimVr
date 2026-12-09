# Decisions behind Upscaler Interception and the Motion Vector Correction

Moved out of the code under [ADR-0041](0041-code-carries-no-comments.md). Related: [ADR-0016](0016-dual-feature-context-virtualization-for-temporal-upscalers.md), [ADR-0020](0020-per-eye-motion-vector-correction-for-temporal-upscalers.md).

## Context and Decision
This record holds the non-obvious decisions behind the NGX and FidelityFX interceptors, the per-eye motion vector correction and the near plane estimate. They used to be comments next to the code. Each entry names the symbol or the line its comment stood at, so that a search for the symbol finds it. The wording is the comment's own: "below", "above" and "this file" mean the file in the heading, and a bare ticket number (`#164`) is a number of the old issue tracker.

### `src/fidelityfx/ffx_defs.h`

- **the file**: Minimal declarations of the FidelityFX API (ffx-api, amd_fidelityfx_loader_dx12.dll) that the interceptor touches: the five entry points, the header every descriptor starts with, and the upscaler's create and dispatch descriptors. Layouts follow the public ffx_api.h / ffx_upscale.h; only the upscale descriptors are interpreted, every other descriptor type is forwarded untouched. The constants, struct layouts, return codes and descriptor type ids were compared with ffx_api.h, ffx_api_types.h and ffx_upscale.h of SDK v1.1.3 and v1.1.4; they were not run against the game, so nothing here is verified there. FfxDefsTest pins the resource state values as 4, 8 and 12. FFX_UPSCALE_ENABLE_DEBUG_VISUALIZATION is not in those headers and is only a name in the create flag log.

### `src/fidelityfx/ffx_mv_conventions.h`

- **`FfxMvConventions`**: The conventions the motion vector correction needs for one FSR3 dispatch. FSR3 carries them in its own descriptors, so they are read from the dispatch description (scale, jitter, camera near/far/FOV) and the flags the context was created with (depth convention), never from the DLSS creation flags.
- **`FfxMvConventions`, `hasProjection`**: The dispatch's camera fields give a usable projection (finite near/far, a sane FOV). Otherwise the camera record's projection is used.
- **`ReadFfxMvConventions`, `if (!c.depthInverted) {`**: The pass is built for reverse-Z depth (finite or infinite far plane), render-resolution vectors with no jitter in them. The motion vector scale may be negative (the engine's vector can point the other way from FSR3's convention): the sign stays in the scale, which converts stored vectors to pixels.
- **`ReadFfxMvConventions`, `factor`**: FSR3 takes near and far in view-space units (scaled to metres by viewSpaceToMetersFactor, 0 meaning unset) and, for reverse depth, applications pass them either way round: normalise. Non-finite `viewSpaceToMetersFactor`, FOV, or near/far inputs are rejected rather than propagated.
- **`ReadFfxMvConventions`, `nearPlane`**: Infinite far plane: only the near plane matters. Applications leave the other field as FLT_MAX, 0, or swap the near plane into it, so take the smallest positive finite one.

### `src/fidelityfx/fidelityfx_interceptor.cpp`

- **`s_host`**: The instance whose detours are live. The detour entry points are plain function pointers, so they resolve the interceptor that installed them here instead of reaching for a singleton.
- **`FidelityFxInterceptor::~FidelityFxInterceptor`, `m_mvRunner.ReleaseForProcessTermination()`**: Releasing GPU objects while the process is going down is not safe; the OS reclaims them.
- **`FidelityFxInterceptor::IsLoaderFileName`**: Converts narrow `char` bytes via `unsigned char` before `std::tolower` (and wide characters via `UnsignedChar`/`wint_t` before `std::towlower`) to avoid signed-`char` UB on high-bit Windows paths.
- **`FidelityFxInterceptor::AcquireVirtualContext`, `Intercept_DestroyContext`**: Virtual contexts are stored by `std::shared_ptr` and leased with `InFlightLease<VirtualFfxContext>` during `Dispatch`, `Configure`, and `Query`. `Intercept_DestroyContext` erases the handle under `m_mutex` and waits on `InFlightCallGate::WaitForZero()` outside the lock before destroying the underlying left/right contexts.
- **`FidelityFxInterceptor::ApplyMvCorrection`**: AFR: the simulation advances every frame, so only the engine's object motion needs the eye stride (the same eye's history is two frames back). Sequential Dual-Pass replays one time. When the dispatch supplies a usable vertical FOV (`conventions.tanHalfFovY`), `current`, `previousFrame`, `sameEye`, and self-check camera projections all share that dispatch FOV so reprojection never mixes dispatch FOV with record FOV. The dispatch's `renderSize` becomes the correction and self-check region (size as given, both zero when either dimension is zero, bases zero) and the projection line's subrect and aspect; the aspect stays 1 when it is zero, since the textures are not visible here. Non-finite `motionVectorScale` inputs skip correction and leave engine motion vectors intact. Delegates MV-pass lifecycle, no-op bypass (`correction == nullptr && check == nullptr`, polling pending self-checks and keeping engine motion vectors untouched), and self-check report logging to the shared helpers in `src/ngx/upscaler_mv_helper.h`.
- **`FidelityFxInterceptor::AttachDirect`, `previousHost`**: Publish the host before any detour goes live: a game thread can enter a detour the moment it is enabled, and an entry point with no host fails the call.
- **`FidelityFxInterceptor::RecordDiagnostics`, `if (desc.reset) reset = true;`**: The engine may request a reset itself, not only our Discontinuity Flush.
- **`FidelityFxInterceptor::Intercept_Configure`, `left`**: Both eye contexts must hold the same settings.
- **`FidelityFxInterceptor::Intercept_Query`, `left`**: Both contexts share one description, so they answer alike.
- **`FidelityFxInterceptor::Intercept_Dispatch`, `FindInChain<ffxDispatchDescUpscale>`**: Walks the `pNext` chain rather than checking only the head descriptor. Non-upscale dispatches have no eye to route and no history to reset.
- **`FidelityFxInterceptor::Intercept_Dispatch`, `bypass`**: The motion vector pass: FSR3 reads the Injector's texture for this one dispatch. Monoscopic presentation (menus, 2D Floating Window Mode) keeps the engine's vectors.
- **`FidelityFxInterceptor::Intercept_Dispatch`, `if (wroteReset) upscale->reset = false;`**: Always undo our writes so a reused descriptor never carries our reset or texture into later dispatches.

### `src/fidelityfx/fidelityfx_interceptor.h`

- **`FidelityFxInterceptor`**: Gives FSR3 a Dual Feature Context like DLSS: an upscaler context created through the FidelityFX loader becomes two contexts with the same description behind one virtual handle, and dispatches route to the active eye's context. Mirrors NgxInterceptor (virtual handle, eye routing, Single-Context Bypass, reset on Discontinuity Flush). Context types it does not understand, such as frame generation, pass through untouched.
- **`FidelityFxInterceptor`, `IsVirtualContext`**: The handle value the game holds (what ffxCreateContext wrote), not a pointer to it.
- **`FidelityFxInterceptor`, `SetMotionVectorPassFactory` & `SetMvFixEnabled`**: Motion vector correction. Under Sequential Dual-Pass an upscale dispatch for an eye context first runs the same motion vector pass as DLSS, then FSR3 reads the corrected texture for that one call and the game's dispatch description is restored. `FidelityFxInterceptor` owns its own `m_mvRunner` (`UpscalerMvPassRunner`) enable and session-failure state independently of `NgxInterceptor`; `VRBridge` pushes `vrDlssMvFix` to both interceptors and reports the active attached upscaler's state (`FidelityFxInterceptor` when FSR3 is attached without NGX, otherwise `NgxInterceptor` when NGX is attached) so a session failure in one backend never disables the other.

### `src/ngx/mv_pass.cpp`

- **`MvPassShaderSource`, `return R"hlsl(`**: "main" is the pass-through: the output is the engine's motion vector, unchanged. "correct" mirrors mv_reprojection.cpp (CorrectMotionVector): it unprojects the pixel from reverse-Z depth through the current camera and adds project(same eye's previous camera) - project(previous rendered frame's camera), in pixels divided by the MV scale, to the engine's vector. The sky is a point on the far plane. Where a projection is impossible the engine's vector is copied. "selfcheck" mirrors mv_reprojection.cpp (EvaluateSample): per sample on a sparse grid it unprojects the pixel from reverse-Z depth through the current camera, projects it through the previous rendered frame's camera and writes the error of the engine's vector (times the MV scale DLSS receives) against that prediction, under both sign conventions, and also the scaled and raw engine vectors and the prediction themselves (summed on the CPU into mean magnitudes and least-squares ratios). It writes only to the results buffer.
- **`MvPassShaderSource`, `gF`, render subrect**: All three entry points work in the active render subrect, not in the textures. `gA.xy` is the subrect size (it was the texture size), so the thread bounds, the pixel to NDC mapping and the aspect (`gB.w`, filled by the pass as subrect width over subrect height) follow it. `gF` carries the motion vector base (x, y) and the depth base (z, w): "main" and "correct" read the motion vector at `id.xy + gF.xy`, the depth at `id.xy + gF.zw` and write the output at `id.xy + gF.xy`, so the output texture keeps the motion vector texture's size and layout and DLSS reads it with the same base. "selfcheck" lays its grid over the subrect and reads with the same offsets, the corrected output at the motion vector base. The pixel coordinates the maths sees stay subrect-local; only texture reads and writes add a base. mv_reprojection.cpp mirrors this in CorrectMotionVectorRegion and EvaluateRegionSample.
- **`PassConstants`, root constants vs a constant buffer**: The subrect adds four dwords (motion vector base x and y, depth base x and y) to the 44 the constants used. The render width and height need none: they replace the texture size in `a[0]` and `a[1]`. That makes 48, plus one for the descriptor table, 49 of the 64 dwords a root signature allows, so the values stay root constants and do not move to a constant buffer. A constant buffer would need its own upload memory per in-flight slot (the pass records on the game's command list and no fence says when the GPU has read it) and another descriptor and root parameter, where root constants are copied into the command list when `SetComputeRoot32BitConstants` is recorded. A static_assert in mv_pass.cpp fails the build above 63 constant dwords, 15 are left; the next feature to need more than that moves the block to a constant buffer then.
- **`Record`, `ResolveRenderRegion`**: The region of the correction request wins over the one of the self-check request (the interceptor fills both from the same parameters). It is resolved against both textures on every Record: a size of zero in either dimension means the whole texture, a size larger than the textures (wider or taller than the smaller of the two) means the whole texture too, a size that fits the textures but not after its base is clipped to what both textures hold, and a base outside a texture drops the whole region back to the full texture with zero bases. A bad value from the game then costs accuracy, never the pass: Disable() turns the correction off for the session.
- **`MvPassCompileShader`, `ResolveD3DCompile`**: Loads `d3dcompiler_47.dll` once per process and caches `PFN_D3DCompile` atomically so repeated pipeline initializations or shader compiles do not reload the compiler DLL. The compiler stays loaded for the process lifetime.
- **`Record`, validation & no-op bypass**: Validates that both depth and motion vectors are single-sample, single-slice (`DepthOrArraySize == 1`) 2D textures with valid matching dimensions (`1..16384`). When `in.correction == nullptr && in.selfCheck == nullptr`, skips GPU compute dispatch and returns `in.motionVectors` directly. When `in.correction == nullptr && in.selfCheck != nullptr`, skips the full-screen copy dispatch, runs only the self-check shader, and returns `in.motionVectors`. When correcting, transitions our own output texture shader resource -> UAV for the write -> back, while reading engine depth and motion vectors in the state the upscaler already requires.
- **`RecordSelfCheck`**: Searches from `m_checks % kReadbackSlots` for a readback slot with `!m_pending[slot].active` and skips recording when all slots are still active so GPU lag cannot overwrite a buffer being mapped or read on CPU. Stores the motion-vector `DXGI_FORMAT` per pending slot so `PollSelfCheck` reports it accurately even when no output texture was written.
- **`PollSelfCheck`, `ready`**: Advances `m_calls` when polled without an intervening `Record` (for example on frames that bypassed a no-op dispatch) so in-flight readbacks still drain after `kReadbackDelayCalls`. Every element carries the non-zero sequence stamp of the evaluation that wrote it; a mismatch means the GPU has not run that copy yet, so look again later.
- **`D3D12MotionVectorPass`, `TimingSlot`**: The pass records on the game's command list, so no fence says when its timestamps are written: they are read many calls later, and a slot whose start stamp is unchanged since its last read has not run yet.
- **`EnsureReadbackBuffers`, `LogWarn("MvPass: self-check readback buffer creation failed (" + HrString(hr)...`**: The self-check is a diagnostic: losing it must not cost the pass itself.

### `src/ngx/upscaler_mv_helper.h` & `src/ngx/upscaler_mv_helper.cpp`

- **`UpscalerDiagnostics`**: Shared per-context jitter summary, run-length tracking, armed-window countdown, and one-shot raw-range/projection log flags used by both `NgxInterceptor` and `FidelityFxInterceptor`.
- **`UpscalerMvPassRunner`**: Shared MV-pass ownership, session failure latching (`vrDlssMvFix`), and execution helper for both DLSS and FSR3. When `inputs.correction == nullptr && inputs.selfCheck == nullptr`, polls any existing pass's `PollSelfCheck()` and returns `{handled = true, swapped = false, output = inputs.motionVectors}` without lazily creating or dispatching a full-screen pass-through compute shader.
- **`BuildMvCorrectionRequest` & `LogSelfCheckReport`**: Shared correction-request builder (including finiteness and non-zero scale validation) and self-check report logger keeping NGX and FSR3 behavior aligned.

### `src/ngx/mv_pass.h`

- **`MvSelfCheckRequest`**: The motion vector pass recorded on the game's command list just ahead of an upscaler evaluation. It reads the engine's depth and motion vectors and, when correcting, writes motion vectors into a texture the Injector owns. The GPU work sits behind this interface so the interceptor is testable with a fake. Asks the pass to predict the engine's motion vectors for static geometry from depth and the camera records and to score the engine's vectors against the prediction. The prediction is only measured: when `correction` is null, no copy shader runs and `in.motionVectors` is returned directly. The pass fills in the render aspect itself.
- **`MvSelfCheckRequest`, `nearEstimate`**: The check feeds the automatic near plane estimate: it always targets the previous rendered frame's camera and reads the engine's original vectors, and its report carries a mvreproj::NearSolution computed with current.nearClip as the assumed near.
- **`BuildMvSelfCheckRequest`**: Builds the self-check request for one evaluation from the raw camera records, or says why it cannot (missing record, unusable projection). The prediction targets the previous rendered frame's camera; when corrected is a Correct plan the evaluation's vectors are re-aimed at the same eye's previous camera, so it targets that camera instead. Built from the records, not the plan, so it also works on frames the plan declines to correct.
- **`MvCorrectionRequest`**: Asks the pass to re-aim the engine's motion vectors from the previous rendered frame's camera at the same eye's previous camera (see mv_reprojection.h). Absent (null) means no copy shader runs and `in.motionVectors` is returned directly. The pass fills in the render aspect itself.
- **`MvCorrectionRequest`, `toSameEye`**: current camera space -> same eye's previous camera
- **`MvCorrectionRequest`, `objectMotionFactor`**: Multiplies the engine's object-motion component only (1 under Sequential Dual-Pass, the eye stride under Alternate Frame Rendering). See mvreproj::CorrectMotionVector.
- **`MvCorrectionRequest`, `gateNonStatic`**: Pixels whose engine vector is not static-consistent (mvreproj::IsStaticConsistent) keep it unchanged. NGX turns it on. FidelityFX leaves it off: its correction is verified as it is.
- **`MvCorrectionRequest`, `region` & `MvSelfCheckRequest`, `region`**: The active render subrect: its size and the base of the motion vector and depth reads (DLSS `DLSS.Render.Subrect.Dimensions.*`, `DLSS.Input.MV.Subrect.Base.*`, `DLSS.Input.Depth.Subrect.Base.*`). A size of zero means the whole texture and an absent base is zero; the pass resolves it against the textures it is given (mvreproj::ResolveRenderRegion), the interceptor cannot know their size. FidelityFX sets it from `ffxDispatchDescUpscale::renderSize` with zero bases (zero in either dimension is zeroed in both); the interceptor never sees the textures, so an oversized `renderSize` is resolved by the pass.
- **`MvProjectionDiag`, `region`**: Printed, when `hasRegion` is set (NGX and FidelityFX), on the vrDlssDiag projection line as `subrect=WxH mvBase=(x, y) depthBase=(x, y)`, or `subrect=full-texture` when no size was given. The line's aspect is the subrect's, the one the pass uses.
- **`MvPassInputs`, `depth`**: The engine's resources, read in the state the upscaler already requires (never transitioned).
- **`MvPassResult`, `output`**: When `correction` is non-null, the Injector's motion vector texture in the state the upscaler requires (valid until the upscaler evaluation that follows has been recorded). When `correction` is null, `in.motionVectors` directly without running a copy shader.
- **`IMotionVectorPass`, `PollSelfCheck`**: Self-checks whose results have been read back since the last call. The readback lags the recording by a few evaluations (no fence on the game's queue).

### `src/ngx/mv_reprojection.cpp`

- **`ReverseZToViewDepth`, `if (!(depth > nearClip / kInfiniteSkyViewDepth)) return kInfiniteSkyViewDepth;`**: depth \<= near / cap would exceed the cap (and 0 divides by zero): that is the sky.
- **`EvaluateSample`, `rotP`**: The same point as if infinitely far: only the relative rotation moves it. Depth cancels in the projection, so the unit direction stands in for the point.
- **`SolveNear`, `retained`**: At candidate scale s a term is outside the near field when its view depth z0 / s reaches the cutoff (a term without a depth always is), and an inlier when its vector matches the static prediction R + s T.
- **`SolveNear`, `ratios`**: Candidate scales: the per-sample ratios (quantiles when there are many). The best candidate is the one most samples agree with; a camera-attached or moving minority cannot pull it the way it pulls a mean.

### `src/ngx/mv_reprojection.h`

- **`namespace fs25vr::mvreproj {`**: CPU mirror of the motion vector self-check shader (see mv_pass.cpp). The shader and these functions implement the same steps, so the conventions they share are pinned down by unit tests that need no GPU.

  Conventions (all assumptions the self-check exists to prove in game):

  - Depth is reverse-Z (DLSS creation flag DepthInverted): 1 at the near plane, 0 at the far plane.
  - Camera space is the engine camera node's: +X right, +Y up, looking down -Z.
  - Pixel coordinates have the origin top-left, +Y down; pixel centres sit at +0.5.
  - The motion vector DLSS receives is the engine's vector times the MV scale it is given, in pixels. Two sign conventions are scored: "to previous" (vector = previous position - current position, which is DLSS's documented convention) and "to current" (the opposite).

- **`Projection`, `infiniteDepth`**: Reverse-Z with an infinite far plane (FSR3 DepthInfinite): view depth = nearClip / depth, depth 0 is infinitely far and farClip is unused. Only the camera that rendered the depth buffer reads it.
- **`kInfiniteSkyViewDepth`**: View depth given to a sky pixel (depth 0) under an infinite far plane: far enough that translation is below a hundredth of a pixel, near enough for float32 to keep the rotation exact.
- **`kStaticGateAbsPx`**: Static-consistency gate

  The correction and the near estimate both assume static world pixels. A pixel is static-consistent when the engine vector e (pixels, after the scale) is within max(kStaticGateAbsPx, kStaticGateRelative \* |d|) of the static prediction d toward the previous rendered frame's camera. Camera-attached geometry (e is about 0 while d is large) and moving objects fail it. Shared by the CPU mirror and the "correct" shader.

- **`kMinNearSamples`**: Near plane estimate

  For static geometry the engine vector (pixels, after the scale) is e = R + T / near_true, where R is the rotation-only displacement and T the translation part of the prediction to the previous rendered frame's camera, computed with an assumed near n0 (T = predicted - R, scaling as 1/near under infinite reverse-Z). Least squares gives s = sum((e - R).T) / sum(T.T) and near_true = n0 / s.

- **`kMinInformativeTranslationSq`**: A sample only informs the ratio when its translation is at least a pixel; below that every s is consistent.
- **`kNearFieldViewDepth`**: Samples closer than this (metres, reconstructed at the candidate scale: view depth z0 / s) are camera-attached geometry or hands and tools; they are left out of the fit. Evaluated per candidate, so a wrong estimate cannot exclude the world and lock itself in.
- **`SolveNear`**: Solves for the renderer's near from a self-check recorded against the previous rendered frame's camera (not the same-eye one) on the engine's original vectors, with n0 = assumedNear. A RANSAC-style search over candidate scales keeps the one with the most samples that pass IsStaticConsistent (camera-attached and moving samples fail it) outside the near field, then refines it by least squares over those inliers. Refuses s \<= 0, too few samples, and too low an inlier count or fraction.
- **`UnprojectAtViewDepth`**:

  ```text
  Per-eye correction (Sequential Dual-Pass)

  The engine's motion vector points at where the pixel was in the previous *rendered* frame, which under
  Sequential Dual-Pass is the other eye's frame. A per-eye upscaler history is one same-eye frame back,
  so the vector is re-aimed: unproject the pixel through the current camera, then add
    project(same eye's previous camera, W) - project(previous rendered frame's camera, W)
  (pixels) to it. The camera part is replaced; the engine's object motion stays.
  ```

- **`CorrectMotionVector`**: Corrects one pixel's engine vector (in the units DLSS receives it: the stored value times the scale). outX/outY receive the corrected stored vector. Returns false and leaves the engine's vector untouched when no correction is possible (a scale of zero, or the point behind either camera). The sky corrects like a point on the far plane, which carries the camera rotation.

  With gateNonStatic a pixel that is not static-consistent (IsStaticConsistent: the engine vector against the static prediction toward the previous rendered frame) keeps the engine's vector and returns false.

  objectMotionFactor multiplies the engine's object-motion component (its vector minus the static-scene prediction toward the previous rendered frame) and nothing else. Sequential Dual-Pass leaves it at 1: the second sub-pass replays the same simulation time. Alternate Frame Rendering advances the simulation every frame, so the engine's object motion spans one frame while the same eye's history is two frames back: it passes kAfrEyeStride. The camera component spans the right gap by construction.

- **`RenderRegion`, `ResolveRenderRegion`, `CorrectMotionVectorRegion`, `EvaluateRegionSample`**: The active render subrect and its CPU mirror. The point functions above take pixel coordinates and the size they map to NDC with; with a subrect those are subrect-local coordinates and the subrect size (not the texture's), and the texture reads add the bases, which differ between the motion vectors and the depth. CorrectMotionVectorRegion mirrors the "correct" dispatch over the whole subrect, writing the motion vector texture at its base; EvaluateRegionSample mirrors one "selfcheck" grid cell, the grid spanning the subrect. Both set the projections' aspect to subrect width over subrect height, as the pass does, whatever the caller left in it. A texture the size of the subrect with zero bases gives the point functions' results.

### `src/ngx/near_estimator.cpp`

- **`NearEstimator::Submit`, `if (solution.used < mvreproj::kMinNearSamples || !(solution.inlierFraction >=...`**: Low confidence: hold the previous value rather than let a poorly supported solution into the window.
- **`NearEstimator::Submit`, `if (m_published > 0.0f && m_window.size() >= kJumpSolutions) {`**: A real jump (a different camera): the latest kJumpSolutions agree with each other, and the published value is not within the plausible factor of them. The window restarts from those solutions.

### `src/ngx/near_estimator.h`

- **`NearEstimator`**: Smooths the per-evaluation near plane solutions (mvreproj::SolveNear) into the one value the correction uses: a median over the last kWindow confident solutions, published with hysteresis so it does not jitter, and nothing at all until a few solutions exist (the caller then falls back to the camera record's near). Holding the previous value beats publishing a spike: solutions with too few inliers are dropped, and the published value stays within kPlausibleFactor of the previous one unless kJumpSolutions consecutive solutions agree on a new value (a camera change: cab versus on foot). Thread-safe: solutions arrive from the render thread, a reset can come from the script thread.
- **`NearEstimator`, `Reset`**: Forgets everything, and ignores solutions recorded on evaluations before fromEvalIndex (their readbacks may still be in flight when the scene changes).

### `src/ngx/ngx_interceptor.cpp`

- **`s_featureHost`**: The instance whose detours are live. The detour entry points are plain function pointers, so they resolve the interceptor that installed them here instead of reaching for the singleton.
- **`NgxInterceptor::~NgxInterceptor`, `m_mvRunner.ReleaseForProcessTermination()`**: Releasing GPU objects while the process is going down is not safe; the OS reclaims them.
- **`NgxParameterImpl::CopyFrom`**: Uses an explicit `NgxParamRegistry` tracked-instance lookup instead of `dynamic_cast` on foreign `NVSDK_NGX_Parameter*` objects, and copies foreign parameter blocks via a typed `kKnownNgxKeys` table (`Float`, `Uint`, `Int`, `D3D12Resource`, where `Uint` probes `unsigned long long` first) so floats, 64-bit integers, and subrect coordinates preserve their types without `unsigned int` coercion.
- **`kKnownNgxKeys`, `DLSS.Input.MV.Subrect.Base.X/Y`**: The motion vector subrect base is a key of the table like the depth and output ones, so a parameter block copied for the left and right feature of a Virtual NGX Handle carries it; without it the copy would read as a base of zero.
- **`ReadRenderRegion`**: The region handed to the pass is read from the evaluation's own parameters: `DLSS.Render.Subrect.Dimensions.Width/Height`, `DLSS.Input.MV.Subrect.Base.X/Y` and `DLSS.Input.Depth.Subrect.Base.X/Y`. A missing value reads as zero. A zero in either dimension zeroes both, since half a subrect means nothing, and the pass takes the whole texture; each base falls back to zero on its own. The interceptor does not look at the textures: their size is the pass's to resolve. The aspect the projection line shows is the subrect's, or the Width/Height parameters' when no subrect was given.
- **`NgxInterceptor::MatchesNgxName`, `filenameOnly`**: Strips parent directory components before matching so directory names containing `dlss` never suppress hooking `nvngx.dll`. Still rejects child plugin DLL filenames (Super Resolution, Frame Generation, Ray Reconstruction, Update service) to ensure we hook the core runtime / loader.
- **`previousHost`**: Publish the host before any detour goes live: a game thread can enter a detour the moment it is enabled, and an entry point with no host fails the call.
- **`NgxInterceptor::GetTargetUpscalingDimensions`, `proxy`**: Pass-Through Mode: an inactive proxy would report the mirror target resolution, not the headset's.
- **`NgxInterceptor::AttachModule`**: Ignores low-bit pseudo-handles, resolves fallback `nvngx.dll` via `GetModuleHandleW` + the original unhooked `LoadLibraryW` trampoline outside `m_mutex`, and checks `NVSDK_NGX_D3D12_AllocateParameters` / `DestroyParameters` / `GetCapabilityParameters` from `nvngx.dll` when not exported by the loaded module.
- **`NgxInterceptor::NotifyModuleLoaded`**: LoadLibrary can be hooked only once per process and this interceptor owns those hooks, so a load of the FidelityFX loader is routed to its interceptor from here.
- **`NgxInterceptor::InstallModuleLoadHooks`**: Publish the host before any detour goes live, verify every `LoadLibrary*` target pointer and `.Install()` return value (rolling back all already-installed hooks if any install fails). Ignore `LOAD_LIBRARY_AS_DATAFILE*` / `LOAD_LIBRARY_AS_IMAGE_RESOURCE` loads and low-bit pseudo-handles in `Intercept_LoadLibrary*`.
- **`NgxInterceptor::Intercept_CreateFeature`, `InFeatureID != NVSDK_NGX_Feature_SuperSampling`**: Only SuperSampling features are virtualized behind dual left/right handles; other NGX features (such as DLSS-G / Frame Generation) pass through to the original `CreateFeature` untouched.
- **`NgxInterceptor::Intercept_ReleaseFeature` & `AcquireVirtualHandle`**: Virtual handles are stored by `std::shared_ptr<VirtualNgxHandle>` and leased with `InFlightLease<VirtualNgxHandle>` during evaluation. `Intercept_ReleaseFeature` removes the handle from `m_virtualHandles` and waits on `InFlightCallGate::WaitForZero()` outside `m_mutex` before releasing `hLeft` and `hRight`.
- **`NgxInterceptor::Intercept_EvaluateFeature`, `SavedPresetOverrides` & `prevSharpness`**: Overridden `DLSS_Hint_Render_Preset*` and `Sharpness` parameters are restored to their pre-evaluation values (or unset if absent beforehand) after `origEval` returns.
- **`NgxInterceptor::RecordDiagnostics`, `resetParam`**: The engine may request a reset itself, not only our Discontinuity Flush. Reuses the single `CameraRecordStore::Resolve(activeEye)` snapshot resolved once per evaluation.
- **`vHandle`**: One registry lookup resolves the Virtual NGX Handle; the bridge read above is reused for the bypass and eye-index decisions instead of re-taking the interceptor lock.
- **`eyeStride`**: Eye-stride compensation only applies when consecutive evaluations of a context are two frames apart: AFR alternating a virtual handle's two eye contexts during stereo presentation, which starts at the Companion Mod handshake. SDP per-eye contexts use their own diagnostic multiplier (1.0x unless set). The monoscopic single-context bypass, a handle that was not split per eye, and pre-handshake (quad layer) frames are 1.0x.
- **`afrFallbackMulX`**: Under AFR the eye-stride multiplier (vrDlssMvScale) is only the fallback for when the motion vector pass is off or has disabled itself. While the pass is available, the correction handles the stride itself (it scales the object-motion component only), so the multiplier is held back here and applied below only if the pass did not take over this evaluation.
- **`scale`**: An absent MV scale means 1.0 to DLSS, which is also what we restore it to.
- **`prevMv`**: The motion vector pass: DLSS reads the Injector's texture for this one evaluation, then the game's motion vectors are put back. Monoscopic presentation (menus, 2D Floating Window Mode) and handles that are not split per eye keep the engine's motion vectors.
- **`effScaleX`**: Per-eye correction: re-aim the engine's vectors from the previous rendered frame's camera at the same eye's previous camera. Frames without a usable plan (missing record, a zero MV scale) get the engine's vectors back unchanged.
- **`nearOverride`**: Near plane: a manual override wins, then the automatic estimate, then the camera record's.
- **`BuildMvCorrectionRequest` (`objectMotionFactor`)**: Passed `eyeStride ? mvreproj::kAfrEyeStride : 1.0f` by `NgxInterceptor::Intercept_EvaluateFeature` (built in `src/ngx/upscaler_mv_helper.cpp`). Under AFR the simulation advances every frame, so only the engine's object motion needs the eye stride (the same eye's history is two frames back).
- **`BuildMvCorrectionRequest` (`gateNonStatic`)**: Passed `true` by `NgxInterceptor::Intercept_EvaluateFeature` (built in `src/ngx/upscaler_mv_helper.cpp`). Camera-attached geometry (the cab) and moving objects keep the engine's vector.
- **`checkRequest`**: Self-check (vrDlssDiag window only): predict the engine's vectors from depth and the camera records and score them. Measured only; when `correction` is null no copy shader runs and the engine's original motion vectors are returned directly.
- **`nearRequest`**: Automatic near plane estimate, running whenever the correction uses the infinite reverse-Z depth model (`m_depthModelInfinite == true`, not under `vrDlssDepthModel finite`, because `mvreproj::SolveNear` assumes the infinite-depth scaling law): every Nth cross-eye evaluation records a sparse self-check against the previous rendered frame's camera on the engine's original vectors; it is read back a few evaluations later like any self-check. Missing records are skipped, and toggling `SetDepthModelInfinite` resets the estimator via `ForgetNearEstimate()`.
- **`if (infiniteDepth && nearOverride <= 0.0f && resolvedCameras->current && resolvedCameras->previousFrame &&`**: One check per evaluation: on its every Nth evaluation the estimate takes the slot, also in a diagnostics window (which arms itself at start up and on mode changes).
- **`if (eyeStride && mvFixWillRun && !mvPassHandled && mutableParams) {`**: AFR with the pass expected to run but not taking over (it failed on this evaluation, or the engine's depth or vectors were unavailable): fall back to eye-stride scaling. When the pass is healthy and intentionally bypassed a no-op frame (`correction == nullptr && check == nullptr`), `mvPassHandled` stays true so AFR keeps 1x scaling on the engine's original motion vectors.
- **`if (wroteScale) {`**: Always undo our write so a reused parameter block never compounds the multiplier
- **`NgxInterceptor::Intercept_LoadLibraryW`, `orig`**: No trampoline means the hook is already gone, so the plain call cannot re-enter this detour.

### `src/ngx/ngx_interceptor.h`

- **`NgxInterceptor`, `VRBridge`**: Dependencies are wired by InjectorRuntime (or by a test). The interceptor never falls back to a global singleton: an unset dependency reads as null and its feature degrades gracefully. VRBridge dependency for mode, menu and discontinuity state
- **`NgxInterceptor`, `FidelityFxInterceptor`**: The FidelityFX interceptor shares this interceptor's LoadLibrary hooks: a load of the FidelityFX loader is forwarded to it, and CheckAndAttachLoadedModule also checks for an already loaded one.
- **`NgxInterceptor`, `GetOriginalCreateFeature`**: Getters for original function pointers. They read the detour's trampoline, which FunctionDetour publishes before the patch goes live, so a call racing the install already sees it.
- **`NgxInterceptor`, `kDefaultAfrMvScale`**: Eye-Stride Motion Vector compensation under AFR (ADR-0015). Overridable via SetMvScaleMultiplier; SDP always evaluates at 1.0x.
- **`NgxInterceptor`, `GetSdpMvScaleMultiplierX`**: Diagnostic multiplier for per-eye contexts under SDP (1.0 by default, independent of the AFR one).
- **`NgxInterceptor`, `SetMvFixEnabled`**: Motion vector pass (vrDlssMvFix). While on, a compute pass recorded on the game's command list ahead of each per-eye DLSS evaluation produces the motion vectors DLSS receives for that one evaluation. On by default. A pass failure turns it off for the session (the engine's motion vectors are then used) and "on" no longer takes effect. Returns the resulting enabled state, so a request to turn it on after a failure reads false.
- **`NgxInterceptor`, `SetDepthModelInfinite`**: Depth model the correction and the self-check read the engine's depth with (vrDlssDepthModel). Infinite (the default): reverse-Z with an infinite far plane, view depth = near / depth, the model the engine's FSR3 path declares (FFX_UPSCALE_ENABLE_DEPTH_INFINITE) and the same renderer feeds DLSS. Finite: reverse-Z between the camera record's near and far planes. For A/B comparison.
- **`NgxInterceptor`, `SetNearClipOverride`**: Near plane in metres for the correction and the self-check, on every camera. The Companion Mod sets it per camera mode (vrDlssNearClipCab / Outside / OnFoot) as the player enters, leaves or switches cameras. m > 0 is a manual override and always wins. 0 (the default, also written `auto`) estimates the renderer's near from the engine's own motion vectors (see mvreproj::SolveNear): the Companion Mod's camera record reports the same near for every camera while the renderer's differs (about 0.1 in a vehicle cab, 0.15 on foot). Until the first estimate, and after a Discontinuity Flush, the record's near is used. Negative or non-finite values count as 0.
- **`NgxInterceptor`, `kDefaultDiagEvaluations`**: Evaluation diagnostics: while armed, every EvaluateFeature logs a trace line and feeds a per-context jitter summary, logged when the countdown reaches zero. Armed automatically when a feature is virtualized or the Stereo Presentation Mode changes, and on demand (vrDlssDiag).
- **`NgxInterceptor`, `FeatureHost`**: The interceptor whose detours are live, or null when none is. Published before the detours are installed and cleared after they are removed, so a live detour always finds its host.
- **`NgxInterceptor`, `m_mvRunner`**: Shared `UpscalerMvPassRunner` instance managing the motion vector pass for DLSS (returns the texture to swap into DLSS, or leaves the engine's original motion vectors untouched on no-op bypass or session failure).

### `tests/test_dlss_evaluation.cpp`

- **`SetUp`, `m_bridge.SetCompanionActive(true);`**: Stereo presentation (and with it AFR eye alternation) starts at the Companion Mod handshake.
- **`DlssEvaluationTest.DeriveDlssRenderResolutionScalesAcrossAllQualityModes`, `fallback`**: Unknown quality value: gracefully defaults to 1.0f (native/DLAA, no downscale artifacts)
- **`DlssEvaluationTest.TargetResolutionPrefersSwapchainRenderResolutionOverOpenXrRecommendedView`, `decoupledW`**: Target render resolution (1920x1080) MUST take precedence over supersampled HMD view (4940x4136)
- **`DlssEvaluationTest.SingleContextBypassEvaluatesAt1xUnderAfr`, `bridge.Set2DViewActive(true);`**: 2D Floating Window and GUI menu frames are monoscopic and one frame apart
- **`DlssEvaluationTest.AfrEvaluatesAt1xBeforeCompanionHandshake`, `bridge.SetCompanionActive(false);`**: Main menu before the handshake: presented as a quad layer, so parity never advances and every evaluation of the context is one frame apart, even with AFR selected.
- **`DlssEvaluationTest.AfrEvaluatesAt1xForHandleNotSplitPerEye`, `plainHandle`**: A handle the interceptor did not virtualize is a single context evaluated every frame.
- **`MvCorrectionEvaluationTest.TheEngineDepthIsReadAsInfiniteReverseZByDefault`, `EXPECT_TRUE(c.current.infiniteDepth);`**: Only the camera that rendered the depth buffer reads it.
- **`AutoNearTest.EveryFourthCrossEyeEvaluationRecordsAnEstimateOutsideADiagnosticsWindow`, `EXPECT_NEAR(r.toPrevious.c[0], -0.064f, 1e-5f);`**: It targets the previous rendered frame's camera (the right eye, 0.064 m aside), not the same eye's.
- **`AutoNearTest.ADiscontinuityFlushForgetsTheEstimateAndReadbacksStillInFlight`, `for (size_t i = 0; i < NearEstimator::kMinSolutions; ++i) m_pass->pendingRepo...`**: A solution recorded before the flush and read back after it describes the old scene.

### `tests/test_fidelityfx_interceptor.cpp`

- **`FfxMvConventionsTest.InfiniteDepthTakesTheNearPlaneWhicheverFieldCarriesIt`, `desc.cameraNear = 0.1f;`**: The far field is meaningless with an infinite far plane: FLT_MAX, zero, or the near plane swapped in.
- **`FfxMvConventionsTest.ANegativeXMotionVectorScaleIsReadWithItsSign`, `desc.motionVectorScale = {-3004.0f, 1690.0f};`**: -width/2, +height/2 of a 6008x3380 render, as seen in game
- **`SetUpSdpWithRecords`, `m_bridge.SetRenderingMode(mode);`**: switching mode drops camera records, so it comes first
- **`FfxMvCorrectionTest.InfiniteDepthContextsAreCorrectedAndTheRequestSaysSo`, `context`**: The game's FSR3 flags: HDR | DepthInverted | DepthInfinite (0x19), with a negative x scale.

### `tests/test_mv_reprojection.cpp`

- **`namespace {`**: Static-consistency gating (vrDlssMvFix, NGX)

  The correction assumes the pixel is static world. A pixel that moves with the camera (cab interior) or on its own (another vehicle) has an engine vector that disagrees with the static prediction toward the previous rendered frame: |e - d| > max(kStaticGateAbsPx, kStaticGateRelative \* |d|). Those pass through.

- **`namespace {`**: AFR Under AFR the previous frame is the other eye and the same eye's previous frame is two frames back. The simulation advances every frame, so the engine's object motion covers one frame where the same-eye history is two frames back: object motion takes the eye-stride factor, camera motion does not.
- **`namespace {`**: Automatic near plane estimate (vrDlssNearClip auto)

  For static geometry the engine vector is e = R + T / near_true: R the rotation-only displacement, T the translation part of the prediction computed with an assumed near n0. s = sum((e-R).T) / sum(T.T) and near_true = n0 / s. The expected values below are worked out by hand.

- **`MvRenderSubrectTest`, `RegionScene`**: Render subrect. The scene is a fronto-parallel plane seen by a camera 1 m aside, so the static shift is (h / 2) / (tanHalfFov \* z) pixels with h the SUBRECT height: 12.5 px for a plane 2 m away and 6.25 px for one 4 m away in a 100x50 subrect, where the texture's 100 rows would give 25 and 12.5. Everything in the texture outside the subrect is a sentinel, so a read at the wrong base, or a write outside the subrect, shows. The depth step sits at a different column than the motion vector step, so swapped bases show too. The D3D12MotionVectorPassTest cases run the same scene through the real shaders on WARP and compare with it.
- **`MvRenderSubrectEvaluationTest`**: The Interceptor's side: the size and the three base pairs reach both requests (the correction, the vrDlssDiag self-check and the automatic near estimate's) as the game set them; zero and absent values stay zero in the request and the pass reads them as the whole texture.
- **`NearEstimateTest.TheRotationIsSubtractedBeforeFitting`, `samples`**: A large rotation on top of the translation must not bias s: with R left in, s would be far from 1.5.

### `tests/test_near_estimator.cpp`

- **`NearEstimatorTest.TheSpikesSeenWhileDrivingDoNotMoveTheEstimate`, `e`**: The log of the vehicle driving: 0.107, 0.174, 0.401, 0.334, 0.167, 0.221, 0.108, 0.100, 0.434, 0.269.

### `tests/test_ngx_interceptor.cpp`

- **`NgxInterceptorTest.SecondInterceptorCannotTakeOverLiveModuleLoadHooks`, `other`**: Taking over the host would leave the live LoadLibrary detours without a trampoline, and they would recurse into the hooked LoadLibrary until the stack overflowed.

### `tests/test_virtual_ngx_handle.cpp`

- **`VirtualNgxHandleTest.MatchesNgxNameFiltering`, `EXPECT_FALSE(NgxInterceptor::MatchesNgxName(L"nvngx_dlss.dll"));`**: Child plugin DLLs MUST BE REJECTED to prevent hook hijacking and mismatched handle crashes
- **`VirtualNgxHandleTest.ParameterDetoursAndNativeMirroringOnFeatureCreation`, `virtualHandle`**: When creating a feature, right handle creation allocates native parameters, mirrors to it, and destroys it

## Status
Accepted.

## Considered Options
- Leave the decisions next to the code (rejected, ADR-0041).
- Rewrite each one as a short record of its own (rejected: 110 entries for one area, and every rewrite could lose a measured fact).
- **Move them as they stand into one record for the area, under the file and symbol they belong to (selected).**

## Consequences
- A change to one of these files starts with a search of this record for the symbol it touches. A change that overturns an entry edits the entry in the same pull request.
- An entry whose symbol is renamed or deleted has to be renamed or deleted here by hand. Nothing checks it.
