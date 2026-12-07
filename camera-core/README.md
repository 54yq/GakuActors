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
- `gakuactors.camera-input`: seeded input and shortcut isolation for a Cinemachine source.

### GakuLoader-API 0.1.0 Camera Authority Integration

The plugin probes `gakuloader.camera` and `gakuloader.camera-authority` during activation
so the loader can install its camera gateway. When Authority is advertised, the
hosted core starts the keyboard hook and actor follow observer for input.

GakuActors registers as `gakuactors` and requests a pose and lens lease on the selected
Cinemachine output with `GAKU_CAMERA_ACQUIRE_DEFAULT`. The first owner holds the camera
until release. The plugin installs its source only with an active lease. Photography
uses priority with one eligible brain and an override otherwise. Live and True End
use a brain override. Cinemachine applies the sampled input on that path. When the
plugin finds no supported Cinemachine output, it can use the host's pose submission
path under an Authority lease.

### Legacy Fallback

On hosts that return `GAKU_E_UNAVAILABLE` for `gakuloader.camera-authority`, `HostedPlugin.cpp`
falls back to publishing the existing `gakulocalify.camera-write` and
`gakulocalify.camera-render` shared providers for Motion compatibility. Its control service
refuses activation if required hooks or shortcut protection are unavailable. When another
Localify camera provider already exists at runtime startup, the embedded implementation
remains dormant instead of acquiring conflicting hooks. GakuActors prefers the compatible
existing `gakulocalify.free-camera-control` service for legacy control. On True End,
the hosted core provides input for the native source even when Authority is absent.

The upstream broker-driven path was verified in five-idol studio playback with
GakuMotion. The native source, interactive controls, and fallback paths need
targeted runtime verification.
