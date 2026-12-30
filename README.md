# Sombie-iOS

Run the free Sombie build on the iPhone.

Sombie is an always-online zombie survival game by Makapar Games. It runs on a custom C++ engine, SombieEngine, with a WebGPU renderer. It is free on Google Play (Android, arm64) and has a free demo on Steam for Windows, macOS and Linux.

This project brings the free Android build to the iPhone. It is separate from TMNF-Native.

## Status

Steps 1 to 6 are done on an iPhone. The app imports the XAPK, loads the game's native libraries, gives the game the Android calls it needs, a Metal view and iPhone text input, and runs Sombie from the menu into a character and the world. The GitHub Actions workflow builds the iOS libraries and the unsigned app, runs the simulator tests and publishes `Sombie-unsigned.ipa`.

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
- [x] A test app that loads the native library.
- [x] Shims until the library starts and reaches its first frame. The loader, shims and launcher are described in [docs/ios-app.md](docs/ios-app.md).

### 4. Graphics

The devs say the engine renders with WebGPU. On Android that goes through Vulkan. On iOS the app links wgpu-native built with Metal and turns the game's Android window surface into a Metal layer on the SDL window.

- [x] Pick the graphics path from the Step 2 answer.
- [x] Draw the first frame on the phone.

### 5. The app shell

Replace the Java part with a small iOS launcher.

- [x] Loads the game code.
- [x] Gives it a Metal view and touch input. The Android build already has touch controls.
- [x] Sets up the right folders for saves and settings.

### 6. Run on the phone

Download `Sombie-unsigned.ipa` from the `sombie-unsigned-ipa` artifact of the `Build libraries and app` workflow run, sideload it with a free Apple ID (LiveContainer works too), turn StikDebug on for Sombie, import the Sombie XAPK in the app and tap Start Sombie. On iOS 26 with an A15/M2 or newer device (iPhone 15 and later), also select `universal.js` as the JIT launch Script in LiveContainer or StikDebug. The steps are in [docs/ios-app.md](docs/ios-app.md).

- [x] Build, read the log, add the missing pieces until the menu and the world show up.

## Credits

Sombie is by Makapar Games. This project uses SDL3 from [libsdl-org/SDL](https://github.com/libsdl-org/SDL), wgpu-native from [gfx-rs/wgpu-native](https://github.com/gfx-rs/wgpu-native) and headers from [webgpu-headers](https://github.com/webgpu-native/webgpu-headers). The Android build's own `libc++_shared.so` from the XAPK is loaded by the app. The iOS 26 JIT script protocol follows StikDebug and StikJIT (`universal.js`). The AAPCS64-to-Darwin varargs bridge follows the approach documented by Klepton (shinyquagsire23).

## Backup route

If the Android code needs too much of Android, the Mac build is the other path. Its code is arm64 too, and iOS loads its code format more easily. It uses macOS window parts, and those would need replacing.

The Windows and Linux builds are 64-bit x86, so they would need a full PC emulator.

## Log

- 2026-12-29: repo created, plan written.
- 2026-12-29: Steps 1 and 2 done. Got `sombie.app` 1.0.0-alpha29 (versionCode 93) base + arm64 split from AndroidPot (APKPure returned 403). Unpacked. Findings in [docs/apk-map.md](docs/apk-map.md): native libs are `libmain.so`, `libwgpu_native.so`, `libSDL3.so`, `libc++_shared.so`; WebGPU through wgpu 29.0.3 over Vulkan (dlopen `libvulkan.so`), with GLES fallback; Java is 8.8 MB DEX but the app code is 35 classes (0.2%), the rest is AndroidX/Kotlin/Play libraries.
- 2026-12-29: Step 3 analysis done: [docs/bridge-plan.md](docs/bridge-plan.md). Seams: 107 SDL3 calls (102 served by an iOS SDL 3.2.14 build + 5 Android-only compat calls), 106 wgpu calls (104 public + 2 weak custom; official wgpu-native 29.0.1.1 iOS/Metal build, plus interposers for `wgpuCreateInstance` and `wgpuInstanceCreateSurface` because the game's backend tables only list Vulkan, DX12 and GLES), 4 direct NDK calls, audio via `dlopen` of `libaaudio.so`/`libOpenSLES.so`, 9 JNI methods on `SombieActivity`. Biggest risk: the sign-in gate (Google sign-in through Play Services; the Steam browser path needs a runtime check).
- 2026-12-29: Added the AAPCS64-to-Darwin variadic bridge for bionic printf/scanf/syscall/file calls and SDL_Log, and a TPIDR_EL0 stack-guard patch for the game libraries.
- 2026-12-29: Added iOS 26 TXM JIT script support: the loader waits for StikDebug, gets prepared executable regions with `JIT26PrepareRegion`, writes the images through writable aliases and calls `JIT26Detach` before running initializers, so it works with `universal.js` in LiveContainer and StikDebug. The workflow caches the built SDL3 and wgpu-native libraries between runs.
- 2026-12-29: Steps 3 to 5 built: the app imports the XAPK itself, loads `libc++_shared.so` and `libmain.so` with its ELF64 loader, serves the Android calls with the bionic shim, fake JNI, SDL3 and wgpu-native tables and the AAudio-over-AudioToolbox shim, and attaches a Metal layer to the SDL window. Billing is stubbed and `SOMBIE_SIGNIN_GATE=0` opens the demo path. The workflow builds SDL3 3.2.14 and wgpu-native 29.0.1.1 in [docs/libs.md](docs/libs.md), runs the simulator tests and publishes `Sombie-unsigned.ipa`. The same loader and shims ran the real `libmain.so` to boot confirmation in a desktop harness. What the app does is in [docs/ios-app.md](docs/ios-app.md).
- 2026-12-30: Fixed the bionic `addrinfo` layout and socket flags so the game reaches its servers; the menu, account linking, character creation and the world work on the phone. Added iPhone text input: the loader wraps the SDL text input calls, makes SDL's UIKit text field visible and first responder so the keyboard opens and stays open, and the fake JNI answers `GetStaticMethodID` for `setImeText`.
- 2026-12-30: The game now runs from a run loop callback and keeps SDL's window in screen-pixel coordinates, so the keyboard stays up and rotation no longer drops touches. Rendering uses the screen's pixel resolution with a Graphics scale option (Fast, Balanced, High) in the launcher, and the game's frame rate is chosen in the launcher too (60 fps by default, matching the game's target, or 120 fps). Fixed AAudio stream states and AudioQueue buffering so sound plays cleanly, reported the device RAM in the game's debug panel, and sped up the bionic pthread shims. The loader logs frame timings every 5 seconds.
