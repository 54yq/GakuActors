# GakuActors camera core

This camera implementation derives from the local GakuLocalify hosted tree at base commit
`cd5db7bda8009bdd52aed43309c7b827f681fbb3`, including local modifications. It
is distributed under GPL-3.0; see `LICENSE`. The remaining upstream sources are
currently retained to satisfy compile and link dependencies. They are not all
enabled at runtime: `GKMS_CAMERA_ONLY` selects a camera-only lifecycle, and
installs no translation detours or Localify panel.

The implementation is linked into `GakuActors.dll`; it does not export its own
Loader plugin entry. In `GKMS_CAMERA_ONLY` mode (`camera-core/src/host/HostedPlugin.cpp`),
it registers:

- `gakuactors.camera-core`: free-camera enable/disable, readiness, and shortcut-block stats.
- `gakuactors.camera-core-pose`: desired pose/FOV/mode sampling (`sampleDesiredState`) and
  live camera seeding (`seedFromCameraState`) for coordinated camera control.

### GakuLoader-API 0.1.0 Camera Authority Integration

When running under a host providing `GakuLoader-API 0.1.0` camera services, `HostedPlugin.cpp`
probes `gakuloader.camera` (`GakuCameraServiceV1`) and `gakuloader.camera-authority`
(`GakuCameraAuthorityServiceV1`) during `Activate` so the host's `CameraRuntime` gateway
installs before `RuntimeReady`. At `RuntimeReady`, if `gakuloader.camera` reports ready
(`isReady() != 0`) and `gakuloader.camera-authority` is present, it initializes via
`StartCameraAuthorityHosted()` (registering the `gakuactors.camera-follow` actor-entry
observer and keyboard `WndProc` hook without installing duplicate camera detours).

`GakuActors::FreeCamera` (`src/FreeCamera.hpp`) registers as a cooperative authority
provider (`providerId = "gakuactors"`), acquires an exclusive camera lease via
`acquireLease` (with `GAKU_CAMERA_ACQUIRE_REQUEST_HANDOFF` covering pose, lens, focus,
and Cinemachine suppression), seeds initial state from `gakuloader.camera` `readState`,
submits per-frame desired states via `submitState`, and supports cooperative yield/handoff
via `onReleaseRequested` / `confirmRelease`.

### Legacy Fallback

On older hosts without `gakuloader.camera` / `gakuloader.camera-authority`, `HostedPlugin.cpp`
falls back to publishing the existing `gakulocalify.camera-write` and
`gakulocalify.camera-render` shared providers for Motion compatibility. Its control service
refuses activation if required hooks or shortcut protection are unavailable. When another
Localify camera provider already exists at runtime startup, the embedded implementation
remains dormant instead of acquiring conflicting hooks. GakuActors prefers the compatible
existing `gakulocalify.free-camera-control` service when present.

In `GakuLoader v1.1.0+` Camera Authority mode, runtime startup, `gakuactors` provider
registration, cooperative handoff with `GakuMotion` (`acquireLease` /
`onReleaseRequested` / `releaseLease`), live camera pose/FOV seeding across
timeline seeks, and baseline restoration on release have been verified inside the
game (5-idol studio playback with `GakuLoader` unified camera gateway and
`GakuMotion`). Interactive keyboard/gamepad driving and mode switching while
Camera Authority is active, as well as the legacy fallback path on older hosts,
were not exercised in that run and remain subject to targeted verification.
