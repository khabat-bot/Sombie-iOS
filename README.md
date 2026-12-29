# Sombie-iOS

Run the free Sombie build on the iPhone.

Sombie is an always-online zombie survival game by Makapar Games. It runs on a custom C++ engine, SombieEngine, with a WebGPU renderer. It is free on Google Play (Android, arm64) and has a free demo on Steam for Windows, macOS and Linux.

This project brings the free Android build to the iPhone. It is separate from TMNF-Native.

## Status

Steps 1 and 2 of 6 are done, and the Step 3 analysis (bridge plan) is written. Nothing is built yet. This page is updated as the steps finish.

## Steps

### 1. Get the bits

- [x] Download the free Android APK (package `sombie.app`, arm64-v8a, about 306 MB, Android 7 or newer).
- [x] Unpack it and put the files in the repo notes.

The APK is free, so no purchase is needed.

### 2. Map the app

Goal: know what the game asks the system for.

- [x] List the native `.so` files and what they link against: libc (bionic), Vulkan or OpenGL ES, audio, storage, logging.
- [x] Check the size of the Java part and what it does: activity, input, billing, storage, Google Play services.
- [x] Log the imports the game calls.

Done when we have the list of Android calls and know if the graphics use Vulkan or GLES.

### 3. Build the bridge

The native code is arm64, the CPU the iPhone uses, so no interpreter is needed. The plan is a small loader plus small stand-ins (shims) for the Android calls the game makes, added one at a time. This is the same idea as the Win32 layer in TMNF-Native. The code also needs to be signed into the app or put in executable memory. StikDebug gives executable memory.

- [x] Step 3 analysis: the bridge plan in [docs/bridge-plan.md](docs/bridge-plan.md).
- [ ] A test app that loads the native library.
- [ ] Shims until the library starts and reaches its first frame.

### 4. Graphics

The devs say the engine renders with WebGPU. On Android that goes through Vulkan. Vulkan runs on Metal through MoltenVK, which works on iOS. If the game uses OpenGL ES, that needs its own shim. Step 2 answers this.

- [ ] Pick the graphics path from the Step 2 answer.
- [ ] Draw the first frame on the phone.

### 5. The app shell

Replace the Java part with a small iOS launcher.

- [ ] Loads the game code.
- [ ] Gives it a Metal view and touch input. The Android build already has touch controls.
- [ ] Sets up the right folders for saves and settings.

### 6. Run on the phone

- [ ] Build, read the log, add the missing pieces until the menu and the world show up.

## Backup route

If the Android code needs too much of Android, the Mac build is the other path. Its code is arm64 too, and iOS loads its code format more easily. It uses macOS window parts, and those would need replacing.

The Windows and Linux builds are 64-bit x86, so they would need a full PC emulator.

## Log

- 2026-12-29: repo created, plan written.
- 2026-12-29: Steps 1 and 2 done. Got `sombie.app` 1.0.0-alpha29 (versionCode 93) base + arm64 split from AndroidPot (APKPure returned 403). Unpacked. Findings in [docs/apk-map.md](docs/apk-map.md): native libs are `libmain.so`, `libwgpu_native.so`, `libSDL3.so`, `libc++_shared.so`; WebGPU through wgpu 29.0.3 over Vulkan (dlopen `libvulkan.so`), with GLES fallback; Java is 8.8 MB DEX but the app code is 35 classes (0.2%), the rest is AndroidX/Kotlin/Play libraries.
- 2026-12-29: Step 3 analysis done: [docs/bridge-plan.md](docs/bridge-plan.md). Seams: 107 SDL3 calls (102 served by an iOS SDL 3.2.14 build + 5 Android-only compat calls), 106 wgpu calls (104 public + 2 weak custom; official wgpu-native 29.0.1.1 iOS/Metal build, plus interposers for `wgpuCreateInstance` and `wgpuInstanceCreateSurface` because the game's backend tables only list Vulkan, DX12 and GLES), 4 direct NDK calls, audio via `dlopen` of `libaaudio.so`/`libOpenSLES.so`, 9 JNI methods on `SombieActivity`. Biggest risk: the sign-in gate (Google sign-in through Play Services; the Steam browser path needs a runtime check).
