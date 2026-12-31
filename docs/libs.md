# iOS libraries built in CI

The app links two libraries built by `.github/workflows/build.yml` on GitHub Actions macOS runners. They are published as workflow artifacts (`sdl3-ios`, `wgpu-ios`), not committed to the repository.

| Library | Version | Commit | Built for |
| --- | --- | --- | --- |
| SDL3 | 3.2.14 (`release-3.2.14`) | `8d604353a53853fa56d1bdce0363535605ca868f` | iOS arm64 device and simulator |
| wgpu-native | v29.0.1.1 | `6aed50955d934ac36049ba8d002034841633ae02` | iOS arm64 device and simulator, Metal + WGSL |
| webgpu-headers (wgpu-native submodule) | pinned by wgpu-native | `673658bc2bd70ec39fc55ebe6bb0173cf6d0a603` | C headers for the interposers |

SDL3 is built with `scripts/build-sdl3-ios.sh` as a static library (`libSDL3.a`).
wgpu-native is built with `scripts/build-wgpu-ios.sh` with `--no-default-features --features metal,wgsl` as a static library (`libwgpu_native.a`).

The app build job downloads both artifacts and assembles them under `Deps/` for XcodeGen.

The same workflow runs the simulator unit tests in `Tests/`, builds the unsigned device app and publishes `Sombie-unsigned.ipa` as the `sombie-unsigned-ipa` artifact. [ios-app.md](ios-app.md) describes what the app does with the libraries.
