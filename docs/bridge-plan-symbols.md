# Bridge plan appendix: full undefined-symbol lists

Part of [bridge-plan.md](bridge-plan.md). Unique names (`Ndx = UND`) from `readelf --dyn-syms`, grouped by the library that provides them. Counts in the headings.

## libmain.so

### libmain.so / libc++_shared.so (208)

```
_ZNKSt13runtime_error4whatEv, _ZNKSt6__ndk112basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEE4findEcm,
_ZNKSt6__ndk112basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEE5rfindEcm,
_ZNKSt6__ndk112basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEE7compareEmmPKc,
_ZNKSt6__ndk115basic_stringbufIcNS_11char_traitsIcEENS_9allocatorIcEEE3strEv,
_ZNKSt6__ndk119__shared_weak_count13__get_deleterERKSt9type_info,
_ZNKSt6__ndk14__fs10filesystem18directory_iterator13__dereferenceEv,
_ZNKSt6__ndk14__fs10filesystem4path10__filenameEv, _ZNKSt6__ndk14__fs10filesystem4path11__extensionEv,
_ZNKSt6__ndk14__fs10filesystem4path16lexically_normalEv,
_ZNKSt6__ndk14__fs10filesystem4path9__compareENS_17basic_string_viewIcNS_11char_traitsIcEEEE,
_ZNKSt6__ndk16locale9use_facetERNS0_2idE, _ZNKSt6__ndk18ios_base6getlocEv, _ZNKSt9exception4whatEv,
_ZNSt11logic_errorC2EPKc, _ZNSt12length_errorD1Ev, _ZNSt12out_of_rangeD1Ev, _ZNSt13exception_ptrC1ERKS_,
_ZNSt13exception_ptrD1Ev, _ZNSt13runtime_errorC1EPKc, _ZNSt13runtime_errorC1ERKS_, _ZNSt13runtime_errorC2EPKc,
_ZNSt13runtime_errorD1Ev, _ZNSt13runtime_errorD2Ev, _ZNSt20bad_array_new_lengthC1Ev,
_ZNSt20bad_array_new_lengthD1Ev, _ZNSt6__ndk111__call_onceERVmPvPFvS2_E,
_ZNSt6__ndk111this_thread9sleep_forERKNS_6chrono8durationIxNS_5ratioILl1ELl1000000000EEEEE,
_ZNSt6__ndk112__next_primeEm, _ZNSt6__ndk112bad_weak_ptrD1Ev,
_ZNSt6__ndk112basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEE5eraseEmm,
_ZNSt6__ndk112basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEE6appendEPKc,
_ZNSt6__ndk112basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEE6appendEPKcm,
_ZNSt6__ndk112basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEE6appendEmc,
_ZNSt6__ndk112basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEE6assignEPKc,
_ZNSt6__ndk112basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEE6assignEmc,
_ZNSt6__ndk112basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEE6insertENS_11__wrap_iterIPKcEEc,
_ZNSt6__ndk112basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEE6insertEmPKc,
_ZNSt6__ndk112basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEE6insertEmPKcm,
_ZNSt6__ndk112basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEE6insertEmmc,
_ZNSt6__ndk112basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEE6resizeEmc,
_ZNSt6__ndk112basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEE7replaceEmmPKcm,
_ZNSt6__ndk112basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEE7reserveEm,
_ZNSt6__ndk112basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEE9__grow_byEmmmmmm,
_ZNSt6__ndk112basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEE9push_backEc,
_ZNSt6__ndk112basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEED2Ev,
_ZNSt6__ndk112basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEEaSERKS5_,
_ZNSt6__ndk112future_errorC1ENS_10error_codeE, _ZNSt6__ndk112future_errorD1Ev,
_ZNSt6__ndk113basic_filebufIcNS_11char_traitsIcEEE4openEPKcj,
_ZNSt6__ndk113basic_filebufIcNS_11char_traitsIcEEE5closeEv,
_ZNSt6__ndk113basic_filebufIcNS_11char_traitsIcEEEC1Ev,
_ZNSt6__ndk113basic_filebufIcNS_11char_traitsIcEEED1Ev,
_ZNSt6__ndk113basic_istreamIcNS_11char_traitsIcEEE4readEPcl,
_ZNSt6__ndk113basic_istreamIcNS_11char_traitsIcEEE5seekgENS_4fposI9mbstate_tEE,
_ZNSt6__ndk113basic_istreamIcNS_11char_traitsIcEEE5seekgExNS_8ios_base7seekdirE,
_ZNSt6__ndk113basic_istreamIcNS_11char_traitsIcEEE5tellgEv,
_ZNSt6__ndk113basic_istreamIcNS_11char_traitsIcEEE6sentryC1ERS3_b,
_ZNSt6__ndk113basic_istreamIcNS_11char_traitsIcEEED2Ev,
_ZNSt6__ndk113basic_istreamIcNS_11char_traitsIcEEErsERf,
_ZNSt6__ndk113basic_istreamIcNS_11char_traitsIcEEErsERi,
_ZNSt6__ndk113basic_istreamIcNS_11char_traitsIcEEErsERl,
_ZNSt6__ndk113basic_istreamIcNS_11char_traitsIcEEErsERm,
_ZNSt6__ndk113basic_ostreamIcNS_11char_traitsIcEEE3putEc,
_ZNSt6__ndk113basic_ostreamIcNS_11char_traitsIcEEE5flushEv,
_ZNSt6__ndk113basic_ostreamIcNS_11char_traitsIcEEE5writeEPKcl,
_ZNSt6__ndk113basic_ostreamIcNS_11char_traitsIcEEE6sentryC1ERS3_,
_ZNSt6__ndk113basic_ostreamIcNS_11char_traitsIcEEE6sentryD1Ev,
_ZNSt6__ndk113basic_ostreamIcNS_11char_traitsIcEEED2Ev,
_ZNSt6__ndk113basic_ostreamIcNS_11char_traitsIcEEElsEPNS_15basic_streambufIcS2_EE,
_ZNSt6__ndk113basic_ostreamIcNS_11char_traitsIcEEElsEi,
_ZNSt6__ndk113basic_ostreamIcNS_11char_traitsIcEEElsEm,
_ZNSt6__ndk113basic_ostreamIcNS_11char_traitsIcEEElsEt,
_ZNSt6__ndk113random_deviceC2ERKNS_12basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEEE,
_ZNSt6__ndk113random_deviceD1Ev, _ZNSt6__ndk113random_deviceclEv, _ZNSt6__ndk114__shared_countD2Ev,
_ZNSt6__ndk114basic_iostreamIcNS_11char_traitsIcEEED2Ev, _ZNSt6__ndk115__thread_structC1Ev,
_ZNSt6__ndk115__thread_structD1Ev, _ZNSt6__ndk115basic_streambufIcNS_11char_traitsIcEEEC2Ev,
_ZNSt6__ndk115basic_streambufIcNS_11char_traitsIcEEED2Ev, _ZNSt6__ndk115future_categoryEv,
_ZNSt6__ndk115recursive_mutex4lockEv, _ZNSt6__ndk115recursive_mutex6unlockEv,
_ZNSt6__ndk115recursive_mutexC1Ev, _ZNSt6__ndk115recursive_mutexD1Ev, _ZNSt6__ndk115system_categoryEv,
_ZNSt6__ndk116generic_categoryEv, _ZNSt6__ndk117__assoc_sub_state10__sub_waitERNS_11unique_lockINS_5mutexEEE,
_ZNSt6__ndk117__assoc_sub_state13set_exceptionESt13exception_ptr, _ZNSt6__ndk117__assoc_sub_state4waitEv,
_ZNSt6__ndk118condition_variable10notify_allEv, _ZNSt6__ndk118condition_variable10notify_oneEv,
_ZNSt6__ndk118condition_variable15__do_timed_waitERNS_11unique_lockINS_5mutexEEENS_6chrono10time_pointINS5_12system_clockENS5_8durationIxNS_5ratioILl1ELl1000000000EEEEEEE,
_ZNSt6__ndk118condition_variable4waitERNS_11unique_lockINS_5mutexEEE, _ZNSt6__ndk118condition_variableD1Ev,
_ZNSt6__ndk119__shared_mutex_base11lock_sharedEv, _ZNSt6__ndk119__shared_mutex_base13unlock_sharedEv,
_ZNSt6__ndk119__shared_mutex_base4lockEv, _ZNSt6__ndk119__shared_mutex_base6unlockEv,
_ZNSt6__ndk119__shared_mutex_baseC1Ev, _ZNSt6__ndk119__shared_weak_count14__release_weakEv,
_ZNSt6__ndk119__shared_weak_count4lockEv, _ZNSt6__ndk119__shared_weak_countD2Ev,
_ZNSt6__ndk119__thread_local_dataEv, _ZNSt6__ndk120__throw_system_errorEiPKc,
_ZNSt6__ndk122__libcpp_verbose_abortEPKcz,
_ZNSt6__ndk14__fs10filesystem10__absoluteERKNS1_4pathEPNS_10error_codeE,
_ZNSt6__ndk14__fs10filesystem11__file_sizeERKNS1_4pathEPNS_10error_codeE,
_ZNSt6__ndk14__fs10filesystem17__last_write_timeERKNS1_4pathEPNS_10error_codeE,
_ZNSt6__ndk14__fs10filesystem18directory_iterator11__incrementEPNS_10error_codeE,
_ZNSt6__ndk14__fs10filesystem18directory_iteratorC2ERKNS1_4pathEPNS_10error_codeENS1_17directory_optionsE,
_ZNSt6__ndk14__fs10filesystem20__create_directoriesERKNS1_4pathEPNS_10error_codeE,
_ZNSt6__ndk14__fs10filesystem8__removeERKNS1_4pathEPNS_10error_codeE,
_ZNSt6__ndk14__fs10filesystem8__renameERKNS1_4pathES4_PNS_10error_codeE,
_ZNSt6__ndk14__fs10filesystem8__statusERKNS1_4pathEPNS_10error_codeE,
_ZNSt6__ndk14stoiERKNS_12basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEEEPmi, _ZNSt6__ndk15ctypeIcE2idE,
_ZNSt6__ndk15mutex4lockEv, _ZNSt6__ndk15mutex6unlockEv, _ZNSt6__ndk15mutex8try_lockEv, _ZNSt6__ndk15mutexD1Ev,
_ZNSt6__ndk15stollERKNS_12basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEEEPmi,
_ZNSt6__ndk16__sortIRNS_6__lessIffEEPfEEvT0_S5_T_, _ZNSt6__ndk16__sortIRNS_6__lessIllEEPlEEvT0_S5_T_,
_ZNSt6__ndk16chrono12steady_clock3nowEv, _ZNSt6__ndk16chrono12system_clock3nowEv, _ZNSt6__ndk16localeC1ERKS0_,
_ZNSt6__ndk16localeC1Ev, _ZNSt6__ndk16localeD1Ev, _ZNSt6__ndk16localeaSERKS0_,
_ZNSt6__ndk16thread20hardware_concurrencyEv, _ZNSt6__ndk16thread4joinEv, _ZNSt6__ndk16thread6detachEv,
_ZNSt6__ndk16threadD1Ev, _ZNSt6__ndk18ios_base33__set_badbit_and_consider_rethrowEv,
_ZNSt6__ndk18ios_base4initEPv, _ZNSt6__ndk18ios_base5clearEj, _ZNSt6__ndk18numpunctIcE2idE,
_ZNSt6__ndk18to_charsEPcS0_d, _ZNSt6__ndk18to_charsEPcS0_dNS_12chars_formatE,
_ZNSt6__ndk18to_charsEPcS0_dNS_12chars_formatEi, _ZNSt6__ndk18to_charsEPcS0_e,
_ZNSt6__ndk18to_charsEPcS0_eNS_12chars_formatE, _ZNSt6__ndk18to_charsEPcS0_eNS_12chars_formatEi,
_ZNSt6__ndk18to_charsEPcS0_f, _ZNSt6__ndk18to_charsEPcS0_fNS_12chars_formatE,
_ZNSt6__ndk18to_charsEPcS0_fNS_12chars_formatEi, _ZNSt6__ndk19basic_iosIcNS_11char_traitsIcEEED2Ev,
_ZNSt6__ndk19to_stringEf, _ZNSt6__ndk19to_stringEi, _ZNSt6__ndk19to_stringEj, _ZNSt6__ndk19to_stringEl,
_ZNSt6__ndk19to_stringEm, _ZNSt6__ndk19to_stringEx,
_ZNSt6__ndk1plIcNS_11char_traitsIcEENS_9allocatorIcEEEENS_12basic_stringIT_T0_T1_EEPKS6_RKS9_,
_ZNSt9exceptionD2Ev, _ZSt17current_exceptionv, _ZSt17rethrow_exceptionSt13exception_ptr, _ZSt7nothrow,
_ZSt9terminatev, _ZTINSt6__ndk112bad_weak_ptrE, _ZTINSt6__ndk112future_errorE,
_ZTINSt6__ndk117__assoc_sub_stateE, _ZTINSt6__ndk119__shared_weak_countE, _ZTISt12length_error,
_ZTISt12out_of_range, _ZTISt13runtime_error, _ZTISt20bad_array_new_length, _ZTISt9exception,
_ZTTNSt6__ndk114basic_ifstreamIcNS_11char_traitsIcEEEE,
_ZTTNSt6__ndk114basic_ofstreamIcNS_11char_traitsIcEEEE,
_ZTTNSt6__ndk118basic_stringstreamIcNS_11char_traitsIcEENS_9allocatorIcEEEE,
_ZTTNSt6__ndk119basic_istringstreamIcNS_11char_traitsIcEENS_9allocatorIcEEEE,
_ZTTNSt6__ndk119basic_ostringstreamIcNS_11char_traitsIcEENS_9allocatorIcEEEE,
_ZTVN10__cxxabiv117__class_type_infoE, _ZTVN10__cxxabiv119__pointer_type_infoE,
_ZTVN10__cxxabiv120__function_type_infoE, _ZTVN10__cxxabiv120__si_class_type_infoE,
_ZTVNSt6__ndk112bad_weak_ptrE, _ZTVNSt6__ndk114basic_ifstreamIcNS_11char_traitsIcEEEE,
_ZTVNSt6__ndk114basic_ofstreamIcNS_11char_traitsIcEEEE,
_ZTVNSt6__ndk115basic_stringbufIcNS_11char_traitsIcEENS_9allocatorIcEEEE, _ZTVNSt6__ndk117__assoc_sub_stateE,
_ZTVNSt6__ndk118basic_stringstreamIcNS_11char_traitsIcEENS_9allocatorIcEEEE,
_ZTVNSt6__ndk119basic_istringstreamIcNS_11char_traitsIcEENS_9allocatorIcEEEE,
_ZTVNSt6__ndk119basic_ostringstreamIcNS_11char_traitsIcEENS_9allocatorIcEEEE, _ZTVSt12length_error,
_ZTVSt12out_of_range, _ZdaPv, _ZdlPv, _ZdlPvSt11align_val_t, _Znam, _Znwm, _ZnwmRKSt9nothrow_t,
_ZnwmSt11align_val_t, __cxa_allocate_exception, __cxa_begin_catch, __cxa_end_catch, __cxa_free_exception,
__cxa_guard_abort, __cxa_guard_acquire, __cxa_guard_release, __cxa_pure_virtual, __cxa_rethrow, __cxa_throw,
__gxx_personality_v0
```

### libmain.so / libc.so (176)

```
_Exit, __cxa_atexit, __cxa_finalize, __emutls_get_address, __errno, __fread_chk, __fwrite_chk, __memcpy_chk,
__memset_chk, __register_atfork, __sF, __stack_chk_fail, __strchr_chk, __strlen_chk, __system_property_get,
__vsnprintf_chk, __write_chk, _exit, abort, accept, atof, atoi, atol, atoll, bind, calloc, close, closedir,
connect, difftime, dup2, execvp, exit, fclose, fcntl, feof, ferror, fflush, fgetc, fgets, fileno, fopen, fork,
fprintf, fputc, fputs, fread, free, freeaddrinfo, fscanf, fseek, fstat, fsync, ftell, fwrite, gai_strerror,
getaddrinfo, getauxval, getenv, getnameinfo, getpid, getsockname, getsockopt, gettid, gettimeofday, getuid,
gmtime_r, inet_ntop, inet_pton, kill, listen, localeconv, localtime, localtime_r, malloc, memchr, memcmp,
memcpy, memmove, memset, mkdir, mkstemp, mktime, open, opendir, pclose, pipe, poll, popen, posix_memalign,
prctl, printf, pthread_attr_destroy, pthread_attr_getschedparam, pthread_attr_getstack, pthread_attr_init,
pthread_attr_setschedparam, pthread_attr_setschedpolicy, pthread_attr_setstacksize, pthread_cond_destroy,
pthread_cond_init, pthread_cond_signal, pthread_cond_wait, pthread_create, pthread_detach, pthread_getattr_np,
pthread_join, pthread_mutex_destroy, pthread_mutex_init, pthread_mutex_lock, pthread_mutex_unlock,
pthread_rwlock_rdlock, pthread_rwlock_unlock, pthread_rwlock_wrlock, pthread_self, pthread_setname_np,
pthread_setspecific, putchar, puts, qsort, raise, rand, read, readdir, realloc, recvfrom, recvmsg, remove,
rename, sched_get_priority_max, sched_get_priority_min, sched_getscheduler, sched_yield, select, sendmsg,
sendto, setenv, setsockopt, setvbuf, shutdown, sigaction, sigemptyset, signal, socket, sscanf, stat, stderr,
stdout, strcasecmp, strchr, strcmp, strerror, strftime, strlen, strncmp, strncpy, strstr, strtod, strtof,
strtol, strtoll, strtoul, strtoull, syscall, sysconf, system, time, timegm, ungetc, unlink, usleep, vsnprintf,
waitpid, wcsrtombs, wmemchr, write
```

### libmain.so / libSDL3.so (107)

```
SDL_AddEventWatch, SDL_CaptureMouse, SDL_CloseGamepad, SDL_CloseHaptic, SDL_CloseIO, SDL_CreateColorCursor,
SDL_CreateProperties, SDL_CreateSurfaceFrom, SDL_CreateSystemCursor, SDL_CreateWindow, SDL_Delay, SDL_DelayNS,
SDL_DelayPrecise, SDL_DestroyCursor, SDL_DestroyProperties, SDL_DestroySurface, SDL_DestroyWindow,
SDL_GetAndroidActivity, SDL_GetAndroidInternalStoragePath, SDL_GetAndroidJNIEnv, SDL_GetAndroidSDKVersion,
SDL_GetClipboardText, SDL_GetCurrentDisplayMode, SDL_GetCurrentVideoDriver, SDL_GetDefaultCursor,
SDL_GetDisplayForWindow, SDL_GetError, SDL_GetGamepadAxis, SDL_GetGamepadButton, SDL_GetGamepadButtonLabel,
SDL_GetGamepadID, SDL_GetGamepadName, SDL_GetGamepadStringForButton, SDL_GetGamepadType, SDL_GetGamepads,
SDL_GetGlobalMouseState, SDL_GetHaptics, SDL_GetIOSize, SDL_GetKeyFromScancode, SDL_GetKeyboardFocus,
SDL_GetKeyboardState, SDL_GetMouseFocus, SDL_GetMouseState, SDL_GetPerformanceCounter,
SDL_GetPerformanceFrequency, SDL_GetPointerProperty, SDL_GetPrimaryDisplay, SDL_GetRelativeMouseState,
SDL_GetScancodeFromName, SDL_GetScancodeName, SDL_GetTicks, SDL_GetTicksNS, SDL_GetUserFolder, SDL_GetVersion,
SDL_GetWindowDisplayScale, SDL_GetWindowFlags, SDL_GetWindowID, SDL_GetWindowPosition,
SDL_GetWindowProperties, SDL_GetWindowRelativeMouseMode, SDL_GetWindowSafeArea, SDL_GetWindowSize,
SDL_GetWindowSizeInPixels, SDL_GetWindows, SDL_HasClipboardText, SDL_HasKeyboard, SDL_HideCursor,
SDL_IOFromFile, SDL_Init, SDL_InitHapticRumble, SDL_InitSubSystem, SDL_LockProperties, SDL_Log,
SDL_OpenGamepad, SDL_OpenHaptic, SDL_OpenURL, SDL_PeepEvents, SDL_PlayHapticRumble, SDL_PollEvent,
SDL_PumpEvents, SDL_PushEvent, SDL_Quit, SDL_ReadIO, SDL_RequestAndroidPermission, SDL_RumbleGamepad,
SDL_ScreenKeyboardShown, SDL_SetBooleanProperty, SDL_SetClipboardText, SDL_SetCursor, SDL_SetHint,
SDL_SetNumberProperty, SDL_SetTextInputArea, SDL_SetWindowFullscreen, SDL_SetWindowRelativeMouseMode,
SDL_SetWindowSize, SDL_ShowCursor, SDL_StartTextInput, SDL_StartTextInputWithProperties, SDL_StopTextInput,
SDL_TextInputActive, SDL_UnlockProperties, SDL_WarpMouseInWindow, SDL_atan2f, SDL_free, SDL_getenv,
SDL_lroundf, SDL_powf
```

### libmain.so / libwgpu_native.so (106)

```
wgpuAdapterGetInfo, wgpuAdapterGetLimits, wgpuAdapterHasFeature, wgpuAdapterInfoFreeMembers,
wgpuAdapterRelease, wgpuAdapterRequestDevice, wgpuBindGroupAddRef, wgpuBindGroupLayoutRelease,
wgpuBindGroupRelease, wgpuBufferAddRef, wgpuBufferDestroy, wgpuBufferGetConstMappedRange, wgpuBufferGetSize,
wgpuBufferMapAsync, wgpuBufferRelease, wgpuBufferUnmap, wgpuCommandBufferRelease,
wgpuCommandEncoderBeginComputePass, wgpuCommandEncoderBeginRenderPass, wgpuCommandEncoderClearBuffer,
wgpuCommandEncoderCopyBufferToBuffer, wgpuCommandEncoderCopyTextureToBuffer,
wgpuCommandEncoderCopyTextureToTexture, wgpuCommandEncoderFinish, wgpuCommandEncoderPopDebugGroup,
wgpuCommandEncoderPushDebugGroup, wgpuCommandEncoderRelease, wgpuCommandEncoderResolveQuerySet,
wgpuComputePassEncoderDispatchWorkgroups, wgpuComputePassEncoderEnd, wgpuComputePassEncoderRelease,
wgpuComputePassEncoderSetBindGroup, wgpuComputePassEncoderSetPipeline, wgpuComputePipelineAddRef,
wgpuComputePipelineRelease, wgpuCreateInstance, wgpuDeviceCreateBindGroup, wgpuDeviceCreateBindGroupLayout,
wgpuDeviceCreateBuffer, wgpuDeviceCreateCommandEncoder, wgpuDeviceCreateComputePipeline,
wgpuDeviceCreatePipelineLayout, wgpuDeviceCreateQuerySet, wgpuDeviceCreateRenderPipeline,
wgpuDeviceCreateSampler, wgpuDeviceCreateShaderModule, wgpuDeviceCreateTexture, wgpuDeviceGetLimits,
wgpuDeviceGetPipelineCacheData, wgpuDeviceGetQueue, wgpuDeviceHasFeature, wgpuDevicePoll,
wgpuDevicePopErrorScope, wgpuDevicePushErrorScope, wgpuDeviceRelease, wgpuDeviceSetPipelineCacheData,
wgpuInstanceCreateSurface, wgpuInstanceProcessEvents, wgpuInstanceRelease, wgpuInstanceRequestAdapter,
wgpuPipelineLayoutRelease, wgpuQuerySetRelease, wgpuQueueGetTimestampPeriod, wgpuQueueOnSubmittedWorkDone,
wgpuQueueRelease, wgpuQueueSubmit, wgpuQueueWriteBuffer, wgpuQueueWriteTexture, wgpuRenderPassEncoderDraw,
wgpuRenderPassEncoderDrawIndexed, wgpuRenderPassEncoderEnd, wgpuRenderPassEncoderPopDebugGroup,
wgpuRenderPassEncoderPushDebugGroup, wgpuRenderPassEncoderRelease, wgpuRenderPassEncoderSetBindGroup,
wgpuRenderPassEncoderSetBlendConstant, wgpuRenderPassEncoderSetIndexBuffer, wgpuRenderPassEncoderSetPipeline,
wgpuRenderPassEncoderSetScissorRect, wgpuRenderPassEncoderSetVertexBuffer, wgpuRenderPassEncoderSetViewport,
wgpuRenderPipelineAddRef, wgpuRenderPipelineGetBindGroupLayout, wgpuRenderPipelineRelease, wgpuSamplerAddRef,
wgpuSamplerRelease, wgpuSetLogCallback, wgpuSetLogLevel, wgpuShaderModuleRelease,
wgpuSurfaceCapabilitiesFreeMembers, wgpuSurfaceConfigure, wgpuSurfaceGetCapabilities,
wgpuSurfaceGetCurrentTexture, wgpuSurfacePresent, wgpuSurfaceRelease, wgpuTextureAddRef,
wgpuTextureCreateView, wgpuTextureDestroy, wgpuTextureGetFormat, wgpuTextureGetHeight,
wgpuTextureGetMipLevelCount, wgpuTextureGetUsage, wgpuTextureGetWidth, wgpuTextureRelease,
wgpuTextureViewAddRef, wgpuTextureViewRelease
```

### libmain.so / libm.so (39)

```
acos, acosf, asin, asinf, asinh, atan, atan2, atan2f, atanf, cbrt, cbrtf, cos, cosf, exp, exp2, exp2f, expf,
fmod, fmodf, hypot, hypotf, ldexp, log, log10, log2, log2f, logf, nextafter, pow, powf, remainder, remainderf,
sin, sincos, sincosf, sinf, sinh, tanf, tanhf
```

### libmain.so / libz.so (7)

```
deflate, deflateEnd, deflateInit2_, inflate, inflateEnd, inflateInit2_, inflateInit_
```

### libmain.so / libdl.so (4)

```
dl_iterate_phdr, dladdr, dlopen, dlsym
```

### libmain.so / libandroid.so (3)

```
ANativeWindow_acquire, ANativeWindow_release, ANativeWindow_setBuffersGeometry
```

### libmain.so / liblog.so (1)

```
__android_log_write
```

## libwgpu_native.so

### libwgpu_native.so / libc.so (46)

```
__cxa_atexit, __cxa_finalize, __errno, __sF, abort, calloc, clock_gettime, close, fflush, fprintf, free,
fstat, fwrite, getcwd, getenv, getrandom, gettid, lseek64, malloc, memcmp, memcpy, memmove, memset, mmap,
munmap, open, poll, posix_memalign, pthread_getspecific, pthread_key_create, pthread_key_delete,
pthread_rwlock_rdlock, pthread_rwlock_unlock, pthread_rwlock_wrlock, pthread_setspecific, read, readlink,
realloc, realpath, sched_yield, stat, strerror_r, strlen, syscall, write, writev
```

### libwgpu_native.so / libm.so (33)

```
acos, acosf, asin, asinf, atan, atan2, atan2f, atanf, cos, cosf, cosh, coshf, exp, exp2, exp2f, expf, hypot,
log, log1p, log1pf, log2, log2f, logf, pow, powf, sin, sinf, sinh, sinhf, tan, tanf, tanh, tanhf
```

### libwgpu_native.so / libdl.so (5)

```
dl_iterate_phdr, dlclose, dlerror, dlopen, dlsym
```

### libwgpu_native.so / libandroid.so (1)

```
ANativeWindow_setBuffersGeometry
```

## libSDL3.so

### libSDL3.so / libc.so (138)

```
_Exit, __cxa_atexit, __cxa_finalize, __errno, __memcpy_chk, __memmove_chk, __register_atfork, __sF,
__stack_chk_fail, __system_property_get, abort, atof, atoi, calloc, clearerr, clock_gettime, close, closedir,
environ, fclose, fdatasync, fdopen, feholdexcept, ferror, fesetenv, fflush, fgets, fileno, fopen64, fprintf,
fread, free, fseeko64, fstat, ftello64, fwrite, getauxval, getcwd, getenv, getpid, gettimeofday, gmtime_r,
localtime_r, malloc, memcmp, memcpy, memmove, memset, mkdir, nanosleep, opendir, pthread_attr_init,
pthread_attr_setdetachstate, pthread_attr_setstacksize, pthread_cond_broadcast, pthread_cond_destroy,
pthread_cond_init, pthread_cond_signal, pthread_cond_timedwait, pthread_cond_wait, pthread_create,
pthread_detach, pthread_getschedparam, pthread_getspecific, pthread_join, pthread_key_create,
pthread_key_delete, pthread_mutex_destroy, pthread_mutex_init, pthread_mutex_lock, pthread_mutex_trylock,
pthread_mutex_unlock, pthread_mutexattr_init, pthread_mutexattr_settype, pthread_once, pthread_rwlock_destroy,
pthread_rwlock_init, pthread_rwlock_rdlock, pthread_rwlock_tryrdlock, pthread_rwlock_trywrlock,
pthread_rwlock_unlock, pthread_rwlock_wrlock, pthread_self, pthread_setschedparam, pthread_setspecific,
pthread_sigmask, readdir, realloc, remove, rename, sched_get_priority_max, sched_get_priority_min,
sem_destroy, sem_getvalue, sem_init, sem_post, sem_timedwait, sem_trywait, sem_wait, setenv, sigaction,
sigaddset, sigemptyset, signal, stat, stderr, stdin, strchr, strcmp, strerror, strlcat, strlcpy, strlen,
strncmp, strnlen, strpbrk, strrchr, strstr, strtod, strtok_r, strtol, strtoll, strtoul, strtoull, syscall,
sysconf, unsetenv, vsnprintf, vsscanf, wcscmp, wcslcat, wcslcpy, wcslen, wcsncmp, wcsncpy, wcsnlen, wcsstr,
wcstol
```

### libSDL3.so / libGLESv2.so (GLES/EGL) (57)

```
glActiveTexture, glAttachShader, glBindAttribLocation, glBindBuffer, glBindFramebuffer, glBindTexture,
glBlendEquationSeparate, glBlendFuncSeparate, glBufferData, glBufferSubData, glCheckFramebufferStatus,
glClear, glClearColor, glCompileShader, glCreateProgram, glCreateShader, glDeleteBuffers,
glDeleteFramebuffers, glDeleteProgram, glDeleteShader, glDeleteTextures, glDisable,
glDisableVertexAttribArray, glDrawArrays, glEnable, glEnableVertexAttribArray, glFinish,
glFramebufferTexture2D, glGenBuffers, glGenFramebuffers, glGenTextures, glGetAttribLocation, glGetError,
glGetIntegerv, glGetProgramInfoLog, glGetProgramiv, glGetShaderInfoLog, glGetShaderiv, glGetString,
glGetUniformLocation, glLinkProgram, glPixelStorei, glReadPixels, glScissor, glShaderBinary, glShaderSource,
glTexImage2D, glTexParameteri, glTexSubImage2D, glUniform1i, glUniform3f, glUniform4f, glUniformMatrix3fv,
glUniformMatrix4fv, glUseProgram, glVertexAttribPointer, glViewport
```

### libSDL3.so / libandroid.so (31)

```
AAssetManager_fromJava, AAssetManager_open, AAsset_close, AAsset_getLength64, AAsset_read, AAsset_seek64,
AConfiguration_delete, AConfiguration_fromAssetManager, AConfiguration_getCountry, AConfiguration_getLanguage,
AConfiguration_new, ALooper_pollOnce, ALooper_prepare, ALooper_wake, ANativeWindow_fromSurface,
ANativeWindow_getFormat, ANativeWindow_getHeight, ANativeWindow_getWidth, ANativeWindow_release,
ANativeWindow_setBuffersGeometry, ASensorEventQueue_disableSensor, ASensorEventQueue_enableSensor,
ASensorEventQueue_getEvents, ASensorEventQueue_setEventRate, ASensorManager_createEventQueue,
ASensorManager_destroyEventQueue, ASensorManager_getInstance, ASensorManager_getSensorList,
ASensor_getMinDelay, ASensor_getName, ASensor_getType
```

### libSDL3.so / libm.so (28)

```
acos, acosf, asin, asinf, atan, atan2, atan2f, atanf, cos, cosf, exp, expf, fmod, fmodf, log, log10, log10f,
logf, modf, modff, pow, powf, scalbn, scalbnf, sin, sinf, tan, tanf
```

### libSDL3.so / libc++_shared.so (7)

```
_ZSt9terminatev, _ZdaPv, _ZdlPv, _Znam, _Znwm, __cxa_begin_catch, __gxx_personality_v0
```

### libSDL3.so / libOpenSLES.so (6)

```
SL_IID_ANDROIDSIMPLEBUFFERQUEUE, SL_IID_ENGINE, SL_IID_PLAY, SL_IID_RECORD, SL_IID_VOLUME, slCreateEngine
```

### libSDL3.so / libdl.so (5)

```
dl_iterate_phdr, dlclose, dlerror, dlopen, dlsym
```

### libSDL3.so / liblog.so (2)

```
__android_log_print, __android_log_write
```
