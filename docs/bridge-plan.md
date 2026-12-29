# Bridge plan: Step 3

2026-12-29. Input: `sombie.app` 1.0.0-alpha29 (versionCode 93), arm64 split: `libmain.so` (the game), `libwgpu_native.so`, `libSDL3.so`. Step 1/2 facts: [apk-map.md](apk-map.md).

Analysis only; nothing is built yet. Data: `readelf --dyn-syms` and Capstone disassembly, compared with the official wgpu-native v29.0.1.1 release (`wgpu-ios-aarch64-release.zip`, Android build, headers) and SDL 3.2.14 docs. Target: free Apple ID (7-day re-sign) + StikDebug for executable memory; the game stays arm64 and native, only the mapped ELF image needs executable memory.

Counts: [apk-map.md](apk-map.md) lists 652/86/275 undefined symbols and 236 wgpu exports from the first, looser pass. Exact here: 651, 85, 274 symbols; 230 wgpu exports in the shipped `libwgpu_native.so`.

Shape: iOS app linking iOS SDL3 and wgpu-native; shim library (bionic libc/libm/libdl/libz/liblog/libandroid, `libOpenSLES`/`libaaudio`, fake `JNIEnv`); ELF loader maps `libmain.so` + `libc++_shared.so`, runs init arrays, calls `SDL_main`. No Java VM, no DEX. Assets 286 MB; app about 330 MB.

## 1. Undefined symbols grouped by provider

Unique names with `Ndx = UND`; full lists in [bridge-plan-symbols.md](bridge-plan-symbols.md).

### 1.1 `libmain.so` (651)

| Provider | Count | Verdict | Notes |
| --- | --- | --- | --- |
| `libc++_shared.so` | 208 | replaced by our own shim | load the APK's `libc++_shared.so` in the same loader for the exact `__ndk1` ABI; fallback: libc++ built for iOS with `_LIBCPP_ABI_NAMESPACE=__ndk1` |
| `libc.so` (bionic) | 176 | replaced by our own shim | most forward to Darwin; bionic-only names, layouts, flags need adapters; largest shim |
| `libSDL3.so` | 107 | covered by an iOS equivalent | iOS SDL 3.2.14 serves 102; 5 Android-only calls need compat (4) |
| `libwgpu_native.so` | 106 | covered by an iOS equivalent | iOS 29.0.1.1 build serves 104; 2 weak custom calls resolve NULL and are skipped; 2 interposers (3) |
| `libm.so` | 39 | covered by an iOS equivalent | all in Darwin libSystem (`sincos`, `sincosf`, `nextafter`, `remainder`, ...) |
| `libz.so` | 7 | covered by an iOS equivalent | zlib is in the iOS SDK (`-lz`); shim forwards `deflate*`/`inflate*` |
| `libdl.so` | 4 | replaced by our own shim | `dlopen`/`dlsym` route to our table (intercepts `libvulkan.so`, `libOpenSLES.so`, `libaaudio.so`); `dl_iterate_phdr`, `dladdr` forward |
| `libandroid.so` | 3 | replaced by our own shim | `ANativeWindow_acquire/release/setBuffersGeometry` on our window object (2) |
| `liblog.so` | 1 | replaced by our own shim | `__android_log_write` -> `os_log`/`stderr` |

Count check: 208+176+107+106+39+7+4+3+1 = 651. Bionic shim hard parts: bionic-only names (`__sF`, `__errno`, `getauxval`, `gettid`, `prctl`, `syscall`, ...), struct layouts (`pthread_mutex_t` 40 vs Darwin 64; `stat`; `dirent`; `sigset_t` 128 vs 4; `FILE`/`__sF`), `open`/`fcntl` flags, `errno` codes, sandbox-blocked `fork`/`execvp`/`popen`/`system`. OpenSL ES: 5 `SL_IID_*` names in dynsym have no relocation; all use is via `dlopen` (2.2).

### 1.2 `libwgpu_native.so` (85, Android build)

`libc` 46 and `libdl` 5 (`dlopen("libvulkan.so")`, `"libEGL.so"`) and `libandroid` 1 (`ANativeWindow_setBuffersGeometry`): shim, not used on iOS. `libm` 33: iOS equivalent.

### 1.3 `libSDL3.so` (274, Android build)

Not used on iOS. `libc` 138, `libandroid` 31 (AAsset 6, AConfiguration 5, ALooper 3, ANativeWindow 6, ASensor 11), `libc++_shared` 7, `libOpenSLES` 6, `libdl` 5, `liblog` 2: shim, not used on iOS. `libGLESv2` 57 (`gl*`, GLES2 level): iOS equivalent (OpenGL ES). `libm` 28: iOS equivalent.

## 2. The Android surface we must provide ourselves

### 2.1 Direct imports of `libmain.so`

| Function | Provider | Calls | Purpose on Android | iOS supply |
| --- | --- | --- | --- | --- |
| `ANativeWindow_acquire` | `libandroid.so` | 1 | add a window reference | our window object (retain `CAMetalLayer` view) |
| `ANativeWindow_setBuffersGeometry` | `libandroid.so` | 1 | set buffer size and format | set `CAMetalLayer.drawableSize` (size only) |
| `ANativeWindow_release` | `libandroid.so` | 1 | drop a window reference | our window object (release) |
| `__android_log_write` | `liblog.so` | 1 | log line | `os_log`/`NSLog`/`stderr` |
| `SL_IID_*` (5 names) | `libOpenSLES.so` | 0 | OpenSL ES interface IDs | not used (no relocation) |

Window handle: at `0x93f268`-`0x93f278` the game calls `SDL_GetWindowProperties` then `SDL_GetPointerProperty(..., "SDL.window.android.window", NULL)` for an `ANativeWindow*`; our SDL wrapper returns our window object. Metal supplies the window: a `UIView` with a `CAMetalLayer` is our "native window"; `wgpuInstanceCreateSurface` turns it into a `WGPUSurfaceSourceMetalLayer` (3.4). Audio maps to AVFoundation (2.2); the rest to SDL3 iOS.

### 2.2 Audio via `dlopen` (miniaudio inside `libmain.so`)

`libmain.so` `dlopen`s only `libOpenSLES.so` and `libaaudio.so`; miniaudio tries AAudio first (Android 8+), then OpenSL ES.

AAudio names in strings (30 strings: name `AAudio` + 29 functions): `AAudio_createStreamBuilder`, `AAudioStreamBuilder_delete`, `AAudioStreamBuilder_openStream`; setters `AAudioStreamBuilder_setAllowedCapturePolicy`, `setBufferCapacityInFrames`, `setChannelCount`, `setContentType`, `setDataCallback`, `setDeviceId`, `setDirection`, `setErrorCallback`, `setFormat`, `setFramesPerDataCallback`, `setInputPreset`, `setPerformanceMode`, `setSampleRate`, `setSharingMode`, `setUsage`; stream `AAudioStream_close`, `getBufferCapacityInFrames`, `getChannelCount`, `getFormat`, `getFramesPerBurst`, `getFramesPerDataCallback`, `getSampleRate`, `getState`, `requestStart`, `requestStop`, `waitForStateChange`.

OpenSL ES names (8): `slCreateEngine`, `SL_IID_ENGINE`, `SL_IID_PLAY`, `SL_IID_RECORD`, `SL_IID_OUTPUTMIX`, `SL_IID_ANDROIDCONFIGURATION`, `SL_IID_ANDROIDSIMPLEBUFFERQUEUE`, `SL_IID_AUDIOIODEVICECAPABILITIES`.

No `SDL_*` audio calls exist, so all audio goes through miniaudio and these two APIs. Verdict: replaced by our own shim: `dlopen` returns fake handles, `dlsym` returns our functions over AVFoundation (`AVAudioSession` for category/permission/route; `AVAudioEngine` with `AVAudioSourceNode` for playback, `AVAudioSinkNode`/input tap for capture; the data callback runs in the render block).

## 3. wgpu seam

### 3.1 What `libmain.so` calls

106 `wgpu*` imports, one call site each. 104 are public functions in the wgpu-native v29.0.1.1 headers (`webgpu.h`, `wgpu.h`). 2 are custom, not in the headers: `wgpuDeviceGetPipelineCacheData`, `wgpuDeviceSetPipelineCacheData`; the shipped `libwgpu_native.so` exports 230 `wgpu*` = 228 public + these 2. In `libmain.so` both are **WEAK** undefined symbols (the only weak undefined symbols in the file): the code checks the GOT entry for NULL (`0x97d458`, `0x97d464`) and calls only if non-NULL and `wgpuDeviceHasFeature(device, 0x0003002B)` (`WGPUNativeFeature_PipelineCache`); it reads/writes `pipeline_cache.bin`. With the iOS build both are NULL: the game skips pipeline-cache load/save; performance only, no stub needed. Entry: `SDL_main`.

### 3.2 Version and iOS build

Shipped Android build: `dlopen("libvulkan.so")`, `dlsym("vkGetInstanceProcAddr")`, GLES fallback `libEGL.so`; backends `wgpu_hal::vulkan`, `wgpu_hal::gles`, no Metal code. The game expects wgpu-native v29.0.1.1 (wgpu-core 29.0.3; version string in `libwgpu_native.so` is 29.0.3). Verified on the official asset `wgpu-ios-aarch64-release.zip` from `gfx-rs/wgpu-native` tag `v29.0.1.1` (13,593,993 bytes): `include/webgpu/webgpu.h`, `wgpu.h`, `lib/libwgpu_native.a`, `lib/libwgpu_native.dylib` (arm64 Mach-O). The dylib exports 228 `wgpu*` functions, has the `wgpu_hal::metal` backend only (no vulkan/gles strings, no `libvulkan.so`), and has all 104 public imports of `libmain.so`; the 2 missing are the weak PipelineCache pair. The official Android build has the same 228 public functions. So wgpu 29.0.1.1 for iOS with Metal serves every call the game makes, if the backend and surface handles are adapted (3.3/3.4).

### 3.3 Can the game move to Metal by config? No.

Two static backend attempt tables in `libmain.so`, 24-byte entries {label, id, backend bit}: `0x12b99b8` = Vulkan (bit 1), DX12 (bit 8), GLES (bit 2); `0x12b9a00` (second attempt) = Vulkan (bit 1), GLES (bit 2). No table has Metal (bit 4). Instance creation at `0x938be0` builds a zeroed `WGPUInstanceDescriptor`, sets `nextInChain` to `WGPUInstanceExtras` with `chain.sType = 0x00030004` (`WGPUSType_InstanceExtras`), stores the attempt bit in `extras.backends`, and calls `wgpuCreateInstance` (PLT `0x1285170`, call at `0x938c68`). Header bits: `Vulkan=1<<0`, `GL=1<<1`, `Metal=1<<2`, `DX12=1<<3`, `All=0`.

No config or environment switch adds Metal. Only GPU switches: `SOMBIE_TRUST_VULKAN` (in `vulkan_adapter_is_untrusted` at `0x1284fb0`: if `adapterInfo.backendType` is Vulkan (6) and the description matches a known-bad mobile class (e.g. "Adreno"), the Vulkan attempt is skipped unless `SOMBIE_TRUST_VULKAN=1`; a Metal adapter has backend type 5 and passes) and `gpu step: %s` logging. With an unmodified Metal-only iOS wgpu-native: the game asks for bit 1 or 2, gets no adapter, no third attempt, no frame.

### 3.4 Interposers we need (two small functions)

Our shim exports these and calls the real iOS functions:

1. `wgpuCreateInstance(descriptor)`: walk `nextInChain`; if a node has `sType == WGPUSType_InstanceExtras` (0x00030004), set `backends = backends | WGPUInstanceBackend_Metal` (or `All` = 0), then call the real function. The Vulkan attempt (bit 1 + Metal) finds the Metal adapter; `vulkan_adapter_is_untrusted` returns false because `backendType` is Metal (5), so the game accepts the first attempt.
2. `wgpuInstanceCreateSurface(instance, descriptor)`: the game builds a `WGPUSurfaceSourceAndroidNativeWindow` (chain `sType = 8`, `window = ANativeWindow*` from `"SDL.window.android.window"`) and passes the `WGPUSurfaceDescriptor` at `0x93f2a8`. Our interposer checks `nextInChain->sType == 8`, takes `window` (our window object), gets its `CAMetalLayer*`, builds a local `WGPUSurfaceSourceMetalLayer` (`sType = 4`, `layer = CAMetalLayer*`) with a descriptor pointing to it, and calls the real `wgpuInstanceCreateSurface`. Second surface site `0xf4b100` handles desktop handles (Wayland sType 7, Xlib sType 6): not reached on Android; pass through or reject.

Then `wgpuSurfaceGetCapabilities`, `wgpuSurfaceConfigure`, `wgpuSurfaceGetCurrentTexture`, `wgpuSurfacePresent` work on the Metal layer surface.

Fallback if Metal surprises us: run the game's Vulkan attempt on MoltenVK (wgpu-native 29.0.1.1 for iOS with Vulkan backend + portability; our `dlopen("libvulkan.so")` returns MoltenVK): more parts, Metal interposing is recommended. Open check: surface format on the Metal layer and pipelines/shaders on Metal; not verifiable without running.

## 4. SDL3 seam

### 4.1 What the game calls

107 distinct `SDL_*` functions, one PLT call site each; full list in the appendix. Groups: init/quit; window, display, cursor, mouse, keyboard; events and timing; gamepad and haptics; clipboard; text input; file IO; misc (`Log`, `GetError`, `OpenURL`, `getenv`, `free`, `atan2f`, `lroundf`, `powf`, `SetHint`, properties, `SDL_GetAndroid*`, `SDL_RequestAndroidPermission`, `CreateSurfaceFrom`, `DestroySurface`). No `SDL_GPU*`, `SDL_Renderer*`, `SDL_Audio*`, `SDL_Camera*`, `SDL_Dialog*`, `SDL_Tray*`.

### 4.2 iOS SDL 3.2.14

SDL 3.2.14 (the version in the APK) has an iOS backend in the same source tree (UIKit video, CoreAudio audio, GameController gamepads, CoreHaptics haptics, UIKit clipboard/text input). Built for iOS it exports all but 5 of the 107 imports.

Android-only functions not in an iOS SDL3 build:

| Function | Count | Why the game calls it | Our compat |
| --- | --- | --- | --- |
| `SDL_GetAndroidJNIEnv` | 1 | get `JNIEnv*` for `SombieActivity` calls | our fake `JNIEnv*` (5) |
| `SDL_GetAndroidActivity` | 1 | activity `jobject` as class anchor | non-NULL fake jobject token |
| `SDL_GetAndroidInternalStoragePath` | 1 | path for saves/settings | sandbox `Documents` path |
| `SDL_GetAndroidSDKVersion` | 1 | API level checks | 0 for now; check expected level in Step 4 |
| `SDL_RequestAndroidPermission` | 1 | runtime permission (e.g. mic for voice chat) | return false, log it; add an iOS flow only if the mic is needed |

Result: 102 of 107 from iOS SDL3, 5 from our compat. `SDL_GetIOSize` is not iOS-specific (SDL_IOStream size call). Notes: `SDL_GetCurrentVideoDriver` returns `"uikit"` on iOS (check whether the game compares it to `"android"`). `SDL_GetPointerProperty(..., "SDL.window.android.window")` must return our `ANativeWindow*` window object. Entry: `SDL_SetMainReady()` then `SDL_main(1, argv)` on the main thread (or via `SDL_RunApp`); the iOS SDL3 build must be built and its 102 exports verified (`needs research`, not done yet).

## 5. Java seam

### 5.1 How the game looks up Java code

No `FindClass` and no `net/makapar/...` class name string in `libmain.so`. It gets `JNIEnv*` from `SDL_GetAndroidJNIEnv` and the activity `jobject` from `SDL_GetAndroidActivity`, then `GetObjectClass(env, activity)` (JNIEnv slot 31, offset `0xf8`) -> class is `SombieActivity`; `GetMethodID(env, cls, name, sig)` (slot 33, offset `0x108`); `ExceptionCheck` (slot 228, `0x720`) and `ExceptionClear` (slot 17, `0x88`) after each lookup; `DeleteLocalRef` (slot 23, `0xb8`); `CallVoidMethod`, `CallBooleanMethod`, `CallObjectMethod`, string helpers. A missing method shows as "googleSignIn not callable".

Evidence: the `billingBuy` lookup at `0x8c5144`-`0x8c5210` (loads env and activity, `[x8+0xf8]` GetObjectClass, `[x8+0x108]` GetMethodID with `"billingBuy"`, `"()V"`, `[x8+0x720]` ExceptionCheck, `[x8+0x88]` ExceptionClear, `[x8+0xb8]` DeleteLocalRef); the `lastExitReason` lookup at `0x8be178` with `"()Ljava/lang/String;"`. Signatures in `libmain.so`: `()V`, `()Z`, `()Ljava/lang/String;`, `(Ljava/lang/String;)V`, `(Ljava/lang/String;Ljava/lang/String;)V`, `([BZ)V`.

### 5.2 Methods the game calls on `SombieActivity`

| Method (signature) | Android purpose | iOS replacement | Needed before first frame? |
| --- | --- | --- | --- |
| `billingBuy()` `()V` | `BillingBridge.buy()`: Play Billing, product `full_game` | no Play Billing; stub sends "unavailable" via `BillingBridge_nativeOnStatus` (game shows "Google Play isn't available right now." and stays the demo) | No |
| `billingRestore()` `()V` | `BillingBridge.restore()` | stub, same as buy | No |
| `billingSetAccount(String)` `(Ljava/lang/String;)V` | `BillingBridge` account id | no-op | No |
| `googleSignIn(String, String)` `(Ljava/lang/String;Ljava/lang/String;)V` | `GoogleSignInBridge`: Credential Manager Google ID token, "SIGN IN WITH GOOGLE" | no Play Services / Credential Manager on iOS -> **needs a replacement** (6) | Yes for the world; the gate screen draws without it |
| `askForReview()` `()V` | `ReviewBridge`: Play In-App Review | no-op | No |
| `quitApp()` `()V` | `SombieActivity.quitApp()`: finish/exit | `exit(0)` | No |
| `restartAfterGpuLoss()` `()Z` | restart activity after GPU context loss | return false | No |
| `setImeText([B Z)V` `([BZ)V` | `SombieActivity.setImeText()`: set bytes into the Android IME input | hidden UIKit text field / our text input; no-op is safe for the first frame | No |
| `lastExitReason()` `()Ljava/lang/String;` | `SombieActivity.lastExitReason()`: last exit/crash reason | return `""` | No (called at start; must not crash) |

DEX-side methods from Step 2 match these nine. DEX also has `deliverDeepLink`, `enterImmersiveMode`, `setOrientationBis`; no `libmain.so` call to these found.

### 5.3 Java classes and what each is for

- `SombieActivity` (extends `org.libsdl.app.SDLActivity`): main activity; loads `SDL3` and `main` (`getLibraries`), orientation (`SOMBIE_PORTRAIT=1`), immersive mode, IME inset, deep links; owns the bridges. iOS: fake `JNIEnv` + our launcher; window/view from SDL3 iOS.
- `BillingBridge`: Play Billing 8.0.0, product `full_game`, price, buy, restore, pending, account id; callbacks `nativeOnStatus(int)`, `nativeOnPrice(String)`, `nativeOnPurchase(String,String,String)`; DEX string "billing start failed; the game stays the demo". iOS: stub through the fake `JNIEnv`.
- `GoogleSignInBridge`: Credential Manager Google ID token; callbacks `nativeOnStatus(int,String)`, `nativeOnToken(String)`; DEX string "sign-in unavailable". iOS: replacement path (6), same callbacks.
- `ReviewBridge`: Play In-App Review. iOS: no-op.
- `RestartActivity`, `LicenseActivity`, `com.pairip.application.Application`: restart, PairIP (Play APK integrity wrapper). Not used on iOS (no DEX).
- `org.libsdl.app.SDLActivity` etc.: SDL3 Android Java layer (window, input, audio, clipboard, permissions, `nativeSetupJNI`, `sendMessage`, `pollInputDevices`, `onNativeSurfaceChanged/Destroyed`, `getContext`, `getAssets`, `openURL`, `clipboard`, `showTextInput`, `requestPermission`, `setOrientation`, `setWindowStyle`, `createCustomCursor`). iOS: SDL3 iOS backend + compat (4).

### 5.4 Native callbacks exported by `libmain.so`

7 exports `Java_net_makapar_sombie_*`: `SombieActivity_nativeOnDeepLink(String)`, `SombieActivity_nativeSetImeInset(int)`, `BillingBridge_nativeOnStatus(int)`, `BillingBridge_nativeOnPrice(String)`, `BillingBridge_nativeOnPurchase(String,String,String)`, `GoogleSignInBridge_nativeOnStatus(int,String)`, `GoogleSignInBridge_nativeOnToken(String)`. Android Java calls them; on iOS our launcher or fake `JNIEnv` calls them directly.

### 5.5 What the fake `JNIEnv` must provide

- `GetObjectClass` -> constant class token (non-NULL).
- `GetMethodID(env, cls, name, sig)` -> lookup `(name, sig)` in our 9-entry table, return a non-NULL token; unknown -> NULL (game logs "googleSignIn not callable" and handles it). No Java exception; `ExceptionCheck` false.
- `ExceptionClear`, `DeleteLocalRef` no-op; `NewLocalRef` same pointer.
- `CallVoidMethod`, `CallBooleanMethod`, `CallObjectMethod`, `CallStaticVoidMethod` (variadic and `A`/`V` forms) -> dispatch by token: `restartAfterGpuLoss` -> false; `lastExitReason` -> fake jstring; void methods -> billing/sign-in/review/quit/IME callbacks.
- jstring helpers (`GetStringUTFChars`, `ReleaseStringUTFChars`, `NewStringUTF`, `GetStringUTFLength`) on our fake jstring (a C string); jbyteArray helpers (`GetArrayLength`, `GetByteArrayElements`, `ReleaseByteArrayElements`, `GetByteArrayRegion`) for `setImeText([B Z)` and strings from native. Our C callbacks call the `Java_*` exports (5.4) directly with fake jstring/jobject arguments.

Can the game start without the Java classes? Lookups are NULL-checked and followed by `ExceptionCheck` ("googleSignIn not callable", "billing start failed; the game stays the demo"). Expect no crash, provided the `SDL_GetAndroidJNIEnv`/`SDL_GetAndroidActivity` compat returns our fake non-NULL values. Testable at runtime only.

## 6. Startup risks: what can stop the game before the first frame

| Gate | Evidence in the APK | Can it stop the first frame? |
| --- | --- | --- |
| PairIP licence wrapper | Java/DEX only: manifest uses `com.pairip.application.Application`; no PairIP or licence strings in the native libs. PairIP is Google Play's APK integrity protection (DEX protection), not a paid-licence check. | No: we do not run DEX; no effect on the native ELF. |
| Play Billing | `play_billing::poll/available/buy/restore/price/pending/busy/notice`; strings "Google Play isn't available right now.", "Restore purchase"; DEX "billing start failed; the game stays the demo"; buy/restore come from Java buttons; product `full_game` | Unlikely. Game is designed to run as a demo when billing is unavailable. `play_billing::poll` may run at start for pending purchases; with our stub it should return unavailable and show the notice. Cannot be proven without running. |
| Google sign-in | UI strings "SIGN IN TO PLAY", "SIGN IN WITH GOOGLE", "##account_gate", "SOMBIE_SIGNIN_GATE"; method `googleSignIn(String,String)`; endpoints `/auth/google/id-token?playerId=`, `/auth/session?playerId=`, `/socket.io/?EIO=4&transport=websocket&playerId=`; DEX `GoogleSignInBridge` uses Credential Manager with `TYPE_GOOGLE_ID_TOKEN_CREDENTIAL` | **Most likely place where the game stops before the world.** No Credential Manager or Play Services on iOS, so no Google ID token. EULA/gate screens can still draw, but "SIGN IN TO PLAY" is probably not passable via Google. |
| Steam browser sign-in | Strings "Sign in with Steam on your PC or with Google on your phone: both open the same survivors.", "Sign in to Steam in your browser, then come back here.", `/auth/account-link/*`, `/signin.txt`; `SteamAuth` symbols (`_ZN9SteamAuth4initEv`, `get_ticket_hex`); **no Steam shared library in the APK** (only `SDL_OpenURL` imported) | Unknown from the APK. A browser-based Steam sign-in exists in the engine, but whether the Android build offers it and whether the server accepts it for the free Android build cannot be told from strings. Main thing to test in Step 4. |
| Network handshake | `ENetClient::init`, `ws://makapar.net:3009`, `ams/ash/sg.makapar.net:3009`, socket.io URL with `playerId`; reconnect strings "Connecting to server", "Connection lost", "Reconnecting - attempt %d of %d", "Authentication failed." | World needs the server, and the server needs `playerId` (from sign-in). Reconnect UI shows screens draw while disconnected, so the first frame does not need a successful handshake. Exact order of EULA/sign-in/network/world is not visible in static data. |
| EULA gate | `eula_gate_init`, `MainMenu::render_eula`, `settings_store::eula_accepted_version`, `save_eula_accepted`, `SOMBIE_ACCEPT_EULA`, `MainMenu::after_eula_screen` | Not a hard stop: fresh install shows the EULA screen; player accepts it before the menu. Still a drawn frame. |
| GPU init | `gpu backend attempt:`, `gpu step: %s`, "Vulkan did not start, so the game is running on OpenGL ES. Close the game completely and open it again to retry Vulkan.", backend tables in 3.3 | Hard stop if no backend works. Solved by the Metal interposers (3.4). |

What cannot be told from the APK alone: the order of blocking steps before the first frame; whether the Android build offers Steam browser sign-in and whether the server accepts it for this build; what `SOMBIE_SIGNIN_GATE` does (looks like a test hook); whether `libmain.so` accepts a `playerId`/session token from another source. Needs a runtime test with logs, or the server's `/auth` responses.

Biggest risk found: the sign-in gate. Google sign-in cannot work on iOS as shipped (Play Services/Credential Manager), so unless the Steam browser sign-in path (or another account path) is accepted by the server for this build, the game will draw the gate screen but will not reach the world.

## 7. Order of work for Step 4 (riskiest first)

1. **ELF loader + bionic/C++ runtime shim on the device, with StikDebug.** Riskiest technical item: 651 imports, struct layouts and the `__ndk1` C++ ABI; also proves free-Apple-ID + StikDebug (executable memory for the mapped ELF, signing, launch). Done when a test `.so` maps and runs, then `libmain.so` maps, imports resolve, init arrays run, log shows the first `SDL_*`/`wgpu*` call. Try the APK's `libc++_shared.so` first; fallback: libc++ built for iOS with `__ndk1`.
2. **Sign-in gate (in parallel).** Product risk, possibly a project stopper. Check which buttons the gate offers on Android under the loader; test whether browser Steam sign-in works for the free Android build (`makapar.net:3009`). Done with a clear answer: an iOS-usable path (`SDL_OpenURL` -> our URL handling -> `nativeOnDeepLink`) or the statement that the world cannot be entered.
3. **wgpu Metal path.** Official wgpu-native 29.0.1.1 iOS; the two interposers; our `ANativeWindow` window object and the `"SDL.window.android.window"` property override. Done when instance, adapter, device and surface exist and the renderer clears/presents a frame.
4. **SDL 3.2.14 iOS build + 5 compat calls + fake `JNIEnv` + `SDL_main` launch.** Done when all 107 SDL imports resolve, the window opens in the right size/orientation, touch events arrive, and init passes every method lookup.
5. **Audio shim** (AAudio/OpenSL via our `dlopen`/`dlsym` over AVAudioSession/AVAudioEngine; silent sink first). Not needed for the first frame.
6. **Java bridge stubs and launcher** (billing unavailable, review no-op, quit, restart false, IME text, `lastExitReason`) plus the sign-in solution from item 2. Done when the gate can be passed (or is proven impassable) and the menu responds.
7. **Packaging**: assets (about 286 MB) and shaders in the bundle, storage path to `Documents`, sign with the free Apple ID, re-sign every 7 days, launch notes for the phone (StikDebug on).

## Appendix: full undefined-symbol lists

Full lists: [bridge-plan-symbols.md](bridge-plan-symbols.md) (unique names with `Ndx = UND` from `readelf --dyn-syms`, grouped by provider, counts in the headings): `libmain.so` 651 (9 groups), `libwgpu_native.so` 85 (4), `libSDL3.so` 274 (8).
