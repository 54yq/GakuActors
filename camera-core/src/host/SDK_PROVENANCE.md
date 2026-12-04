# Public host SDK provenance

The checked-in C-compatible SDK headers are declarations, not Loader
implementation. They retain the unmodified [MIT notice](GakuPlugin.LICENSE.txt),
copyright 2026 GakuLoader Contributors. Localify otherwise retains its
[GPLv3 license](../../LICENSE) and existing dependency notices.

The checked-in host SDK headers come from `GakuLoader-API` `0.1.0` (Developer
Preview, commit `b5c3efc`), corresponding to `GakuLoader v1.1.0+`. Hashes below
cover canonical Git blob bytes (LF), as enforced by `.gitattributes`:

| Header | SHA256 |
| --- | --- |
| `GakuPlugin.h` | `c54995edc17d0629b092b99cc3a0f5ec9654eaf3a1d7a39caa3fa5892b01d2c3` |
| `GakuPaths.h` | `a42a919c264e1bc61c9f980dc186421fcc429f215525d8d41eab9db34cebd839` |
| `GakuLanguage.h` | `81e0dbe0f72ed50b6424c97ed4b45b920392bd167d0cc8487bf8276a4a24c2d6` |
| `GakuLifecycle.h` | `38646aace2b0d9f69d759338d15cad8f61d73acfc735f5d4b0e1c4e92f11e862` |
| `GakuCamera.h` | `f82298dfcd49fc618d85e5eb2073a557498a5a9e303964c4e87645da8009ace3` |
| `GakuCameraAuthority.h` | `6c3fc661b245d7c95315ce476749658dcc411594298edc3bff856a859cb623a1` |

`GakuPlugin.h` retains ABI v1 layouts and signatures while adding host extension
services such as `gakuloader.actor-entry` and render-frame coordination.

`GakuPaths.h` is the separately versioned owner-scoped `gakuloader.paths` v1
service. It guides paths without intercepting arbitrary I/O or providing a
security sandbox.

`GakuLanguage.h` declares the optional `gakuloader.language` v1 service. Old
hosts without it preserve system-locale panel labels; game translation resource
selection is independent. Neither extension changes the frozen ABI v1 table.

`GakuLifecycle.h` declares the optional `gakuloader.lifecycle` v1 service,
exposing owner/host stopping state without entering the host callback gate so an
unfinished native parse can stop waiting when paired-host shutdown is requested.
Older hosts may omit the service; translation initialization remains supported,
with no early host cancellation signal.

`GakuCamera.h` (`gakuloader.camera` v1) and `GakuCameraAuthority.h`
(`gakuloader.camera-authority` v1) declare the host-managed camera readout and
cooperative lease/handoff contracts introduced for `GakuLoader v1.1.0+`. When a
host provides both services and reports ready, `HostedPlugin.cpp` runs in
Camera Authority mode without installing competing Unity camera hooks; on older
hosts without them, it falls back to publishing `gakulocalify.camera-write` and
`gakulocalify.camera-render`. None of these declarations change `GakuPlugin.h`
or its existing ABI v1 tables.

Hosted can explicitly use these vendored headers without an adjacent checkout.
See [camera-core/README.md](../../README.md). An explicit SDK directory
(`LOCALIFY_LOADER_SDK_DIR`) is compared against all six headers in
`camera-core/src/host/` (and matching headers in `include/`) by CMake. Only
`LOCALIFY_BUILD_MODE=Hosted` is supported in this trimmed tree, and a compatible
GakuLoader runtime is required at runtime.

`GakuLocalifyCameraWrite.h` and `GakuLocalifyCameraRender.h` remain Localify's
coexistence interfaces, implemented in this repository. No Loader, Motion or
VRify implementation is included. See [camera-core/README.md](../../README.md).
