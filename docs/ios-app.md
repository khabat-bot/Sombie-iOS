# The iOS app

The Sombie app is a small launcher that runs the free Android build of Sombie on an arm64 iPhone or iPad (iOS 16.4 and newer). It ships the launcher screen, the native loader and the Android stand-ins. The game itself comes from the free Sombie XAPK, which the user picks in the app.

Sombie is by Makapar Games. This project brings their free Android build to iOS and uses SDL3 from libsdl-org, wgpu-native from gfx-rs and the WebGPU headers from webgpu-headers.

## Importing the game files

The Import XAPK button opens the Files picker. The importer reads the XAPK zip directly, finds the base APK (`sombie.app`) and the arm64 split:

- `assets/...` from the base APK is extracted under `Application Support/Sombie/game` with the leading `assets/` removed.
- `lib/arm64-v8a/*.so` from the split is extracted under `Application Support/Sombie/lib`.
- `import.json` records the package version, and `game/manifest.installed.txt` is copied from `manifest.txt` so the game treats the extracted assets as already installed.

The files stay on the device. The IPA has no game files in it; the app extracts them from the XAPK the user chooses.

## Running the game

Start Sombie first checks that the app can map executable memory. On a device this needs StikDebug with the debugger attached; without it the app shows a message explaining what to turn on.

The loader then:

- loads `libc++_shared.so` from the imported arm64 split with the app's own ELF64 loader, resolves its symbols and runs its initializers;
- loads `libmain.so` the same way and calls its `SDL_main` on the main thread;
- resolves the game's undefined symbols from the stand-in tables in the app: the bionic libc shim, the SDL3 table, the wgpu-native table, the audio shim and the fake JNI environment.

## Android stand-ins

- **Bionic libc shim**: forwards file, process, thread, socket and time calls to Darwin, translates bionic struct layouts and flags, maps Android's `/data/data/sombie.app/files` paths into the imported game folder, and provides Android-only names such as `__errno`, `__sF`, `getauxval`, `gettid`, and zlib/math entries. Sockets translate `sockaddr`, options and error codes; networking uses the same servers as the Android build. A variadic bridge converts AAPCS64 `printf`/`scanf`/`syscall`/`open`/`fcntl`/`ioctl`/`SDL_Log` calls into Darwin's stack-based variadic layout, including the `va_list` functions used by libc++.
- **JNI**: a fake `JNIEnv` and `SombieActivity` object. Billing calls do nothing, `lastExitReason` is an empty string, `quitApp` exits, `restartAfterGpuLoss` is false and the Google sign-in bridge reports a failure. The demo path is used by setting `SOMBIE_SIGNIN_GATE=0` before the game starts, so the sign-in gate opens straight into the game.
- **SDL3**: the app links an iOS static build of SDL 3.2.14. Wrappers switch to the game folder after `SDL_Init`, give SDL's window a `CAMetalLayer` view, answer SDL's Android window query with an `ANativeWindow` stand-in, and translate Android file paths in `SDL_IOFromFile`. The game sees the window in screen pixels, as it did on Android, and the app converts mouse, touch, safe-area and text-input positions to match; the app also reports the frame rate chosen in the launcher through `SDL_GetCurrentDisplayMode`. Five Android-only SDL calls are answered by the compat table (JNI env and activity, internal storage path, Android SDK 33, permission request returns false).
- **wgpu**: the app links an iOS static build of wgpu-native 29.0.1.1 with the Metal and WGSL features. Small interposers add the Metal backend to the instance's backend mask and turn the game's Android-native-window surface request into a `CAMetalLayer` surface on the same view. Two optional pipeline-cache calls resolve to NULL as weak symbols.
- **Audio**: AAudio is implemented over AudioToolbox's AudioQueue output using Android's stream state values and 480-frame buffers, with the Playback audio session active and a silent callback thread fallback (also for input streams); OpenSL ES calls are stubs; the OpenSL interface symbols are present.

## Text input and the keyboard

The game asks for text input through SDL: its character name field, chat input and account fields call `SDL_StartTextInput` / `SDL_StartTextInputWithProperties`, set the input area and call `SDL_StopTextInput` when the field closes. The app wraps those calls, makes SDL's own UIKit text field visible and first responder in the SDL window so the iPhone keyboard opens and stays open, and lets SDL deliver typed text, backspace and return to the game. The fake JNI environment answers `GetStaticMethodID` as well as `GetMethodID` so the Android `setImeText` call is handled.

## Launcher settings

The launcher has two settings that apply the next time the game starts:

- **Graphics scale** sets the resolution of the game window and the 2D layer (interface and post effects). Lower values are faster and use less battery. The 3D world has its own 3D Resolution and Dynamic Resolution settings in the game's settings menu.
- **Frame rate** tells the game which display refresh rate to use. Sombie targets 60 fps for its own frame cap and Dynamic Resolution, so 60 fps (the default) gives steadier frame times and lower heat on the iPhone's 120 Hz screen. 120 fps lets the game run at the full screen rate when the scene has room.

## Logs

The launcher shows the tail of the logs and has a Log sheet with Share:

- `Documents/Sombie/sombie-loader.log` — loader, shim and SDL/wgpu wrapper messages.
- `Application Support/Sombie/game/sombie-debug.log` — the game's own log, written through its stdout/stderr redirection.

The loader also writes a `[perf]` line every 5 seconds with frame spacing, present time and texture wait time.

Set `SOMBIE_STDERR_LOGS=1` (for example in the Xcode scheme) to also write loader messages to stderr.

## Build

The Xcode project is generated with XcodeGen from `project.yml`. `scripts/build-sdl3-ios.sh` and `scripts/build-wgpu-ios.sh` build the two static libraries for device and simulator; `.github/workflows/build.yml` builds them on a macOS runner, runs the simulator unit tests in `Tests/`, builds the unsigned device app and publishes `Sombie-unsigned.ipa` as the `sombie-unsigned-ipa` workflow artifact. See [libs.md](libs.md) for the pinned library commits.

## JIT script on iOS 26 (LiveContainer and StikDebug)

On iOS 26 and newer, A15/M2 and newer devices (TXM) need a JIT script for executable memory. The app implements StikDebug's `universal.js` JIT26 protocol: it waits for the debugger, asks it for a prepared executable region for each library and the stub page through `JIT26PrepareRegion`, writes the image through a writable alias, and calls `JIT26Detach` after the libraries are mapped, before running their initializers.

Using LiveContainer:

1. Download `universal.js` from the StikDebug repository (`StikDebug/Scripts/universal.js`). The StikDebug app also keeps its scripts in `On My iPhone/iPad > StikDebug > scripts`.
2. In LiveContainer's global Settings > JIT, choose StikDebug (or StikDebug (Another LiveContainer) if StikDebug is installed inside LiveContainer).
3. Hold Sombie > Settings, turn on Launch with JIT, tap the JIT launch Script row and pick `universal.js`.
4. Keep LocalDevVPN connected and launch Sombie from LiveContainer.

If StikDebug is installed inside LiveContainer, convert it to a shared app and keep another LiveContainer instance free to run it. On iOS 18 and earlier, no script is needed; StikDebug attaching is enough.

## On the phone

1. Download `Sombie-unsigned.ipa` from the `sombie-unsigned-ipa` artifact of a successful `Build libraries and app` run.
2. Sideload it with a free Apple ID.
3. Turn StikDebug on for Sombie, with the debugger attached, so the app can map executable memory. On iOS 26+ with A15/M2 or newer (iPhone 15 and later), also select `universal.js` as the JIT launch Script in LiveContainer or StikDebug; see the section above. In LiveContainer, enable Fix File Picker in Sombie's settings if the import picker does not open.
4. Put the Sombie XAPK on the phone, tap Import XAPK and pick it.
5. Tap Start Sombie. Use the Log button to read the loader and game logs, and Share to send them.
