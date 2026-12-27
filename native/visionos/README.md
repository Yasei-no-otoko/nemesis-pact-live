# NEMESIS PACT Spatial — visionOS + WebXR

The new **PactVision** application is a native visionOS ImmersiveSpace with Mixed/Full environment modes, not the iPad compatibility window. It consumes the same C++ game, score, Japanese/English vector fonts, pilot profile, and mission definitions as the other native ports. The WebXR version compiles that same game/score to WebAssembly and renders actual 3D tabletop geometry through WebGL 2, once per tracked WebXR view.

## Placement and input

- AURA reference: `native/geometry/tabletop.h`. Board width remains 1.05 m and game-coordinate mapping is identical. For Vision Pro comfort the board center is 0.30 m below and 0.85 m in front of the initial tracked viewer pose, yaw-only; this moves the lower HUD farther inside the view. It stays world-relative afterward, with explicit Recenter; it is not head-locked.
- Native: RealityKit LowLevelMesh for world/UI geometry; palette texture preserves flat vertex colors (RGB 5-bit and alpha 4-bit per triangle, gradients averaged); the compositor supplies stereo tracking. Native system indirect/direct gesture targets and HoverEffect are used, not continuous eye coordinates. Look, pinch to select, pinch-drag to steer/aim; lift to release.
- WebXR: `navigator.xr.isSessionSupported('immersive-vr')`, real XRSession per-eye projection/inverse view. Apple Vision Pro transient-pointer starting gaze ray or tracked-pointer controller ray selects game targets; subsequent motion is hand/controller motion. Release/visibility/exit clears input. Recenter/Exit are rendered on the physical board, not head-locked. Touch, mouse, keyboard remain available in ordinary browser mode.
- Gaze direction from a user's continuous eye tracking is not accessible or collected. No network is needed for gameplay; browser saves use a bounded local-only virtual WASI save filesystem and native C++ checksum/rename logic. Original audio is synthesized by the existing native mixer.

Official references: [RealityKit targeted entity gestures](https://developer.apple.com/documentation/realitykit/responding-to-gestures-on-an-entity), [HoverEffectComponent](https://developer.apple.com/documentation/realitykit/hovereffectcomponent/), [WebKit natural input](https://webkit.org/blog/15162/introducing-natural-input-for-webxr-in-apple-vision-pro/).

## Run

- Open `native/visionos/PactVision.xcodeproj`, scheme **PactVision**, select Vision Pro Simulator or signed device destination. Xcode 27.3 was used; deployment target visionOS 2.0.
- `npm run build` generates the existing original bundle plus `public/spatial/`. Serve that folder on localhost or HTTPS. `/spatial/` is the separate WebXR entry. No hosting change is required to play locally. Native iOS/iPadOS target remains unchanged.
- Rebuild `native/webxr/pact.wasm` from source with the official [wasi-sdk](https://github.com/WebAssembly/wasi-sdk) 35.0: `WASI_SDK_PATH=/path/to/wasi-sdk native/webxr/build.sh`. The committed WASM is generated from this repository; font notices are maintained and copied into hosted output.
- `node --test native/webxr/test.mjs` runs native WASM engine, storage, audio and synthetic input/placement tests. Tests do not emulate an Apple user's eye tracking.

## Validation (MacBook Air, 2026-12-27)

Native compiled for arm64 visionOS simulator and signed arm64 device archive; simulator ran both Mixed and Full ImmersiveSpace, rendered real 3D color geometry, exited/re-entered via debug lifecycle smoke, and debug-only scripted selections entered combat (not hardware eye input). WebKit and Chromium headless engines rendered real flat WebGL at iPhone/iPad viewport sizes and accepted touch; a mocked standard XR space supplied two distinct eyes, first-contact/sign/combat with transient-pointer selection, exit/re-entry. These synthetic WebXR tests are not an actual Safari Vision Pro headset session. No physical Vision Pro was connected; eye-tracking accuracy/latency, headset performance, and user comfort remain to be measured. The default view naturally crops the near table at straight-ahead gaze; look down to see the full board.
