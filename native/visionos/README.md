# NEMESIS PACT Spatial — visionOS + WebXR

The new **PactVision** application is a native visionOS ImmersiveSpace with Mixed/Full environment modes, not the iPad compatibility window. It consumes the same C++ game, score, Japanese/English vector fonts, pilot profile, and mission definitions as the other native ports. The WebXR version compiles that same game/score to WebAssembly and renders actual 3D tabletop geometry through WebGL 2, once per tracked WebXR view.

## Placement and input

- AURA reference: `native/geometry/tabletop.h`. Board width remains 1.05 m. For Vision Pro and WebXR comfort the center is 0.23 m below and 1.05 m in front of initial tracked viewer pose, and the physical table is tilted 25° toward the viewer. The full arena and HUD are visible without clipping the near edge at straight-ahead gaze. Input uses the inverse of that same rigid transform. It stays world-relative afterward, with explicit Recenter; it is not head-locked.
- Native: RealityKit LowLevelMesh and MaterialX geometry color/UV opacity preserve continuous per-vertex linear RGB and alpha on actual 3D hull, chassis, crown and effects; the compositor supplies stereo tracking. Only planar landscape and menu/HUD layers are GPU-rasterized from the live authored vector triangles in draw order, using Metal linear blending and explicit opacity. This eliminates the former coplanar depth artifacts without turning the world into a flat video. Fixed chamfer clipping keeps art inside the physical instrument case. Native system indirect/direct gesture targets and HoverEffect are used, not continuous eye coordinates. Look, pinch to select, pinch-drag to steer/aim; lift to release.
- WebXR: `navigator.xr.isSessionSupported('immersive-vr')`, real XRSession per-eye projection/inverse view, per-eye sRGB framebuffer and supported MSAA with correctly interpolated/blended linear-light vertex colors. Apple Vision Pro transient-pointer starting gaze ray or tracked-pointer controller ray selects game targets; subsequent motion is hand/controller motion. Release/visibility/exit clears input. Recenter/Exit are rendered on the physical board, not head-locked. Touch, mouse, keyboard remain available in ordinary browser mode.
- Gaze direction from a user's continuous eye tracking is not accessible or collected. No network is needed for gameplay; browser saves use a bounded local-only virtual WASI save filesystem and native C++ checksum/rename logic. Original audio is synthesized by the existing native mixer.

Official references: [RealityKit targeted entity gestures](https://developer.apple.com/documentation/realitykit/responding-to-gestures-on-an-entity), [HoverEffectComponent](https://developer.apple.com/documentation/realitykit/hovereffectcomponent/), [WebKit natural input](https://webkit.org/blog/15162/introducing-natural-input-for-webxr-in-apple-vision-pro/).

## 1.4.0 graphics parity (visual refinement, build 3)

The prior XR path selected an independently simplified chassis scene, coarse title/menu panels, and substitutes for glow, telegraph and projectile shapes. The new shared XR packet preserves the 1.4 native edition's actual six authored landscapes, astrolabe/crown, emissive facets, ships and enemies, gradient/particle/laser cues and typography. Painter layer depths are compressed into board-scale geometry while retaining true model relief. The XR input layout and hit rectangles remain unchanged; the flat iOS/Android/Windows visuals and simulation are unchanged.

- Vision native color path no longer averages triangle colors into quantized palette. A real-time Metal vector compositing pass preserves alpha ordering for the sky and UI; depth-tested world geometry stays stereo.
- In browser, the same C++ source streams exact shared visual data to WebGL 2. A reusable sRGB eye target performs linear blending, resolves supported MSAA, and composites to each actual eye viewport.
- A title visual regression test checks >3,000 original gradient triangles, >3,000 translucent triangles, genuine world relief, and separate source landscape span. This is source-level evidence, not an HMD framerate benchmark.

## Run

- Open `native/visionos/PactVision.xcodeproj`, scheme **PactVision**, select Vision Pro Simulator or signed device destination. Xcode 27.3 was used; deployment target visionOS 2.0.
- `npm run build` generates the existing original bundle plus `public/spatial/`. Serve that folder on localhost or HTTPS. `/spatial/` is the separate WebXR entry. No hosting change is required to play locally. Native iOS/iPadOS target remains unchanged.
- Rebuild `native/webxr/pact.wasm` from source with the official [wasi-sdk](https://github.com/WebAssembly/wasi-sdk) 35.0: `WASI_SDK_PATH=/path/to/wasi-sdk native/webxr/build.sh`. The committed WASM is generated from this repository; font notices are maintained and copied into hosted output.
- `node --test native/webxr/test.mjs` runs native WASM engine, storage, audio and synthetic input/placement tests. Tests do not emulate an Apple user's eye tracking.

## Validation (MacBook Air, 2026-12-27)

Native compiled for arm64 visionOS simulator and signed arm64 device archive; simulator ran both Mixed and Full ImmersiveSpace, rendered real 3D color geometry, exited/re-entered via debug lifecycle smoke, and debug-only scripted selections entered combat (not hardware eye input). WebKit and Chromium headless engines rendered real flat WebGL at iPhone/iPad viewport sizes and accepted touch; a mocked standard XR space supplied two distinct eyes, first-contact/sign/combat with transient-pointer selection, exit/re-entry. These synthetic WebXR tests are not an actual Safari Vision Pro headset session. No physical Vision Pro was connected; eye-tracking accuracy/latency, headset performance, and user comfort remain to be measured. The corrected placement and tilt keep the board in view; physical HMD field of view and comfort still need real-device validation.
