# Bridge plan: Step 3

Date: 2026-12-29. Input: `sombie.app` 1.0.0-alpha29 (versionCode 93), arm64 split: `libmain.so` (the game), `libwgpu_native.so`, `libSDL3.so`. Step 1/2 facts: [apk-map.md](apk-map.md).

Analysis only; nothing is built yet. Counts: `readelf --dyn-syms` plus Capstone disassembly of `libmain.so`, compared with the official wgpu-native v29.0.1.1 release (`wgpu-ios-aarch64-release.zip`, Android build, headers) and SDL 3.2.14 source/docs. No iOS build of SDL3 or wgpu-native yet.

Target: free Apple ID (7-day re-sign, no paid account) + StikDebug for JIT/executable memory. Fit: the game is arm64 and stays native; our code is signed with the same identity; only the mapped ELF image needs executable memory, which StikDebug gives.

Counts note: [apk-map.md](apk-map.md) has 652/86/275 undefined symbols and 236 wgpu exports from the first, looser pass. Exact here: 651, 85, 274 undefined symbols; 230 wgpu exports in the shipped `libwgpu_native.so`.

## The seam at a glance

| Seam | What `libmain.so` asks for | Count | Plan |
| --- | --- | --- | --- |
| SDL3 | `SDL_*` | 107 | SDL 3.2.14 iOS build + 5 Android-only compat calls (4) |
| wgpu | `wgpu*` | 106 (104 public + 2 weak custom) | wgpu-native 29.0.1.1 iOS/Metal + 2 interposers (3) |
| Android NDK | `ANativeWindow_acquire`, `setBuffersGeometry`, `release`, `__android_log_write` | 4 call sites | shim over a Metal-backed window object (2) |
| Audio | `dlopen("libOpenSLES.so")`, `dlopen("libaaudio.so")` + `dlsym` (miniaudio) | 29 AAudio function names, 8 OpenSL ES names | shim over AVFoundation (2) |
| C/C++ runtime | libc, libm, libdl, libz, libc++_shared | 434 | bionic shim + libc++ (1) |
| Java | JNI lookups on `SombieActivity` | 9 methods | fake `JNIEnv` + small iOS launcher (5) |

Total 434+4+107+106 = 651. Shape: an iOS app (Swift/ObjC + C) links iOS builds of SDL3 and wgpu-native; a shim library provides bionic libc/libm/libdl/libz/liblog/libandroid, `libOpenSLES`/`libaaudio` and a fake `JNIEnv`; a small ELF loader maps `libmain.so` (and `libc++_shared.so`), resolves the 651 imports, runs init arrays, calls `SDL_main`. No Java VM, no DEX. Assets (about 286 MB under `assets/assets/` plus shaders) go in the app bundle; app about 330 MB (free-Apple-ID sideload has no App Store size cap).

## 1. Undefined symbols grouped by provider

Unique names with `Ndx = UND`; full lists in the appendix.

### 1.1 `libmain.so` (651)

| Provider | Count | Verdict | Notes |
| --- | --- | --- | --- |
| `libc++_shared.so` | 208 | replaced by our own shim | load the APK's `libc++_shared.so` in the same loader so the `__ndk1` ABI matches; fallback: build libc++ for iOS with `_LIBCPP_ABI_NAMESPACE=__ndk1` |
| `libc.so` (bionic) | 176 | replaced by our own shim | most forward to Darwin; bionic-only names, layouts, flags need adapters (1.4); largest shim |
| `libSDL3.so` | 107 | covered by an iOS equivalent | iOS SDL 3.2.14 serves 102; 5 Android-only calls need compat (4) |
| `libwgpu_native.so` | 106 | covered by an iOS equivalent | iOS 29.0.1.1 build serves 104; 2 weak custom calls resolve NULL and are skipped; 2 interposers (3) |
| `libm.so` | 39 | covered by an iOS equivalent | all in Darwin libSystem (`sincos`, `sincosf`, `nextafter`, `remainder`, ...); shim forwards |
| `libz.so` | 7 | covered by an iOS equivalent | zlib is in the iOS SDK (`-lz`); shim forwards `deflate*`/`inflate*` |
| `libdl.so` | 4 | replaced by our own shim | `dlopen`/`dlsym` route to our image table (intercepts `libvulkan.so`, `libOpenSLES.so`, `libaaudio.so`); `dl_iterate_phdr`, `dladdr` forward/adapt |
| `libandroid.so` | 3 | replaced by our own shim | `ANativeWindow_acquire/release/setBuffersGeometry` on our window object (2) |
| `liblog.so` | 1 | replaced by our own shim | `__android_log_write` -> `os_log`/`stderr` |

Count check: 208+176+107+106+39+7+4+3+1 = 651. OpenSL ES is not here: `libmain.so` has 5 `SL_IID_*` names in dynsym but no relocation refers to them (0 call sites); OpenSL ES use goes through `dlopen`/`dlsym` in miniaudio (2.2).

### 1.2 `libwgpu_native.so` (85, Android build)

Only needed if the Android build is reused; the plan uses the official iOS build, which brings its own dependencies. `libc.so` 46 - replaced by our own shim (not used on the iOS build); `libm.so` 33 - covered by an iOS equivalent; `libdl.so` 5 - replaced by our own shim (`dlopen("libvulkan.so")`, `"libEGL.so"`); `libandroid.so` 1 (`ANativeWindow_setBuffersGeometry`) - replaced by our own shim.

### 1.3 `libSDL3.so` (274, Android build)

Not used on iOS; the iOS SDL3 build replaces these with UIKit, CoreAudio, Metal/OpenGL ES, CoreHaptics, GameController. `libc.so` 138 - replaced by our own shim (not used on the iOS build); `libGLESv2.so` (GLES) 57 (`gl*`, GLES2 level) - covered by an iOS equivalent (OpenGL ES is in the SDK); `libandroid.so` 31 (AAsset 6, AConfiguration 5, ALooper 3, ANativeWindow 6, ASensor 11) - replaced by our own shim (not used on the iOS build); `libm.so` 28 - covered by an iOS equivalent; `libc++_shared.so` 7 - replaced by our own shim (not used on the iOS build); `libOpenSLES.so` 6 (`slCreateEngine` + 5 `SL_IID_*`) - replaced by our own shim (not used on the iOS build); `libdl.so` 5 - replaced by our own shim; `liblog.so` 2 (`__android_log_print`, `__android_log_write`) - replaced by our own shim.

### 1.4 What the bionic shim must solve for `libmain.so`

- Direct forwards (same ABI on Darwin): `malloc`/`calloc`/`realloc`/`free`, `mem*`, `str*`, `open`/`read`/`write`/`close`/`fsync`/`unlink`/`mkdir`/`rename`, socket calls (`socket`..`sendmsg`, `shutdown`, `getaddrinfo`, `freeaddrinfo`, `gai_strerror`, `getnameinfo`, `inet_ntop`, `inet_pton`), `poll`, `pipe`, `dup2`, `getenv`/`setenv`, `getpid`/`getuid`, `usleep`, time calls (`time`, `gettimeofday`, `localtime_r`, `gmtime_r`, `mktime`, `difftime`, `strftime`), `qsort`, `rand`, `__stack_chk_fail`, `__cxa_atexit`, `__cxa_finalize`.
- Fortified wrappers missing on Darwin: `__fread_chk`, `__fwrite_chk`, `__memcpy_chk`, `__memset_chk`, `__strchr_chk`, `__strlen_chk`, `__vsnprintf_chk`, `__write_chk` -> wrap the plain function.
- Bionic-only names: `__sF` (bionic `FILE` array), `__errno` (-> `__error()`), `__system_property_get` (0/empty), `__emutls_get_address` (provide or take from libSystem), `getauxval` (0), `gettid` (-> `pthread_threadid_np` or 0), `prctl` (-1), `syscall` (-1; numbers differ), `__register_atfork` (-> `pthread_atfork` or no-op), `sched_get_priority_max/min`, `sched_getscheduler`, `pthread_getattr_np`, `pthread_attr_getschedparam/setschedparam`, `pthread_attr_setschedpolicy` (not on iOS; defaults).
- Layout adapters (never pass bionic structs to Darwin): `pthread_mutex_t` (40 bytes), `pthread_cond_t` (48), `pthread_rwlock_t`, `pthread_attr_t` -> Darwin objects are larger (mutex 64); side table keyed by the bionic pointer, allocate at init, free at destroy. `stat`/`fstat`: convert fields. `dirent`/`readdir`: convert, keep Darwin `DIR*` in a side table. `sigset_t` (bionic 128 bytes, Darwin 4) and `sigaction`: allocate Darwin structures. `FILE*`/`__sF`: `fopen` returns a Darwin `FILE*`, wrappers pass it through; `__sF` is 3 bionic-sized records mapped to Darwin `stdin`/`stdout`/`stderr` in wrappers, `fclose` on them ignored.
- Values: translate `open`/`fcntl` flags Linux -> Darwin (`O_CREAT`, `O_APPEND`, `O_NONBLOCK`, `O_CLOEXEC`, `O_TRUNC`, `O_DIRECTORY`, access mode); some `errno` codes differ (`EINPROGRESS` 115 vs 36, `ECONNREFUSED` 111 vs 61) - translate in socket wrappers if compared; `sysconf` name numbers differ; `select`/`fd_set` layouts differ in field type (same 128 bytes).
- Not usable in an iOS sandbox: `fork`, `execvp`, `popen`, `pclose`, `system`, `waitpid`, `kill` (other processes) -> shim logs, returns -1/`NULL`; which features use them needs research (probably crash-restart helpers).
- `libc++_shared.so` (208): all `std::__ndk1::` (`basic_string`, `filesystem`, `future`, `thread`, `locale`, ...) plus plain `std` types. Loading the APK's `libc++_shared.so` in the same loader gives the exact ABI; its own imports are libc/libm/libdl symbols the bionic shim covers. `needs research`: init arrays, exception tables (`.eh_frame`, `.gcc_except_table`) and `__cxa_*` in the loader without Mach-O runtime conflict. Fallback: LLVM libc++ for iOS with `-D_LIBCPP_ABI_NAMESPACE=__ndk1`.

## 2. The Android surface we must provide ourselves

### 2.1 Direct imports of `libmain.so`

| Function | Provider | Call sites | Purpose on Android | iOS supply |
| --- | --- | --- | --- | --- |
| `ANativeWindow_acquire` | `libandroid.so` | 1 | add a window reference | our window object (retain `CAMetalLayer` view) |
| `ANativeWindow_setBuffersGeometry` | `libandroid.so` | 1 | set buffer size and format | set `CAMetalLayer.drawableSize` (size only) |
| `ANativeWindow_release` | `libandroid.so` | 1 | drop a window reference | our window object (release) |
| `__android_log_write` | `liblog.so` | 1 | log line | `os_log`/`NSLog`/`stderr` |
| `SL_IID_*` (5 names) | `libOpenSLES.so` | 0 | OpenSL ES interface IDs | not used (no relocation) |

Window handle: at `0x93f268`-`0x93f278` the game calls `SDL_GetWindowProperties` then `SDL_GetPointerProperty(..., "SDL.window.android.window", NULL)` and gets an `ANativeWindow*`; our SDL wrapper must return our window object for that key. Metal supplies the window side: a `UIView` with a `CAMetalLayer` is our "native window"; `wgpuInstanceCreateSurface` turns it into a `WGPUSurfaceSourceMetalLayer` (3). No AVFoundation here.

### 2.2 Audio via `dlopen` (miniaudio inside `libmain.so`)

`libmain.so` `dlopen`s only `libOpenSLES.so` and `libaaudio.so`; miniaudio tries AAudio first (Android 8+), then OpenSL ES.

AAudio names in strings (30 strings: name `AAudio` + 29 functions): `AAudio_createStreamBuilder`, `AAudioStreamBuilder_delete`, `AAudioStreamBuilder_openStream`; setters `AAudioStreamBuilder_setAllowedCapturePolicy`, `setBufferCapacityInFrames`, `setChannelCount`, `setContentType`, `setDataCallback`, `setDeviceId`, `setDirection`, `setErrorCallback`, `setFormat`, `setFramesPerDataCallback`, `setInputPreset`, `setPerformanceMode`, `setSampleRate`, `setSharingMode`, `setUsage`; stream `AAudioStream_close`, `getBufferCapacityInFrames`, `getChannelCount`, `getFormat`, `getFramesPerBurst`, `getFramesPerDataCallback`, `getSampleRate`, `getState`, `requestStart`, `requestStop`, `waitForStateChange`.

OpenSL ES names (8): `slCreateEngine`, `SL_IID_ENGINE`, `SL_IID_PLAY`, `SL_IID_RECORD`, `SL_IID_OUTPUTMIX`, `SL_IID_ANDROIDCONFIGURATION`, `SL_IID_ANDROIDSIMPLEBUFFERQUEUE`, `SL_IID_AUDIOIODEVICECAPABILITIES`.

The game makes no `SDL_*` audio calls, so all audio goes through miniaudio and these two APIs. Verdict: replaced by our own shim. Our `dlopen` returns fake handles, `dlsym` returns our functions, built on AVFoundation: `AVAudioSession` (category, permission, route) and `AVAudioEngine` (`AVAudioSourceNode` render block for playback, `AVAudioSinkNode`/input tap for capture); our stream calls the AAudio data callback from the render block. iOS supplies this from AVFoundation. Fallback if audio blocks the first frame: silent sink (accept calls, return `AAUDIO_OK`/state `STARTED`); expected fine since audio opens on a background path, but check at runtime.

### 2.3 Android NDK calls inside `libSDL3.so` and `libwgpu_native.so` (Android builds)

Listed for completeness; gone with the official iOS wgpu-native and our iOS SDL3 build. `libwgpu_native.so`: `ANativeWindow_setBuffersGeometry` (1); `dlopen("libvulkan.so")`, `dlsym("vkGetInstanceProcAddr")`, `dlopen("libEGL.so")`. `libSDL3.so` (31): AAsset 6 (`AAssetManager_fromJava`, `AAssetManager_open`, `AAsset_close`, `AAsset_getLength64`, `AAsset_read`, `AAsset_seek64`), AConfiguration 5 (`AConfiguration_new`, `fromAssetManager`, `getCountry`, `getLanguage`, `delete`), ALooper 3 (`ALooper_pollOnce`, `prepare`, `wake`), ANativeWindow 6 (`fromSurface`, `getFormat`, `getHeight`, `getWidth`, `release`, `setBuffersGeometry`), ASensor 11 (`ASensorEventQueue_disableSensor`, `enableSensor`, `getEvents`, `setEventRate`, `ASensorManager_createEventQueue`, `destroyEventQueue`, `getInstance`, `getSensorList`, `ASensor_getMinDelay`, `ASensor_getName`, `ASensor_getType`); plus `__android_log_print`/`__android_log_write`, `slCreateEngine` + 5 `SL_IID_*`, 57 `gl*`.

### 2.4 What iOS supplies, mapped

| Android side | iOS supplier |
| --- | --- |
| `ANativeWindow_*`, window size/format, presentation | Metal: `UIView` + `CAMetalLayer`; wgpu surface from `WGPUSurfaceSourceMetalLayer` |
| `AAudio*`, `slCreateEngine`, OpenSL ES | AVFoundation: `AVAudioSession` + `AVAudioEngine` (our shim) |
| `__android_log_write`, `__android_log_print` | `os_log`/`NSLog` |
| `SDL_GetAndroidInternalStoragePath` | Foundation: sandbox `Documents` |
| `SDL_RequestAndroidPermission` | no Android permission model; iOS prompts via `AVAudioSession`/UIKit or return false |
| clipboard, text input, keyboard, touch, gamepad, haptics, `SDL_OpenURL` | SDL3 iOS backend (UIKit, GameController, CoreHaptics) |
| billing, Google sign-in, Play review, IME text, `lastExitReason`, `quitApp`, `restartAfterGpuLoss` | no AVFoundation/Metal equivalent; our launcher stubs or UIKit code (5) |

## 3. wgpu seam

### 3.1 What `libmain.so` calls

106 `wgpu*` imports, one call site each:

- 104 are public functions in the wgpu-native v29.0.1.1 headers (`webgpu.h`, `wgpu.h`): standard C API (instance, adapter, device, queue, buffer, texture, sampler, bind group/layout, pipeline layout, shader module, pipelines, command encoder, pass encoders, surface, ...).
- 2 are custom, not in the public headers: `wgpuDeviceGetPipelineCacheData`, `wgpuDeviceSetPipelineCacheData`. The shipped `libwgpu_native.so` exports 230 `wgpu*` = 228 public + these 2. In `libmain.so` both are **WEAK** undefined symbols (the only weak undefined symbols in the file): the code loads each GOT entry, checks NULL (`0x97d458`, `0x97d464`), and calls only if non-NULL and `wgpuDeviceHasFeature(device, 0x0003002B)` (`WGPUNativeFeature_PipelineCache`) is true; it reads/writes `pipeline_cache.bin`. With the official iOS build both are NULL, so the game skips pipeline-cache load/save. Performance only; no stub needed.

`libmain.so` also exports 10 `__wrap_wgpu*` wrappers for its own logging/tracking (`__wrap_wgpuDeviceCreateBuffer`, `CreateTexture`, `CreateRenderPipeline`, `CreateComputePipeline`, `CreateBindGroup`, `CreateBindGroupLayout`, `CreatePipelineLayout`, `__wrap_wgpuCommandEncoderBeginRenderPass`, `__wrap_wgpuRenderPassEncoderDraw`, `__wrap_wgpuRenderPassEncoderDrawIndexed`); they call the real imported functions through the PLT, no `__real_*` imports: linker-wrap instrumentation inside the game, not new entry points. Entry: `libmain.so` exports `SDL_main` (17,427 exports in total).

### 3.2 How the shipped `libwgpu_native.so` reaches Vulkan

No `libvulkan.so` in `DT_NEEDED`: `dlopen("libvulkan.so")` then `dlsym("vkGetInstanceProcAddr")` for all entry points; GLES fallback `dlopen("libEGL.so")`. Compiled backends: `wgpu_hal::vulkan`, `wgpu_hal::gles`; no Metal code.

### 3.3 Version and iOS build

The game expects wgpu-native v29.0.1.1 (wgpu-core 29.0.3; version string in `libwgpu_native.so` is 29.0.3).

Verified on the official asset `wgpu-ios-aarch64-release.zip` from `gfx-rs/wgpu-native` tag `v29.0.1.1` (13,593,993 bytes): contains `include/webgpu/webgpu.h`, `include/webgpu/wgpu.h`, `lib/libwgpu_native.a`, `lib/libwgpu_native.dylib` (arm64 Mach-O). The dylib exports 228 `wgpu*` functions, has the `wgpu_hal::metal` backend only (no vulkan/gles strings, no `libvulkan.so`). All 104 public imports of `libmain.so` are present; the 2 missing are the weak PipelineCache pair. The official Android build of the same release has the same 228 public functions. So an iOS build of wgpu 29.0.1.1 with Metal serves every call the game makes, if the backend and surface handles are adapted (3.4/3.5).

### 3.4 Can the game move to Metal by config? No.

Two static backend attempt tables in `libmain.so`, entries of 24 bytes {label, id, backend bit}:

| Table | Entries |
| --- | --- |
| `0x12b99b8` | Vulkan (bit 1), DX12 (bit 8), GLES (bit 2) |
| `0x12b9a00` | Vulkan (bit 1), GLES (bit 2) |

No table has Metal (bit 4). Instance creation at `0x938be0` builds a zeroed `WGPUInstanceDescriptor`, sets `nextInChain` to `WGPUInstanceExtras` with `chain.sType = 0x00030004` (`WGPUSType_InstanceExtras`), stores the attempt bit in `extras.backends`, and calls `wgpuCreateInstance` (PLT `0x1285170`, call at `0x938c68`). Header bits: `Vulkan=1<<0`, `GL=1<<1`, `Metal=1<<2`, `DX12=1<<3`, `All=0`.

No config or environment switch adds Metal. Only GPU switches: `SOMBIE_TRUST_VULKAN` (in `vulkan_adapter_is_untrusted` at `0x1284fb0`: if `adapterInfo.backendType` is Vulkan (6) and the description matches a known-bad mobile class (e.g. "Adreno"), the Vulkan attempt is skipped unless `SOMBIE_TRUST_VULKAN=1`; a Metal adapter has backend type 5 and passes) and `gpu step: %s` logging.

Consequence with an unmodified official iOS wgpu-native (Metal only): the game asks for bit 1 or bit 2; the Metal-only instance has no such adapter; instance/adapter creation fails; no third attempt; no frame.

### 3.5 Interposers we need (two small functions)

Our shim exports these; the loader binds `libmain.so`'s imports to them; they call the real iOS functions:

1. `wgpuCreateInstance(descriptor)`: walk `nextInChain`; if a node has `sType == WGPUSType_InstanceExtras` (0x00030004), set `backends = backends | WGPUInstanceBackend_Metal` (or `All` = 0). Then call the real function. The Vulkan attempt (bit 1 + Metal) finds the Metal adapter; `vulkan_adapter_is_untrusted` returns false because `backendType` is Metal (5), so the game accepts the first attempt.
2. `wgpuInstanceCreateSurface(instance, descriptor)`: the game builds a `WGPUSurfaceSourceAndroidNativeWindow` (chain `sType = 8`, `window = ANativeWindow*` from `"SDL.window.android.window"`) and passes the `WGPUSurfaceDescriptor` at `0x93f2a8`. Our interposer checks `nextInChain->sType == 8`, takes `window` (our window object), gets its `CAMetalLayer*`, builds a local `WGPUSurfaceSourceMetalLayer` (`sType = 4`, `layer = CAMetalLayer*`) with a descriptor pointing to it, and calls the real `wgpuInstanceCreateSurface`. Second surface site `0xf4b100` handles desktop handles (Wayland sType 7, Xlib sType 6): not reached on Android; pass through or reject.

Then `wgpuSurfaceGetCapabilities`, `wgpuSurfaceConfigure`, `wgpuSurfaceGetCurrentTexture`, `wgpuSurfacePresent` work on the Metal layer surface.

Fallback if Metal surprises us: run the game's Vulkan attempt on MoltenVK (build wgpu-native 29.0.1.1 for iOS with the Vulkan backend + portability; our `dlopen("libvulkan.so")` returns MoltenVK). Keeps the game's backend choice but adds MoltenVK, the Vulkan backend on iOS and SPIR-V -> MSL. More parts; Metal interposing is recommended.

Open check for Step 4: surface format picked on the Metal layer (`wgpuSurfaceGetCapabilities` gives BGRA8 sRGB and others) and whether pipelines/shaders are happy with Metal (WGSL via wgpu's naga). Not verifiable without running.

## 4. SDL3 seam

### 4.1 What the game calls

107 distinct `SDL_*` functions, one PLT call site each; full list in the appendix. Groups: init/quit; window/display/cursor/mouse/keyboard (window properties, size, scale, safe area, flags, position, ID, relative mouse mode, fullscreen, display info, video driver, cursor creation/show/hide, mouse state and warp, keyboard state/scancode); events and timing (`PollEvent`, `PeepEvents`, `PumpEvents`, `PushEvent`, `AddEventWatch`, ticks/performance counter/delays); gamepad and haptics (open/close, axes, buttons, labels, IDs, names, type, haptic open/close, rumble); clipboard; text input (start/stop/active/area, `TextInputWithProperties`, `ScreenKeyboardShown`); storage/IO (`GetUserFolder`, `GetAndroidInternalStoragePath`, `IOFromFile`, `ReadIO`, `GetIOSize`, `CloseIO`); misc (`Log`, `GetError`, `OpenURL`, `getenv`, `free`, `atan2f`, `lroundf`, `powf`, `SetHint`, properties create/destroy/lock/unlock/set bool/set number, `SDL_GetAndroid*`, `SDL_RequestAndroidPermission`, `CreateSurfaceFrom`, `DestroySurface`).

No `SDL_GPU*`, `SDL_Renderer*`, `SDL_Audio*`, `SDL_Camera*`, `SDL_Dialog*`, `SDL_Tray*` imports. SDL is only window, input, events, clipboard, text input, storage and the bridge to the activity.

### 4.2 iOS SDL 3.2.14

SDL 3.2.14 (the version in the APK) has an iOS backend in the same source tree (UIKit video, CoreAudio audio, GameController gamepads, CoreHaptics haptics, UIKit clipboard/text input). Built for iOS it exports all but 5 of the 107 imports.

Android-only functions not in an iOS SDL3 build (`SDL_system.h` marks them Android-only):

| Function | Count | Why the game calls it | Our compat |
| --- | --- | --- | --- |
| `SDL_GetAndroidJNIEnv` | 1 | get `JNIEnv*` for `SombieActivity` calls | our fake `JNIEnv*` (5) |
| `SDL_GetAndroidActivity` | 1 | activity `jobject` as class anchor | non-NULL fake jobject token |
| `SDL_GetAndroidInternalStoragePath` | 1 | path for saves/settings | sandbox `Documents` path |
| `SDL_GetAndroidSDKVersion` | 1 | API level checks | 0 for now; check expected level in Step 4 |
| `SDL_RequestAndroidPermission` | 1 | runtime permission (e.g. mic for voice chat) | return false, log the permission; add an iOS flow only if the mic is needed |

Result: 102 of 107 from iOS SDL3, 5 from our compat. `SDL_GetIOSize` is not iOS-specific (it is the SDL_IOStream size call) and exists on every platform.

- `SDL_GetCurrentVideoDriver` returns `"uikit"` on iOS, `"android"` on Android; whether `libmain.so` compares it to `"android"` cannot be told from strings; check at runtime, interpose if needed.
- `"SDL.window.android.window"`: our wrapper interposes `SDL_GetPointerProperty` and returns our `ANativeWindow*` window object for this key; `SDL_GetWindowProperties` passes through.
- Entry: `libmain.so` exports `SDL_main`; in the launcher call `SDL_SetMainReady()` then `SDL_main(1, argv)` on the main thread, or let SDL's `SDL_RunApp` call it. The iOS SDL3 build is static or a dylib inside the app bundle signed with the same identity.
- `needs research`: build SDL 3.2.14 for iOS and verify the 102 exports, the `SDL_main` call convention and iOS text-input properties. Not done yet.

## 5. Java seam

### 5.1 How the game looks up Java code

No `FindClass` and no `net/makapar/...` class name string in `libmain.so`. It gets `JNIEnv*` from `SDL_GetAndroidJNIEnv` and the activity `jobject` from `SDL_GetAndroidActivity`, then:

- `GetObjectClass(env, activity)` (JNIEnv table slot 31, offset `0xf8`) -> class is `SombieActivity` (no class name lookup)
- `GetMethodID(env, cls, name, sig)` (slot 33, offset `0x108`) with the method name and signature
- `ExceptionCheck` (slot 228, offset `0x720`) and `ExceptionClear` (slot 17, offset `0x88`) after each lookup; a missing method shows as "googleSignIn not callable"
- `DeleteLocalRef` (slot 23, offset `0xb8`); `CallVoidMethod`, `CallBooleanMethod`, `CallObjectMethod`, string helpers (`GetStringUTFChars`, `ReleaseStringUTFChars`, `NewStringUTF`, ...)

Evidence: the `billingBuy` lookup at `0x8c5144`-`0x8c5210` (loads env and activity, `[x8+0xf8]` GetObjectClass, `[x8+0x108]` GetMethodID with `"billingBuy"`, `"()V"`, `[x8+0x720]` ExceptionCheck, `[x8+0x88]` ExceptionClear, `[x8+0xb8]` DeleteLocalRef); the `lastExitReason` lookup at `0x8be178` with `"()Ljava/lang/String;"`. Signatures in `libmain.so`: `()V`, `()Z`, `()Ljava/lang/String;`, `(Ljava/lang/String;)V`, `(Ljava/lang/String;Ljava/lang/String;)V`, `([BZ)V`.

### 5.2 Methods the game calls on `SombieActivity`

| Method (signature) | Android purpose | iOS replacement | Needed before first frame? |
| --- | --- | --- | --- |
| `billingBuy()` `()V` | `BillingBridge.buy()`: Play Billing 8.0.0, in-app product `full_game`; Buy full game button | No Play Billing. Stub: send "unavailable" via `BillingBridge_nativeOnStatus` (game shows "Google Play isn't available right now." and stays the demo) | No |
| `billingRestore()` `()V` | `BillingBridge.restore()`: Play Billing query purchases; Restore purchase button | Stub, same as buy | No |
| `billingSetAccount(String)` `(Ljava/lang/String;)V` | `BillingBridge` account id (Play `setObfuscatedAccountId`) | no-op | No |
| `googleSignIn(String, String)` `(Ljava/lang/String;Ljava/lang/String;)V` | `GoogleSignInBridge`: androidx.credentials `CredentialManager` with `...identity.googleid.TYPE_GOOGLE_ID_TOKEN_CREDENTIAL` (Google ID token), "SIGN IN WITH GOOGLE" | No Play Services / Credential Manager on iOS -> **needs a replacement** (6) | Yes for the world; the gate screen draws without it |
| `askForReview()` `()V` | `ReviewBridge`: Play In-App Review | no-op | No |
| `quitApp()` `()V` | `SombieActivity.quitApp()`: finish/exit | `exit(0)` | No |
| `restartAfterGpuLoss()` `()Z` | `SombieActivity.restartAfterGpuLoss()`: restart activity after GPU context loss | return false (iOS apps cannot relaunch themselves) | No |
| `setImeText([B Z)V` `([BZ)V` | `SombieActivity.setImeText()`: set bytes into the Android IME input | hidden UIKit text field / our text input; no-op is safe for the first frame | No |
| `lastExitReason()` `()Ljava/lang/String;` | `SombieActivity.lastExitReason()`: last exit/crash reason | return `""` | No (called at start; must not crash) |

DEX-side methods from Step 2: `askForReview()V`, `billingBuy()V`, `billingRestore()V`, `billingSetAccount(String)V`, `googleSignIn(String,String)V`, `quitApp()V`, `restartAfterGpuLoss()Z`, `setImeText([BZ)V`, `lastExitReason()Ljava/lang/String;`. The DEX also has `deliverDeepLink`, `enterImmersiveMode`, `setOrientationBis`; no `libmain.so` call to these found.

### 5.3 Java classes and what each is for

| Class | Purpose | iOS replacement |
| --- | --- | --- |
| `net.makapar.sombie.SombieActivity` (extends `org.libsdl.app.SDLActivity`) | main activity: loads `SDL3` and `main` (`getLibraries`), orientation (`SOMBIE_PORTRAIT=1`), immersive mode, IME inset, deep links, owns the bridges | fake `JNIEnv` + iOS launcher; window/view from SDL3 iOS |
| `net.makapar.sombie.BillingBridge` | Play Billing 8.0.0: product `full_game`, price query, buy, restore, pending, account id; native `nativeOnStatus(int)`, `nativeOnPrice(String)`, `nativeOnPurchase(String,String,String)`; DEX string "billing start failed; the game stays the demo" | stub: return status codes through our fake JNIEnv |
| `net.makapar.sombie.GoogleSignInBridge` | Credential Manager Google ID token sign-in; native `nativeOnStatus(int,String)`, `nativeOnToken(String)`; DEX string "sign-in unavailable" | must be replaced by an iOS sign-in path (6) via the same native callbacks |
| `net.makapar.sombie.ReviewBridge` | Play In-App Review | no-op |
| `RestartActivity`, `LicenseActivity`, `com.pairip.application.Application` | restart, PairIP (Google Play APK integrity wrapper) | not used on iOS (no DEX) |
| `org.libsdl.app.SDLActivity` etc. | SDL3 Android Java layer: window, input, audio, clipboard, permissions (`nativeSetupJNI`, `sendMessage`, `pollInputDevices`, `onNativeSurfaceChanged/Destroyed`, `getContext`, `getAssets`, `openURL`, `clipboard`, `showTextInput`, `requestPermission`, `setOrientation`, `setWindowStyle`, `createCustomCursor`) | SDL3 iOS backend + our compat (4) |

### 5.4 Native callbacks exported by `libmain.so` (Java -> native)

`Java_net_makapar_sombie_SombieActivity_nativeOnDeepLink(String)`, `...SombieActivity_nativeSetImeInset(int)`, `...BillingBridge_nativeOnStatus(int)`, `...BillingBridge_nativeOnPrice(String)`, `...BillingBridge_nativeOnPurchase(String,String,String)`, `...GoogleSignInBridge_nativeOnStatus(int,String)`, `...GoogleSignInBridge_nativeOnToken(String)`. On Android Java calls these; on iOS our launcher or fake `JNIEnv` calls them directly.

### 5.5 What the fake `JNIEnv` must provide

- `GetObjectClass` -> constant class token (non-NULL).
- `GetMethodID(env, cls, name, sig)` -> lookup `(name, sig)` in our 9-entry table, return a non-NULL token; unknown -> NULL (game logs "googleSignIn not callable" and handles it). No Java exception; `ExceptionCheck` false.
- `ExceptionCheck` false; `ExceptionClear`, `DeleteLocalRef` no-op; `NewLocalRef` same pointer.
- `CallVoidMethod`, `CallBooleanMethod`, `CallObjectMethod`, `CallStaticVoidMethod` (variadic and `A`/`V` forms) -> dispatch by token: `restartAfterGpuLoss` -> false; `lastExitReason` -> fake jstring; void methods -> billing/sign-in/review/quit/IME callbacks.
- jstring helpers (`GetStringUTFChars`, `ReleaseStringUTFChars`, `NewStringUTF`, `GetStringUTFLength`) work on our fake jstring (a C string). jbyteArray helpers (`GetArrayLength`, `GetByteArrayElements`, `ReleaseByteArrayElements`, `GetByteArrayRegion`) for `setImeText([B Z)` and strings from native. Our C callbacks call the `Java_*` exports (5.4) directly with fake jstring/jobject arguments.

Can the game start without the Java classes? The lookups are NULL-checked and followed by `ExceptionCheck`; strings "googleSignIn not callable", "billing start failed; the game stays the demo", "Google Play isn't available right now." are the error paths. Expect no crash, with one condition: the `SDL_GetAndroidJNIEnv`/`SDL_GetAndroidActivity` compat must return our fake non-NULL values so the code does not take a null-handle path. Testable at runtime only.

## 6. Startup risks: what can stop the game before the first frame

| Gate | Evidence in the APK | Can it stop the first frame? |
| --- | --- | --- |
| PairIP licence wrapper | Java/DEX only: manifest uses `com.pairip.application.Application`; no PairIP or licence strings in the native libs. PairIP is Google Play's APK integrity protection (DEX protection), not a paid-licence check. | No: we do not run DEX; no effect on the native ELF. |
| Play Billing | `play_billing::poll/available/buy/restore/price/pending/busy/notice`; strings "Google Play isn't available right now.", "Checking that you own Sombie on Steam and on Google Play...", "Restore purchase"; DEX "billing start failed; the game stays the demo"; buy/restore come from Java buttons; product `full_game` | Unlikely. Game is designed to run as a demo when billing is unavailable ("the game stays the demo"). `play_billing::poll` may run at start for pending purchases; with our stub it should return unavailable and show the notice. Cannot be proven without running. |
| Google sign-in | UI strings "SIGN IN TO PLAY", "SIGN IN WITH GOOGLE", "##account_gate", "SOMBIE_SIGNIN_GATE", "Couldn't sign in. Sombie is an online game - check your internet connection.", "Sign in with Google again to delete this account."; method `googleSignIn(String,String)`; "googleSignIn not callable"; endpoints `/auth/google/id-token?playerId=`, `/auth/session?playerId=`, `/socket.io/?EIO=4&transport=websocket&playerId=`; DEX `GoogleSignInBridge` uses Credential Manager with `TYPE_GOOGLE_ID_TOKEN_CREDENTIAL` | **Most likely place where the game stops before the world.** No Credential Manager or Play Services on iOS, so no Google ID token. EULA/gate screens can still draw (before the world), but "SIGN IN TO PLAY" is probably not passable via Google. |
| Steam browser sign-in | Strings "Sign in with Steam on your PC or with Google on your phone: both open the same survivors.", "Sign in to Steam in your browser, then come back here.", "Finish the %s sign-in in your browser...", "Both logins go: your Google and your Steam sign-in.", `/auth/account-link/*`, `/signin.txt`; `SteamAuth` symbols (`_ZN9SteamAuth4initEv`, `get_ticket_hex`); **no Steam shared library in the APK** (only `SDL_OpenURL` imported) | Unknown from the APK. A browser-based Steam sign-in exists in the engine, but whether the Android build offers it and whether the server accepts it for the free Android build cannot be told from strings. Main thing to test in Step 4. |
| Network handshake | `ENetClient::init`, "[ENET] Connecting to %s:%u...", `ws://makapar.net:3009`, `ams/ash/sg.makapar.net:3009`, socket.io URL with `playerId`; reconnect UI "Connecting to server", "Connection lost", "Reconnecting - attempt %d of %d", "Server is restarting - reconnecting shortly...", "Unable to connect to ", "Authentication failed." | World needs the server, and the server needs `playerId` (from sign-in). Reconnect UI shows screens draw while disconnected, so the first frame does not need a successful handshake. Exact order of EULA/sign-in/network/world is not visible in static data. |
| EULA gate | `eula_gate_init`, `MainMenu::render_eula`, `settings_store::eula_accepted_version`, `save_eula_accepted`, `SOMBIE_ACCEPT_EULA`, `MainMenu::after_eula_screen` | Not a hard stop: fresh install shows the EULA screen; player accepts it (or `SOMBIE_ACCEPT_EULA`) before the menu. Still a drawn frame. |
| GPU init | `gpu backend attempt:`, `gpu step: %s`, "Vulkan did not start, so the game is running on OpenGL ES. Close the game completely and open it again to retry Vulkan.", backend tables in 3.4 | Hard stop if no backend works. Solved by the Metal interposers (3.5). |

Can be told: PairIP is DEX-only and does not run on iOS. Play Billing is a demo fallback, not a startup lock (strong evidence, not proof). The GPU path is forced to Vulkan then GLES and needs the Metal interposer. There is an account gate ("SIGN IN TO PLAY"), and Android Google sign-in uses Play Services, absent on iOS. There is an EULA gate on a fresh install. The game is online-only and has reconnect screens.

Cannot be told from the APK alone: exact order of blocking steps before the very first frame (EULA, sign-in gate, menu, network); whether the Android build offers the Steam browser sign-in and whether it works for the free Android build; what `SOMBIE_SIGNIN_GATE` does (looks like a test hook to force or skip the gate); whether `libmain.so` accepts a `playerId`/session token from another source. Need a runtime test with logs once loader and graphics work, or a look at the server's `/auth` responses.

Biggest risk found: the sign-in gate. Google sign-in cannot work on iOS as shipped (Play Services/Credential Manager), so unless the Steam browser sign-in path (or another account path) is accepted by the server for this build, the game will draw the gate screen but will not reach the world.

## 7. Order of work for Step 4 (riskiest first)

1. **ELF loader + bionic/C++ runtime shim on the device, with StikDebug.** Riskiest technical item: 651 imports, struct-layout families (`pthread_*`, `stat`/`dirent`, `FILE`/`__sF`) and the `__ndk1` C++ ABI. Also proves the free-Apple-ID + StikDebug setup (executable memory for the mapped ELF, signing, launch from the home screen). Done when a tiny test `.so` maps and runs, then `libmain.so` maps, imports resolve, init arrays run, and the log shows the first `SDL_*`/`wgpu*` call. First try `libc++_shared.so` from the APK as C++ runtime; fall back to building libc++ for iOS with `__ndk1`.
2. **Sign-in gate investigation (in parallel, on paper and with server probes).** Product risk, possibly a project stopper. Read the gate strings and `/auth/...` endpoints, see which buttons the gate offers on Android with the game running under the loader, test whether browser Steam sign-in works for the free Android build (server on `makapar.net:3009`). Done with a clear answer: either an iOS-usable path (browser flow + `SDL_OpenURL` -> our launch URL handling -> `nativeOnDeepLink`) or the statement that the world cannot be entered.
3. **wgpu Metal path.** Link official wgpu-native 29.0.1.1 iOS; add the two interposers (`wgpuCreateInstance` backends -> Metal; `wgpuInstanceCreateSurface` sType 8 -> sType 4 with our `CAMetalLayer`); our `ANativeWindow` window object and the `"SDL.window.android.window"` property override. Done when instance, adapter, device and surface exist and the game's renderer clears/presents a frame.
4. **SDL 3.2.14 iOS build + 5 Android-only compat calls + fake `JNIEnv`/activity + `SDL_main` launch.** Done when all 107 SDL imports resolve at load, the window opens in the right size/orientation, touch events arrive, and init does not stop at a missing method.
5. **Audio shim** (AAudio/OpenSL via our `dlopen`/`dlsym` over AVAudioSession/AVAudioEngine). Silent sink first, then real output and capture. Not needed for the first frame.
6. **Java bridge stubs and the iOS launcher** (billing unavailable, review no-op, quit, restart false, IME text, `lastExitReason`), plus the sign-in solution from item 2. Done when the gate can be passed (or is proven impassable) and the menu responds.
7. **Assets and packaging**: copy `assets/` (about 286 MB) and shaders into the app bundle, storage path to `Documents`, fix app size, sign with the free Apple ID, re-sign every 7 days, write launch notes for the phone (StikDebug on, start from StikDebug or with the debugger attached as needed).

Not needed: Java/DEX, PairIP, Play Billing SDK, Google Play services, Vulkan, MoltenVK (Metal route), OpenGL ES, Android OpenSL/AAudio, the APK's `libSDL3.so`/`libwgpu_native.so`.

## Open questions for Step 4 (research or runtime test)

- Does the Android build offer the Steam browser sign-in, and does the server accept it for this build?
- What does `SOMBIE_SIGNIN_GATE` do? Is there an account path other than Google/Steam?
- Does `libmain.so` compare `SDL_GetCurrentVideoDriver()` with `"android"`?
- Which `SDL_GetAndroidSDKVersion()` value does the game expect? Which permission does `SDL_RequestAndroidPermission()` ask for?
- Which code uses `fork`, `execvp`, `popen`, `system`?
- Does `play_billing::poll` run at startup, and what shows when the bridge returns "unavailable"?
- Can the loader run the APK's `libc++_shared.so` (exceptions, init arrays) without a Mach-O runtime conflict?
- Which surface format/present mode does the renderer pick on `WGPUSurfaceSourceMetalLayer`? (check capabilities log)
- SDL 3.2.14 iOS build: confirm the 102/107 exports and the `SDL_main` call path.

## Appendix: full undefined-symbol lists

Unique names (`Ndx = UND`) from `readelf --dyn-syms`, grouped by the library that provides them. Counts in the headings.

