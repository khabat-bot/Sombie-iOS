# Sombie APK map

Facts from the APK files, not guesses. Digits come from `readelf`, `strings`, androguard 4.1.4, and `unzip -l`.

## APK files used

| File | Bytes | SHA-256 |
|---|---:|---|
| Base APK `sombie.app-93.apk` | 308,646,909 | `5664dd6ff1e78d03b9a23df963a6ad17f9f940853e1be6839d9a6c0a1e658382` |
| ABI split `sombie.app-93-config.arm64_v8a.apk` | 30,265,986 | `bc94279dcafab01831d336e5d624ade5158fb3658780da2f035781d933e6f37d` |

- Package `sombie.app`, versionName `1.0.0-alpha29`, versionCode 93.
- minSdk 24 (Android 7.0), targetSdk 36, compileSdk 35.
- Signing certificate SHA-256 `a03cf6ce66f9565f0722e14b2e843d1465beed1fbdb1ca854df24cf4c08b25fa`, SHA-1 `0066a8e572a1ff3a55e664c79c58a8d6441693e5`.
  The SHA-1 matches the APKPure listing for this app (version alpha24). It is the same developer key.
- Source: AndroidPot CDN (direct links from `https://androidpot.net/apps/sombie.app/download/93`). The XAPK is split; the base APK has no `lib/`, the native code is in the `arm64_v8a` split.
- Other splits exist and are not needed to map the code: `config.{ar,de,en,es,fr,hi,in,ja,pt,ru,zh}.apk` (languages) and `config.xxhdpi.apk` (density), 339.6 MB total.
- APKPure download page returned HTTP 403 (blocked). APKPure app page was visible in search results.
- The APK files are not in this repo.

Base APK zip entries: 5,612 files, 392,743,221 bytes uncompressed. Main parts:

| Path | Bytes (uncompressed) | Notes |
|---|---:|---|
| `assets/assets/` | 286 MB | models, textures, maps, language files |
| `assets/sound/` | 50 MB | `.ogg` music and effects |
| `assets/textures/` | 32 MB | PNG textures |
| `assets/shaders/` | 496 KB | 86 WGSL shader files |
| `assets/manifest.txt` | 370,161 | asset list with MD5 |
| `classes.dex` | 8,836,900 | all Java/Kotlin code |
| `AndroidManifest.xml` | 15,388 | binary XML |
| `resources.arsc` | 122,048 | |

## Native libraries

All in `lib/arm64-v8a/` of the `arm64_v8a` split. AArch64 ELF, stripped, Android NDK build.

| Library | Bytes | NEEDED (`readelf -d`) | NDK / API note |
|---|---:|---|---|
| `libmain.so` | 19,949,344 | `libz.so`, `libandroid.so`, `liblog.so`, `libOpenSLES.so`, `libSDL3.so`, `libwgpu_native.so`, `libm.so`, `libc++_shared.so`, `libdl.so`, `libc.so` | SONAME `libmain.so`; clang 18.0.3, NDK r27c, API note 24 |
| `libwgpu_native.so` | 7,169,520 | `libandroid.so`, `libdl.so`, `libm.so`, `libc.so` | no SONAME; NDK r29, API note 21; Rust (`rustc 1.91.1`) |
| `libSDL3.so` | 1,780,448 | `libm.so`, `libOpenSLES.so`, `libdl.so`, `liblog.so`, `libandroid.so`, `libGLESv1_CM.so`, `libGLESv2.so`, `libc++_shared.so`, `libc.so` | SONAME `libSDL3.so`; SDL 3.2.14; NDK r27c, API note 24 |
| `libc++_shared.so` | 1,292,904 | `libc.so`, `libm.so`, `libdl.so` | SONAME `libc++_shared.so`; NDK r27-beta1, API note 21 |

Not present as libraries: `libvulkan.so`, `libEGL.so`, `libaaudio.so`, WebView, Steam, FMOD/Wwise, Sentry/Crashlytics, any ads SDK.
`libvulkan.so`, `libEGL.so`, `libGLESv2.so`, `libaaudio.so` are loaded at run time with `dlopen`.

### What each library calls

**`libmain.so`** (the game: SombieEngine, C++). 652 undefined symbols:
- 106 `wgpu*` functions from `libwgpu_native.so` (C API).
- 107 `SDL_*` functions from `libSDL3.so` (window, events, input, gamepad, haptic, clipboard, text input, storage paths, Android JNI helpers).
- Direct Android NDK calls: `ANativeWindow_acquire`, `ANativeWindow_release`, `ANativeWindow_setBuffersGeometry`, `__android_log_write`.
- OpenSL ES constants: `SL_IID_ENGINE`, `SL_IID_PLAY`, `SL_IID_RECORD`, `SL_IID_VOLUME`, `SL_IID_ANDROIDSIMPLEBUFFERQUEUE`.
- bionic libc/libm/libdl/libz/pthread/sockets/`dlopen`/`dlsym`/`getauxval`/`__system_property_get`/`__emutls_get_address`, fortified `__*_chk` calls, `libc++_shared` symbols.
- 7 JNI exports: `Java_net_makapar_sombie_SombieActivity_nativeOnDeepLink`, `..._nativeSetImeInset`, `..._BillingBridge_nativeOnPurchase`, `..._nativeOnStatus`, `..._nativeOnPrice`, `..._GoogleSignInBridge_nativeOnStatus`, `..._nativeOnToken`. It reaches the Java side with `SDL_GetAndroidJNIEnv` and `JNIEnv::CallVoidMethod/CallObjectMethod/CallBooleanMethod/CallStaticVoidMethod`. Method-name strings in `libmain.so`: `billingBuy`, `billingRestore`, `billingSetAccount`, `googleSignIn`, `askForReview`, `quitApp`, `restartAfterGpuLoss`, `setImeText`, `lastExitReason`.

**`libwgpu_native.so`**. 86 undefined symbols: bionic libc/libm/libdl, `ANativeWindow_setBuffersGeometry`, `dlopen`/`dlsym`. Exports 236 `wgpu*` C functions (`wgpuCreateInstance`, `wgpuAdapter*`, `wgpuDevice*`, `wgpuCommandEncoder*`, `wgpu*PassEncoder*`, `wgpu*Pipeline*`, `wgpuSurface*`, ...), the wgpu-native C header. Strings for `dlopen`: `libvulkan.so` (Vulkan backend), `libEGL.so` / `libEGL.so.1` (GLES backend, `wgpu_hal::gles::egl`), `libwayland-egl.so` (desktop only). Backends compiled in: `wgpu_hal::vulkan`, `wgpu_hal::gles`.

**`libSDL3.so`**. 275 undefined symbols. Android NDK imports:
- `AAssetManager_fromJava`, `AAssetManager_open`, `AAsset_close`, `AAsset_getLength64`, `AAsset_read`, `AAsset_seek64`
- `AConfiguration_new`, `AConfiguration_fromAssetManager`, `AConfiguration_getCountry`, `AConfiguration_getLanguage`, `AConfiguration_delete`
- `ALooper_pollOnce`, `ALooper_prepare`, `ALooper_wake`
- `ANativeWindow_fromSurface`, `ANativeWindow_getFormat`, `ANativeWindow_getHeight`, `ANativeWindow_getWidth`, `ANativeWindow_release`, `ANativeWindow_setBuffersGeometry`
- `ASensorManager_getInstance`, `ASensorManager_getSensorList`, `ASensorManager_createEventQueue`, `ASensorManager_destroyEventQueue`, `ASensorEventQueue_enableSensor`, `ASensorEventQueue_disableSensor`, `ASensorEventQueue_setEventRate`, `ASensorEventQueue_getEvents`, `ASensor_getName`, `ASensor_getType`, `ASensor_getMinDelay`
- `__android_log_print`, `__android_log_write`
- 57 direct GLES/EGL symbol imports (linked to `libGLESv1_CM.so`, `libGLESv2.so`), OpenSL ES imports.
- `dlopen` targets in strings: `libvulkan.so`, `libvulkan.so.1`, `libEGL.so`, `libGLESv2.so`, `libGLESv1_CM.so`, `libGLES_CM.so`, `libOpenSLES.so`, `libaaudio.so`, `libcamera2ndk.so`, `libmediandk.so`.
- JNI: one export `JNI_OnLoad`; Java callbacks to `org/libsdl/app/SDLActivity` (`nativeSetupJNI`, `sendMessage`, `pollInputDevices`, `onNativeSurfaceChanged`, `onNativeSurfaceDestroyed`, `getContext`, `getAssets`, `openURL`, `clipboard`, `showTextInput`, `requestPermission`, ...), Java classes `android/content/Intent`, `android/view/Surface`, `android/os/Environment`, `android/content/res/AssetManager`, `android/content/Context`, `android/content/BroadcastReceiver`.

## Graphics API

**The game uses WebGPU, through Vulkan on Android.** Facts:

- The engine calls the wgpu C API directly (`libmain.so` imports 106 `wgpu*` functions; `libwgpu_native.so` exports them).
- Shaders are WebGPU shaders in WGSL: 86 `.wgsl` files in `assets/shaders/`, e.g. `scene3d.wgsl` (41,496 bytes), `fsr31_upscaler.wgsl` (24,702), `cube.wgsl`, `water_surface.wgsl`, `sky3d.wgsl`. They are compiled at run time.
- Vulkan is not in `NEEDED`. `libwgpu_native.so` `dlopen`s `libvulkan.so` (Vulkan backend, Vulkan API version string `ash-0.38.0+1.3.281`).
- `libmain.so` prefers Vulkan and has a GLES fallback. String in `libmain.so`: "Vulkan did not start, so the game is running on OpenGL ES. Close the game completely and open it again to retry Vulkan." Also `SOMBIE_TRUST_VULKAN` (run-time switch string).
- Manifest: `<uses-feature android:glEsVersion="0x00030000" android:required="true"/>` and `android.hardware.vulkan.version` `required="false"`.
- SDL3 also carries SDL GPU code for Vulkan, GLES, OpenGL, Metal, D3D12, but `libmain.so` does not use SDL GPU; it only uses SDL for window, input, storage, JNI.

**WebGPU implementation: wgpu (wgpu-native C API), not Dawn.** Strings in `libwgpu_native.so`: `wgpu-core-29.0.3`, `wgpu-hal-29.0.3`, `wgpu-types-29.0.3`, `naga-29.0.3` (shader translator, backends `glsl`, `spv`, `msl`), `rustc 1.91.1`. A "Dawn" string in `libmain.so` is not a linked library.

Note: this `libwgpu_native.so` is an Android build. Vulkan and GLES are compiled in; wgpu's Metal backend is not in the binary. For iOS: use MoltenVK under the Vulkan backend, or rebuild wgpu-native for aarch64-apple-ios with the Metal backend.

## Java / DEX side

`classes.dex`: 8,836,900 bytes. 8,087 classes, 49,853 methods, about 2.34 MB of bytecode. One DEX file. The APK is R8-minified.

| Group | Classes | Methods | Bytecode bytes | Share of bytecode |
|---|---:|---:|---:|---:|
| androidx / support | 2,475 | 18,365 | 888,164 | 38.0% |
| kotlin / kotlinx.coroutines | 1,921 | 14,616 | 725,970 | 31.1% |
| Google Play services / androidx.credentials / Firebase datatransport / Play Core | 3,352 | 15,289 | 641,470 | 27.4% |
| Play Billing (`com.android.billingclient`, 8.0.0) | 197 | 791 | 44,504 | 1.9% |
| `org.libsdl.app` (SDLActivity) | 48 | 419 | 24,162 | 1.0% |
| `com.pairip` (Play license check wrapper, PairIP) | 49 | 209 | 7,456 | 0.3% |
| `net.makapar.sombie` (app code) | 35 | 153 | 5,592 | 0.2% |
| other | 10 | 11 | 202 | 0.0% |

**Game logic in Java: none.** All gameplay, rendering, audio, network, and the game UI are in `libmain.so` (C++). App Java code is 35 classes (5,592 bytes of bytecode, 0.2%), and 14 of them are compiler-generated lambda classes.

What the app Java code does:
- `net.makapar.sombie.SombieActivity` (26 methods): the main activity. Extends SDLActivity. `onCreate`, `onNewIntent` (deep links `sombie://`), `onResume`, `onStart`, `onWindowFocusChanged`, `enterImmersiveMode`, `setOrientationBis`, `installImeInsetListener`, `setImeText`, `getLibraries` (loads native libs), `quitApp`, `restartAfterGpuLoss`, `lastExitReason`, `prepareTestScenario`, native callbacks `nativeOnDeepLink`, `nativeSetImeInset`, and bridge entry points `billingBuy`, `billingRestore`, `billingSetAccount`, `googleSignIn`, `askForReview`, `deliverDeepLink`.
- `BillingBridge` (47 methods): Google Play Billing 8.0.0. Connect, query products, buy, restore, query purchases, handle purchase updates, reconnect; calls `nativeOnStatus`, `nativeOnPrice`, `nativeOnPurchase` in `libmain.so`.
- `GoogleSignInBridge` (9 methods): Google sign-in token via Play Services / androidx.credentials; calls `nativeOnStatus`, `nativeOnToken`.
- `ReviewBridge`: in-app review request (`maybeAsk`). Play Core dialog activity is registered.
- `RestartActivity`: small helper in the `:restart` process to restart the app.
- `getLibraries` loads `main` (plus SDL/wgpu as dependencies in `lib/arm64-v8a/`).
- `org.libsdl.app.SDLActivity` (48 classes): SDL3 Android glue (window, input, audio, clipboard, JNI). About 1% of bytecode.
- App class is `com.pairip.application.Application` (PairIP wrapper). Manifest has `com.pairip.licensecheck.LicenseActivity` and `com.android.vending.CHECK_LICENSE`.
- Native methods declared in DEX (7) match the 7 `Java_...` exports in `libmain.so`.

## Manifest: permissions, features, services

Permissions:
- `android.permission.INTERNET`
- `android.permission.ACCESS_NETWORK_STATE`
- `com.android.vending.BILLING`
- `com.android.vending.CHECK_LICENSE`
- `android.permission.VIBRATE`
- `android.permission.RECORD_AUDIO`
- `android.permission.USE_BIOMETRIC`
- `android.permission.USE_FINGERPRINT`
- `sombie.app.DYNAMIC_RECEIVER_NOT_EXPORTED_PERMISSION` (own permission, from androidx.core)

Features: `android.hardware.microphone` (optional), `glEsVersion` 3.0 (required), `android.hardware.vulkan.version` (optional), `android.hardware.screen.landscape` (optional).

Application: label Sombie, `allowBackup=true`, `hardwareAccelerated=true`, `extractNativeLibs=false`, `appCategory=0`, `memtagMode=1`. Native libs load from the split APK, not from disk.

Activity `net.makapar.sombie.SombieActivity`: launcher (MAIN/LAUNCHER), exported, landscape (`screenOrientation=0`), `launchMode=singleTask`, `preferMinimalPostProcessing=true`, handles `VIEW` for `sombie://` and `com.google.intent.action.TEST_LOOP`.
Others: `RestartActivity` (`:restart` process), `ProxyBillingActivity`/`ProxyBillingActivityV2` (billing 8.0.0), `SignInHubActivity`, `GoogleApiActivity`, `androidx.credentials.playservices.HiddenActivity`, `IdentityCredentialApiHiddenActivity`, `PlayCoreDialogWrapperActivity`, `com.pairip.licensecheck.LicenseActivity`.

Services: `androidx.credentials.playservices.CredentialProviderMetadataHolder`, `com.google.android.gms.auth.api.signin.RevocationBoundService`, `com.google.android.datatransport.runtime.backends.TransportBackendDiscovery`, `com.google.android.datatransport.runtime.scheduling.jobscheduling.JobInfoSchedulerService`.
Receivers: `com.google.android.datatransport.runtime.scheduling.jobscheduling.AlarmManagerSchedulerBroadcastReceiver`, `androidx.profileinstaller.ProfileInstallReceiver`.
Provider: `androidx.startup.InitializationProvider` (ProfileInstaller).
Queries: billing service intents (`com.android.vending.billing.InAppBillingService.BIND`).

## Other libraries in the binaries

`libmain.so` has these libraries compiled in (seen from exported symbols and strings):
- miniaudio (`ma_*`, 1,085 exports); audio backend chosen with `dlopen("libOpenSLES.so")` / `dlopen("libaaudio.so")`, 39 AAudio and 27 OpenSL strings.
- Opus (`opus_*`, `silk_*`, `celt_*`, 64 + 123 + 15 exports), stb_vorbis.
- ENet (`enet_*`, 70 exports): UDP transport for the game.
- IXWebSocket (`ix::WebSocket`, `IXWebSocket`, `SocketTLSOptions`): WebSocket / socket.io client. Server strings: `ws://makapar.net:3009`, `ams.makapar.net:3009`, `ash.makapar.net:3009`, `sg.makapar.net:3009`, `/socket.io/?EIO=4&transport=websocket`. No OpenSSL/mbedTLS/wolfSSL symbols found in `libmain.so`; TLS path not identified.
- meshoptimizer (`meshopt_*`, 20 exports).
- Jolt Physics (`JPH_*`, 11 exports).
- Dear ImGui with SDL3 backend (`ImGui_ImplSDL3_*`).
- zlib through `libz.so` (NEEDED).
- stb_truetype (`stbtt_*`, 64), stb_image (`stbi_*`, 47), `stb_*` 33, zlib inflate/deflate through `libz.so`.
- App source paths from assert strings: `/home/markus/dev/markus/zomdeadz/sombie-native/src/{app_init,game,renderer,ui}`. The NDK build dir is `sombie-native/android/app/.cxx/RelWithDebInfo/361do591/arm64-v8a`. Dependencies come from CMake `_deps`: sdl3, opus, imgui (and others).
- Many `SOMBIE_*` environment-variable strings (debug and tuning switches, e.g. `SOMBIE_ACCEPT_EULA`, `SOMBIE_AUTODRIVE`, `SOMBIE_3D_RES`, `SOMBIE_TRUST_VULKAN`).

Not found: Steam libraries, FMOD, Wwise, Crashlytics/Sentry native libraries, ads SDKs, Google Play Games native SDK, WebView.

## What an iOS host must supply to start

Android NDK / API surface called by the code:
1. bionic libc + libm + libdl + libz + `libc++_shared` ABI, pthreads, sockets, `getauxval`, `__system_property_get`, `__emutls_get_address`, fortified `__memcpy_chk`/`__strlen_chk`/etc. On iOS the symbols are Darwin names, so a shim/rebind layer is needed (same as the Win32 layer idea). `libc++_shared.so` is shipped and can be used, or symbols can bind to the system C++ runtime.
2. `ANativeWindow` (4 functions): `acquire`, `release`, `setBuffersGeometry`. `libmain.so` gets the window through SDL properties (`SDL.window.android.window`) and keeps a `WGPUSurfaceImpl -> ANativeWindow` map. On iOS: a Metal layer-backed `ANativeWindow` stand-in.
3. `__android_log_write` (and SDL's `__android_log_print`).
4. OpenSL ES constants (`SL_IID_*`) and `libOpenSLES.so`/`libaaudio.so` via `dlopen` (miniaudio and SDL audio). On iOS: replace with CoreAudio/AVAudioEngine, or let miniaudio use its CoreAudio backend (it is in the same code base but was compiled for Android; not present in this binary's backends).
5. `libvulkan.so` via `dlopen` from `libwgpu_native.so` -> MoltenVK on iOS, or rebuild wgpu-native with Metal backend. Surface creation uses Android native window (`VK_KHR_android_surface` is in the binary), so iOS needs `VK_EXT_metal_surface` plus a Metal view.
6. GLES fallback path (`libEGL.so`, `libGLESv2.so` via `dlopen`/NEEDED). Not needed if Vulkan/Metal works.
7. JNI side. `libSDL3.so` and `libmain.so` are built around Java callbacks:
   - SDL3: `JNI_OnLoad` and calls into `org.libsdl.app.SDLActivity` (window surface, events, input, text input, clipboard, permissions, storage paths, audio).
   - Game: `SDL_GetAndroidActivity`, `SDL_GetAndroidJNIEnv`, `SDL_GetAndroidInternalStoragePath`, `SDL_GetAndroidSDKVersion`, `SDL_RequestAndroidPermission`, and JNI calls to `SombieActivity`, `BillingBridge`, `GoogleSignInBridge`, `ReviewBridge`.
   - `net.makapar.sombie` class names do not appear in `libmain.so` strings; only method names (`billingBuy`, `googleSignIn`, ...) and 7 `Java_*` exports. The class objects/method IDs must come from the Java activity side, or via `RegisterNatives`/reflection from the launcher.
   An iOS host must supply the native window, input events, storage paths, and no-op or stubbed bridges for billing, Google sign-in, deep links, review, and IME insets. SDL3 would need to be rebuilt for iOS (SDL3 supports iOS) or replaced with a small SDL3 shim for the 107 `SDL_*` calls `libmain.so` makes.
8. `libc++_shared.so` calls `_Zn`, `_Zd`, etc. with the `std::__ndk1` namespace (`__ndk1` inline namespace). The shim layer must keep those symbols resolvable (the shipped `libc++_shared.so` does that).

Not needed from Android: Google Play services, Play Billing, PairIP license check, WebView, camera, sensors (SDL sensors compiled in but the game uses touch/keyboard/mouse/gamepad only; strings for sensor use exist in SDL3).

## Big unknowns to check in Step 3

- Does `libmain.so` start without the Java activity's native methods and bridges (does it block on billing/sign-in/license before the menu)? PairIP protects only the DEX, not the native code; native `.so` files are plain ELF with no PairIP markers seen.
- The JNI `FindClass`/`GetMethodID` targets of `libmain.so` (class names for `billingBuy` etc. are not in strings).
- TLS path for the always-online connection. Servers seen are `ws://...:3009` (not `wss://`); IXWebSocket has TLS options in the code, but no TLS library was found in `libmain.so`. Confirm whether login/account HTTP calls (`/auth/google/id-token`, `/auth/session`) go over HTTPS and where TLS comes from (maybe a bundled TLS the symbol scan missed, or plain HTTP).
- Which Vulkan surface path the engine uses on Android (the `VK_KHR_android_surface` usage and the `WGPUSurfaceImpl -> ANativeWindow` map) and whether a MoltenVK build with Metal surface is enough.
- Whether saving works without the Android `files`/internal-storage paths (`SDL_GetAndroidInternalStoragePath`, `sombie.app/files`).
