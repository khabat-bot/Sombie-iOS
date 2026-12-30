#define _GNU_SOURCE
#include "sombie_internal.h"
#include <pthread.h>
#include <unistd.h>
#include <errno.h>

#if defined(__APPLE__)
#include <AudioToolbox/AudioToolbox.h>
#endif

// Minimal AAudio implementation for miniaudio. Playback goes through
// AudioQueue on iOS; capture streams run a silent callback thread.

typedef struct AAudioStreamBuilder AAudioStreamBuilder;
typedef struct AAudioStream AAudioStream;
typedef int32_t (*AAudioStream_dataCallback)(AAudioStream *, void *, void *, int32_t);
typedef void (*AAudioStream_errorCallback)(AAudioStream *, void *, int32_t);

enum {
    SOMBIE_AAUDIO_DIRECTION_OUTPUT = 0,
    SOMBIE_AAUDIO_DIRECTION_INPUT = 1,
    SOMBIE_AAUDIO_FORMAT_INVALID = -1,
    SOMBIE_AAUDIO_FORMAT_UNSPECIFIED = 0,
    SOMBIE_AAUDIO_FORMAT_PCM_I16 = 1,
    SOMBIE_AAUDIO_FORMAT_PCM_FLOAT = 2,
    SOMBIE_AAUDIO_STREAM_STATE_UNINITIALIZED = 0,
    SOMBIE_AAUDIO_STREAM_STATE_UNKNOWN = 1,
    SOMBIE_AAUDIO_STREAM_STATE_OPEN = 2,
    SOMBIE_AAUDIO_STREAM_STATE_STARTING = 3,
    SOMBIE_AAUDIO_STREAM_STATE_STARTED = 4,
    SOMBIE_AAUDIO_STREAM_STATE_PAUSING = 5,
    SOMBIE_AAUDIO_STREAM_STATE_PAUSED = 6,
    SOMBIE_AAUDIO_STREAM_STATE_FLUSHING = 7,
    SOMBIE_AAUDIO_STREAM_STATE_FLUSHED = 8,
    SOMBIE_AAUDIO_STREAM_STATE_STOPPING = 9,
    SOMBIE_AAUDIO_STREAM_STATE_STOPPED = 10,
    SOMBIE_AAUDIO_STREAM_STATE_CLOSING = 11,
    SOMBIE_AAUDIO_STREAM_STATE_CLOSED = 12,
    SOMBIE_AAUDIO_STREAM_STATE_DISCONNECTED = 13,
};

struct AAudioStreamBuilder {
    int32_t deviceId;
    int32_t direction;
    int32_t sampleRate;
    int32_t channelCount;
    int32_t format;
    int32_t bufferCapacityInFrames;
    int32_t framesPerDataCallback;
    int32_t performanceMode;
    int32_t sharingMode;
    int32_t usage;
    int32_t contentType;
    int32_t inputPreset;
    int32_t allowedCapturePolicy;
    AAudioStream_dataCallback dataCallback;
    void *userData;
    AAudioStream_errorCallback errorCallback;
    void *errorUserData;
};

struct AAudioStream {
    AAudioStreamBuilder config;
    int32_t state;
    int running;
    int isInput;
    pthread_t thread;
    int threadStarted;
#if defined(__APPLE__)
    AudioQueueRef queue;
    AudioQueueBufferRef buffers[3];
    int bufferCount;
    int gotCallback;
#endif
};

static int32_t aaudio_ok(void) { return 0; }

int AAudio_createStreamBuilder(AAudioStreamBuilder **out) {
    if (!out) return -900;
    AAudioStreamBuilder *b = (AAudioStreamBuilder *)calloc(1, sizeof(*b));
    if (!b) return -901;
    b->sampleRate = 48000;
    b->channelCount = 2;
    b->format = SOMBIE_AAUDIO_FORMAT_PCM_FLOAT;
    b->direction = SOMBIE_AAUDIO_DIRECTION_OUTPUT;
    b->framesPerDataCallback = 0;
    *out = b;
    return aaudio_ok();
}

void AAudioStreamBuilder_delete(AAudioStreamBuilder *b) { free(b); }

AAudioStreamBuilder *AAudioStreamBuilder_setAllowedCapturePolicy(AAudioStreamBuilder *b, int32_t v) { if (b) b->allowedCapturePolicy = v; return b; }
AAudioStreamBuilder *AAudioStreamBuilder_setBufferCapacityInFrames(AAudioStreamBuilder *b, int32_t v) { if (b) b->bufferCapacityInFrames = v; return b; }
AAudioStreamBuilder *AAudioStreamBuilder_setChannelCount(AAudioStreamBuilder *b, int32_t v) { if (b) b->channelCount = v; return b; }
AAudioStreamBuilder *AAudioStreamBuilder_setContentType(AAudioStreamBuilder *b, int32_t v) { if (b) b->contentType = v; return b; }
AAudioStreamBuilder *AAudioStreamBuilder_setDataCallback(AAudioStreamBuilder *b, AAudioStream_dataCallback cb, void *userData) { if (b) { b->dataCallback = cb; b->userData = userData; } return b; }
AAudioStreamBuilder *AAudioStreamBuilder_setDeviceId(AAudioStreamBuilder *b, int32_t v) { if (b) b->deviceId = v; return b; }
AAudioStreamBuilder *AAudioStreamBuilder_setDirection(AAudioStreamBuilder *b, int32_t v) { if (b) b->direction = v; return b; }
AAudioStreamBuilder *AAudioStreamBuilder_setErrorCallback(AAudioStreamBuilder *b, AAudioStream_errorCallback cb, void *userData) { if (b) { b->errorCallback = cb; b->errorUserData = userData; } return b; }
AAudioStreamBuilder *AAudioStreamBuilder_setFormat(AAudioStreamBuilder *b, int32_t v) { if (b) b->format = v; return b; }
AAudioStreamBuilder *AAudioStreamBuilder_setFramesPerDataCallback(AAudioStreamBuilder *b, int32_t v) { if (b) b->framesPerDataCallback = v; return b; }
AAudioStreamBuilder *AAudioStreamBuilder_setInputPreset(AAudioStreamBuilder *b, int32_t v) { if (b) b->inputPreset = v; return b; }
AAudioStreamBuilder *AAudioStreamBuilder_setPerformanceMode(AAudioStreamBuilder *b, int32_t v) { if (b) b->performanceMode = v; return b; }
AAudioStreamBuilder *AAudioStreamBuilder_setSampleRate(AAudioStreamBuilder *b, int32_t v) { if (b) b->sampleRate = v; return b; }
AAudioStreamBuilder *AAudioStreamBuilder_setSharingMode(AAudioStreamBuilder *b, int32_t v) { if (b) b->sharingMode = v; return b; }
AAudioStreamBuilder *AAudioStreamBuilder_setUsage(AAudioStreamBuilder *b, int32_t v) { if (b) b->usage = v; return b; }

#if defined(__APPLE__)
static void aq_fill_buffer(AAudioStream *s, AudioQueueBufferRef buf) {
    int channels = s->config.channelCount > 0 ? s->config.channelCount : 2;
    int bytesPerSample = (s->config.format == SOMBIE_AAUDIO_FORMAT_PCM_I16) ? 2 : 4;
    int frames = s->config.framesPerDataCallback > 0 ? s->config.framesPerDataCallback : 192;
    int capacityFrames = (int)(buf->mAudioDataBytesCapacity / (unsigned)(channels * bytesPerSample));
    if (frames > capacityFrames) frames = capacityFrames;
    if (s->config.dataCallback) {
        memset(buf->mAudioData, 0, buf->mAudioDataBytesCapacity);
        s->config.dataCallback(s, s->config.userData, buf->mAudioData, frames);
        if (!s->gotCallback) {
            s->gotCallback = 1;
            sombie_log("[audio] first data callback frames=%d ch=%d format=%d",
                       frames, channels, s->config.format);
        }
    }
    buf->mAudioDataByteSize = (UInt32)(frames * channels * bytesPerSample);
}

static void aq_output_callback(void *userData, AudioQueueRef queue, AudioQueueBufferRef buf) {
    (void)queue;
    AAudioStream *s = (AAudioStream *)userData;
    if (!s || !s->running) return;
    aq_fill_buffer(s, buf);
    AudioQueueEnqueueBuffer(s->queue, buf, 0, NULL);
}
#endif

static void *silent_audio_thread(void *p) {
    AAudioStream *s = (AAudioStream *)p;
    int channels = s->config.channelCount > 0 ? s->config.channelCount : 2;
    int bytesPerSample = (s->config.format == SOMBIE_AAUDIO_FORMAT_PCM_I16) ? 2 : 4;
    int frames = s->config.framesPerDataCallback > 0 ? s->config.framesPerDataCallback : 192;
    uint8_t *buf = (uint8_t *)calloc((size_t)frames * (size_t)channels * (size_t)bytesPerSample, 1);
    if (!buf) return NULL;
    while (s->running) {
        if (s->config.dataCallback) s->config.dataCallback(s, s->config.userData, buf, frames);
        usleep(10000);
    }
    free(buf);
    return NULL;
}

int AAudioStreamBuilder_openStream(AAudioStreamBuilder *b, AAudioStream **out) {
    if (!b || !out) return -900;
    AAudioStream *s = (AAudioStream *)calloc(1, sizeof(*s));
    if (!s) return -901;
    s->config = *b;
    if (s->config.sampleRate <= 0) s->config.sampleRate = 48000;
    if (s->config.channelCount <= 0) s->config.channelCount = 2;
    if (s->config.format == SOMBIE_AAUDIO_FORMAT_UNSPECIFIED || s->config.format == SOMBIE_AAUDIO_FORMAT_INVALID)
        s->config.format = SOMBIE_AAUDIO_FORMAT_PCM_FLOAT;
    int requestedFrames = s->config.framesPerDataCallback;
    if (s->config.framesPerDataCallback < 480) s->config.framesPerDataCallback = 480;
    s->isInput = (s->config.direction == SOMBIE_AAUDIO_DIRECTION_INPUT);
    s->state = SOMBIE_AAUDIO_STREAM_STATE_OPEN;
    *out = s;
    sombie_log("[audio] open stream %s rate=%d ch=%d format=%d req_frames=%d frames=%d cb=%d callback=%d",
               s->isInput ? "input" : "output", s->config.sampleRate, s->config.channelCount,
               s->config.format, requestedFrames, s->config.framesPerDataCallback,
               s->config.bufferCapacityInFrames, s->config.dataCallback ? 1 : 0);
    return aaudio_ok();
}

int AAudioStream_requestStart(AAudioStream *s) {
    if (!s) return -900;
    if (s->running) return 0;
    s->running = 1;
    s->state = SOMBIE_AAUDIO_STREAM_STATE_STARTED;
#if defined(__APPLE__)
    if (!s->isInput) {
        sombie_ios_audio_session_activate();
        AudioStreamBasicDescription asbd;
        memset(&asbd, 0, sizeof(asbd));
        int bytesPerSample = (s->config.format == SOMBIE_AAUDIO_FORMAT_PCM_I16) ? 2 : 4;
        asbd.mSampleRate = s->config.sampleRate;
        asbd.mFormatID = kAudioFormatLinearPCM;
        if (s->config.format == SOMBIE_AAUDIO_FORMAT_PCM_I16)
            asbd.mFormatFlags = kLinearPCMFormatFlagIsSignedInteger | kLinearPCMFormatFlagIsPacked;
        else
            asbd.mFormatFlags = kLinearPCMFormatFlagIsFloat | kLinearPCMFormatFlagIsPacked;
        asbd.mBitsPerChannel = (UInt32)(bytesPerSample * 8);
        asbd.mChannelsPerFrame = (UInt32)s->config.channelCount;
        asbd.mFramesPerPacket = 1;
        asbd.mBytesPerFrame = (UInt32)(s->config.channelCount * bytesPerSample);
        asbd.mBytesPerPacket = asbd.mBytesPerFrame;
        OSStatus st = AudioQueueNewOutput(&asbd, aq_output_callback, s, NULL, NULL, 0, &s->queue);
        if (st == noErr) {
            int frames = s->config.framesPerDataCallback > 0 ? s->config.framesPerDataCallback : 192;
            UInt32 sz = (UInt32)(frames * s->config.channelCount * bytesPerSample);
            int made = 0;
            for (int i = 0; i < 3; i++) {
                if (AudioQueueAllocateBuffer(s->queue, sz, &s->buffers[i]) == noErr) {
                    memset(s->buffers[i]->mAudioData, 0, sz);
                    s->buffers[i]->mAudioDataByteSize = sz;
                    AudioQueueEnqueueBuffer(s->queue, s->buffers[i], 0, NULL);
                    made++;
                }
            }
            s->bufferCount = made;
            if (made > 0 && AudioQueueStart(s->queue, NULL) == noErr) {
                sombie_log("[audio] AudioQueue started (%d Hz, %d ch)", s->config.sampleRate, s->config.channelCount);
                return 0;
            }
            AudioQueueDispose(s->queue, true);
            s->queue = NULL;
        }
        sombie_log("[audio] AudioQueue start failed (%ld), using silent callback thread", (long)st);
    }
#endif
    if (pthread_create(&s->thread, NULL, silent_audio_thread, s) == 0) s->threadStarted = 1;
    else sombie_log("[audio] silent thread create failed");
    return 0;
}

int AAudioStream_requestStop(AAudioStream *s) {
    if (!s) return -900;
    s->state = SOMBIE_AAUDIO_STREAM_STATE_STOPPED;
    if (s->running) {
        s->running = 0;
#if defined(__APPLE__)
        if (s->queue) {
            AudioQueueStop(s->queue, true);
            AudioQueueDispose(s->queue, true);
            s->queue = NULL;
        }
#endif
        if (s->threadStarted) {
            pthread_join(s->thread, NULL);
            s->threadStarted = 0;
        }
    }
    return 0;
}

int AAudioStream_close(AAudioStream *s) {
    if (!s) return 0;
    AAudioStream_requestStop(s);
    free(s);
    return 0;
}

int32_t AAudioStream_getBufferCapacityInFrames(AAudioStream *s) { return s ? (s->config.bufferCapacityInFrames > 0 ? s->config.bufferCapacityInFrames : s->config.framesPerDataCallback * 4) : 0; }
int32_t AAudioStream_getChannelCount(AAudioStream *s) { return s ? s->config.channelCount : 0; }
int32_t AAudioStream_getFormat(AAudioStream *s) { return s ? s->config.format : 0; }
int32_t AAudioStream_getFramesPerBurst(AAudioStream *s) { return s ? (s->config.framesPerDataCallback > 0 ? s->config.framesPerDataCallback : 192) : 0; }
int32_t AAudioStream_getFramesPerDataCallback(AAudioStream *s) { return s ? s->config.framesPerDataCallback : 0; }
int32_t AAudioStream_getSampleRate(AAudioStream *s) { return s ? s->config.sampleRate : 0; }
int32_t AAudioStream_getState(AAudioStream *s) { return s ? s->state : 0; }
int32_t AAudioStream_waitForStateChange(AAudioStream *s, int32_t currentState, int32_t *nextState, int64_t timeoutNanos) {
    (void)timeoutNanos;
    if (nextState) *nextState = s ? s->state : 0;
    if (s && s->state == currentState) {
        // Give the game a short wait rather than blocking forever.
        usleep(1000);
        if (nextState) *nextState = s->state;
    }
    return 0;
}

// OpenSL ES stubs (only reached if miniaudio skips AAudio entirely).
typedef struct { int dummy; } sombie_sl_object;
int slCreateEngine(void **engine, int numOptions, const void *options, int numInterfaces, const void *interfaces, const void *required) {
    (void)numOptions; (void)options; (void)numInterfaces; (void)interfaces; (void)required;
    if (engine) *engine = NULL;
    sombie_log("[audio] slCreateEngine called (stub)");
    return -70000;
}

static char g_sl_iid_engine, g_sl_iid_play, g_sl_iid_record, g_sl_iid_volume, g_sl_iid_buffer_queue, g_sl_iid_outputmix, g_sl_iid_androidconfig, g_sl_iid_capabilities;

#define ASYM(ext, impl) { ext, (void *)(impl) }
typedef struct { const char *name; void *ptr; } audio_sym;
static const audio_sym g_audio_syms[] = {
    ASYM("AAudio_createStreamBuilder", AAudio_createStreamBuilder),
    ASYM("AAudioStreamBuilder_delete", AAudioStreamBuilder_delete),
    ASYM("AAudioStreamBuilder_openStream", AAudioStreamBuilder_openStream),
    ASYM("AAudioStreamBuilder_setAllowedCapturePolicy", AAudioStreamBuilder_setAllowedCapturePolicy),
    ASYM("AAudioStreamBuilder_setBufferCapacityInFrames", AAudioStreamBuilder_setBufferCapacityInFrames),
    ASYM("AAudioStreamBuilder_setChannelCount", AAudioStreamBuilder_setChannelCount),
    ASYM("AAudioStreamBuilder_setContentType", AAudioStreamBuilder_setContentType),
    ASYM("AAudioStreamBuilder_setDataCallback", AAudioStreamBuilder_setDataCallback),
    ASYM("AAudioStreamBuilder_setDeviceId", AAudioStreamBuilder_setDeviceId),
    ASYM("AAudioStreamBuilder_setDirection", AAudioStreamBuilder_setDirection),
    ASYM("AAudioStreamBuilder_setErrorCallback", AAudioStreamBuilder_setErrorCallback),
    ASYM("AAudioStreamBuilder_setFormat", AAudioStreamBuilder_setFormat),
    ASYM("AAudioStreamBuilder_setFramesPerDataCallback", AAudioStreamBuilder_setFramesPerDataCallback),
    ASYM("AAudioStreamBuilder_setInputPreset", AAudioStreamBuilder_setInputPreset),
    ASYM("AAudioStreamBuilder_setPerformanceMode", AAudioStreamBuilder_setPerformanceMode),
    ASYM("AAudioStreamBuilder_setSampleRate", AAudioStreamBuilder_setSampleRate),
    ASYM("AAudioStreamBuilder_setSharingMode", AAudioStreamBuilder_setSharingMode),
    ASYM("AAudioStreamBuilder_setUsage", AAudioStreamBuilder_setUsage),
    ASYM("AAudioStream_close", AAudioStream_close),
    ASYM("AAudioStream_getBufferCapacityInFrames", AAudioStream_getBufferCapacityInFrames),
    ASYM("AAudioStream_getChannelCount", AAudioStream_getChannelCount),
    ASYM("AAudioStream_getFormat", AAudioStream_getFormat),
    ASYM("AAudioStream_getFramesPerBurst", AAudioStream_getFramesPerBurst),
    ASYM("AAudioStream_getFramesPerDataCallback", AAudioStream_getFramesPerDataCallback),
    ASYM("AAudioStream_getSampleRate", AAudioStream_getSampleRate),
    ASYM("AAudioStream_getState", AAudioStream_getState),
    ASYM("AAudioStream_requestStart", AAudioStream_requestStart),
    ASYM("AAudioStream_requestStop", AAudioStream_requestStop),
    ASYM("AAudioStream_waitForStateChange", AAudioStream_waitForStateChange),
    ASYM("slCreateEngine", slCreateEngine),
    ASYM("SL_IID_ENGINE", &g_sl_iid_engine),
    ASYM("SL_IID_PLAY", &g_sl_iid_play),
    ASYM("SL_IID_RECORD", &g_sl_iid_record),
    ASYM("SL_IID_VOLUME", &g_sl_iid_volume),
    ASYM("SL_IID_ANDROIDSIMPLEBUFFERQUEUE", &g_sl_iid_buffer_queue),
    ASYM("SL_IID_OUTPUTMIX", &g_sl_iid_outputmix),
    ASYM("SL_IID_ANDROIDCONFIGURATION", &g_sl_iid_androidconfig),
    ASYM("SL_IID_AUDIOIODEVICECAPABILITIES", &g_sl_iid_capabilities),
};

void *sombie_audio_lookup(const char *name) {
    if (!name) return NULL;
    for (size_t i = 0; i < SOMBIE_ARRAY_LEN(g_audio_syms); i++)
        if (strcmp(g_audio_syms[i].name, name) == 0) return g_audio_syms[i].ptr;
    return NULL;
}
