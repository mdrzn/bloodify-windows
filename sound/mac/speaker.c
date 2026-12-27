// The speaker: a ring that Blood writes and Core Audio's callback reads, and the output unit around it.
//
// Three parties, and nobody waits for the callback or makes it wait:
// - the caller's thread writes samples and sets wishes (play, volume, flush), all of them atomics;
// - Core Audio's thread runs `render`, which only copies and multiplies: no lock, no memory, no Blood;
// - `queue`, one thing at a time, opens, starts and stops the unit. `step` there looks at the wishes
//   and at the Mac's devices and does what is due; news, wishes and a timer all just call it. While
//   `gate` is shut the callback touches nothing, and only then the queue may do its work.
//
// The unit is tied to one device and never follows the default by itself. So when headphones go
// away, nothing can sound from the loudspeakers before somebody asks for it.
#include "sound_mac.h"
#include <AudioToolbox/AudioToolbox.h>
#include <CoreAudio/CoreAudio.h>
#include <dispatch/dispatch.h>
#include <mach/mach_time.h>
#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define MS 1000000ull // in ns
// When another output becomes the default, it may be a choice, or the old one may be going away.
// Until this has passed the old one plays on, and if it goes in that time, that was why.
#define DOUBT (1000 * MS)
#define NAP (500 * MS)     // from the end of a pause's fade to letting the device sleep
#define TRY (100 * MS)     // between tries to start while macOS settles
#define TRIES (6000 * MS)  // how long to try
#define WATCH (500 * MS)   // a look at the device while it plays, in case no news came
#define DRAIN (1000 * MS)  // the longest wait for the last frames before a change of device

static mach_timebase_info_data_t timebase;

#include "../common/speaker_core.h"

static uint64_t to_ns(uint64_t ticks) REALTIME {
    return (uint64_t)((__uint128_t)ticks * timebase.numer / timebase.denom);
}

static uint64_t now_ns(void) { return to_ns(mach_absolute_time()); }

static OSStatus callback(void *context, AudioUnitRenderActionFlags *flags, const AudioTimeStamp *time, UInt32 bus,
                         UInt32 frames, AudioBufferList *list) REALTIME {
    (void)bus;
    struct sm_speaker *s = context;
    float *out = list->mBuffers[0].mData;
    // Either the queue sees `inside` and waits, or we see the gate shut.
    atomic_store(&s->inside, true);
    if (!atomic_load(&s->gate)) {
        atomic_store(&s->inside, false);
        memset(out, 0, (size_t)frames * 8);
        *flags |= kAudioUnitRenderAction_OutputIsSilence;
        return noErr;
    }
    uint64_t at = time->mFlags & kAudioTimeStampHostTimeValid ? time->mHostTime : mach_absolute_time();
    // When the unit resamples it may ask twice for one moment; the second piece comes after the first.
    if (at != s->stamp_seen) s->stamp_frames = 0;
    s->stamp_seen = at;
    uint64_t when = to_ns(at) + s->stamp_frames * 1000000000 / RATE;
    s->stamp_frames += frames;
    render(s, out, frames, when);
    if (atomic_load_explicit(&s->quiet, memory_order_relaxed) &&
        !atomic_load_explicit(&s->playing, memory_order_relaxed))
        *flags |= kAudioUnitRenderAction_OutputIsSilence;
    atomic_fetch_add_explicit(&s->beats, 1, memory_order_relaxed);
    atomic_store(&s->inside, false);
    return noErr;
}

// ---- The queue's side ----

static void step(struct sm_speaker *s);
static void end(struct sm_speaker *s);

#ifndef FAKE_QUEUE // the checks bring their own, with a clock that they set
static void soon(struct sm_speaker *s) {
    if (s->queue) dispatch_async(s->queue, ^{ step(s); });
}

// Calls `step` again after `ns`; a later call replaces it.
static void again(struct sm_speaker *s, uint64_t ns) {
    dispatch_source_set_timer(s->timer, dispatch_time(DISPATCH_TIME_NOW, (int64_t)ns), DISPATCH_TIME_FOREVER, ns / 10);
}

static void open_queue(struct sm_speaker *s) {
    s->queue = dispatch_queue_create("blood.sound.speaker", DISPATCH_QUEUE_SERIAL);
    s->timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, s->queue);
    dispatch_source_set_event_handler(s->timer, ^{ step(s); });
    dispatch_source_set_timer(s->timer, DISPATCH_TIME_FOREVER, DISPATCH_TIME_FOREVER, 0);
    dispatch_resume(s->timer);
}

static void close_queue(struct sm_speaker *s) {
    dispatch_sync(s->queue, ^{
        end(s);
        dispatch_source_cancel(s->timer);
    });
    dispatch_sync(s->queue, ^{}); // what was already waiting
    dispatch_release(s->timer);
    dispatch_release(s->queue);
}
#endif

static OSStatus get(AudioObjectID object, AudioObjectPropertySelector what, AudioObjectPropertyScope scope, void *out,
                    UInt32 size) {
    AudioObjectPropertyAddress a = {what, scope, kAudioObjectPropertyElementMain};
    return object ? AudioObjectGetPropertyData(object, &a, 0, NULL, &size, out) : kAudioHardwareBadObjectError;
}

static uint32_t get_u32(AudioObjectID object, AudioObjectPropertySelector what, AudioObjectPropertyScope scope) {
    UInt32 v = 0;
    return get(object, what, scope, &v, sizeof v) ? 0 : v;
}

static AudioDeviceID default_device(void) {
    return get_u32(kAudioObjectSystemObject, kAudioHardwarePropertyDefaultOutputDevice, kAudioObjectPropertyScopeGlobal);
}

// Whatever is wrong with asking it, a device that doesn't say it lives doesn't.
static bool is_there(AudioDeviceID device) {
    return get_u32(device, kAudioDevicePropertyDeviceIsAlive, kAudioObjectPropertyScopeGlobal) != 0;
}

static uint32_t source_of(AudioDeviceID device) {
    return get_u32(device, kAudioDevicePropertyDataSource, kAudioObjectPropertyScopeOutput);
}

static double rate_of(AudioDeviceID device) {
    double rate = 0;
    return get(device, kAudioDevicePropertyNominalSampleRate, kAudioObjectPropertyScopeGlobal, &rate, sizeof rate) ? 0 : rate;
}

static const AudioObjectPropertyAddress device_news[] = {
    {kAudioDevicePropertyNominalSampleRate, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain},
    {kAudioDevicePropertyDeviceIsAlive, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain},
    {kAudioDevicePropertyDataSource, kAudioObjectPropertyScopeOutput, kAudioObjectPropertyElementMain},
};
static const AudioObjectPropertyAddress system_news[] = {
    {kAudioHardwarePropertyDefaultOutputDevice, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain},
    {kAudioHardwarePropertyDevices, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain},
};

static void listen(struct sm_speaker *s, AudioObjectID object, bool on) {
    bool system = object == kAudioObjectSystemObject;
    const AudioObjectPropertyAddress *news = system ? system_news : device_news;
    size_t n = system ? 2 : 3;
    for (size_t i = 0; i < n; i++) {
        if (on) AudioObjectAddPropertyListenerBlock(object, &news[i], s->queue, s->listener);
        else AudioObjectRemovePropertyListenerBlock(object, &news[i], s->queue, s->listener);
    }
}

// Reads what `heard` needs. The callback's time is when its first frame reaches the device; behind
// that lie the device's own delay, its stream's and the unit's resampler.
static void measure(struct sm_speaker *s) {
    uint64_t frames = get_u32(s->device, kAudioDevicePropertyLatency, kAudioObjectPropertyScopeOutput);
    AudioStreamID streams[16];
    UInt32 size = sizeof streams;
    AudioObjectPropertyAddress a = {kAudioDevicePropertyStreams, kAudioObjectPropertyScopeOutput,
                                    kAudioObjectPropertyElementMain};
    if (!AudioObjectGetPropertyData(s->device, &a, 0, NULL, &size, streams) && size >= sizeof streams[0])
        frames += get_u32(streams[0], kAudioStreamPropertyLatency, kAudioObjectPropertyScopeGlobal);
    Float64 unit = 0;
    size = sizeof unit;
    if (s->unit) AudioUnitGetProperty(s->unit, kAudioUnitProperty_Latency, kAudioUnitScope_Global, 0, &unit, &size);
    s->latency = (uint64_t)(((s->device_rate > 0 ? (double)frames / s->device_rate : 0) + unit) * 1e9);
}

// After this no callback touches anything, whatever the device still does.
static void shut(struct sm_speaker *s) {
    atomic_store(&s->gate, false);
    for (int i = 0; i < 200 && atomic_load(&s->inside); i++) usleep(500);
}

// Lets go of the device. What it was given and never played will be played again.
static void drop_unit(struct sm_speaker *s, uint64_t heard) {
    shut(s);
    go_back(s, heard);
    // Of a device that is gone all of this may fail, and that's all right.
    if (s->unit) {
        AudioOutputUnitStop(s->unit);
        AudioUnitUninitialize(s->unit);
        AudioComponentInstanceDispose(s->unit);
    }
    if (s->device) listen(s, s->device, false);
    s->unit = NULL;
    s->device = 0;
    s->running = s->hold = false;
    s->doubt_since = 0;
}

static OSStatus set_up_unit(struct sm_speaker *s, OSType kind, AudioDeviceID device) {
    AudioComponentDescription d = {kAudioUnitType_Output, kind, kAudioUnitManufacturer_Apple, 0, 0};
    AudioComponent c = AudioComponentFindNext(NULL, &d);
    if (!c) return kAudioUnitErr_FailedInitialization;
    OSStatus e = AudioComponentInstanceNew(c, &s->unit);
    AudioStreamBasicDescription ours = {
        .mSampleRate = RATE, .mFormatID = kAudioFormatLinearPCM, .mFormatFlags = kAudioFormatFlagsNativeFloatPacked,
        .mBytesPerPacket = 8, .mFramesPerPacket = 1, .mBytesPerFrame = 8, .mChannelsPerFrame = 2, .mBitsPerChannel = 32,
    };
    AURenderCallbackStruct call = {callback, s};
    if (!e && device)
        e = AudioUnitSetProperty(s->unit, kAudioOutputUnitProperty_CurrentDevice, kAudioUnitScope_Global, 0, &device, sizeof device);
    if (!e) e = AudioUnitSetProperty(s->unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &ours, sizeof ours);
    if (!e) e = AudioUnitSetProperty(s->unit, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &call, sizeof call);
    return e;
}

static OSStatus open_unit(struct sm_speaker *s, AudioDeviceID device) {
    if (!is_there(device)) return kAudioHardwareBadObjectError;
    s->device = device;
    listen(s, device, true);
    s->device_rate = rate_of(device);
    s->source = source_of(device);
    OSStatus e = set_up_unit(s, kAudioUnitSubType_HALOutput, device);
    if (!e) e = AudioUnitInitialize(s->unit);
    if (!e) measure(s);
    return e;
}

static OSStatus start(struct sm_speaker *s) {
    s->started_beats = s->beats;
    atomic_store(&s->gate, true);
    OSStatus e = AudioOutputUnitStart(s->unit);
    s->running = !e;
    if (e) shut(s);
    return e;
}

// The device went away under the music: pause, and keep what wasn't heard.
static void lost(struct sm_speaker *s, uint64_t heard) {
    // Someone who pressed play and got a device that was just going never heard it: that is no
    // pause, but another try.
    bool played = s->running && s->beats != s->started_beats;
    if (s->playing && (played || s->moving)) {
        s->playing = false;
        s->unplugged = true;
    }
    drop_unit(s, heard);
}

// One look at everything, and the next thing done.
static void step(struct sm_speaker *s) {
    if (s->closing) return;
    uint64_t now = now_ns();

    // 1. Is our device still there, and still what it was?
    if (s->device) {
        const uint32_t phones = 'hdpn'; // on Macs where the socket and the loudspeakers are one device
        bool gone = !is_there(s->device) || (s->source == phones && source_of(s->device) != phones);
        if (gone) lost(s, s->doubt_since ? s->doubt_frame : heard_by(s, now));
    }

    // 2. Is another one the default now? No answer means: ours is going, or nothing has changed.
    AudioDeviceID chosen = default_device();
    bool other = s->device && chosen && chosen != s->device;
    if (!other || !s->playing) s->doubt_since = 0;
    if (other && s->running && s->playing && !s->hold) {
        if (!s->doubt_since) {
            s->doubt_since = now;
            s->doubt_frame = heard_by(s, now);
            s->doubt_marked = 0;
        }
        uint64_t since = s->doubt_marked ? s->doubt_marked : s->doubt_since;
        if (now - since < DOUBT / 2) {
            again(s, DOUBT / 2 - (now - since));
            return;
        }
        if (!s->doubt_marked) {
            // In the second half its callback has to go on, or it is gone and just doesn't say so.
            s->doubt_marked = now;
            s->doubt_beats = s->beats;
            again(s, DOUBT / 2);
            return;
        }
        if (s->beats == s->doubt_beats) lost(s, s->doubt_frame);
        else { s->hold = true; s->hold_since = now; } // their choice: off to the new one
    }
    if (s->running && s->playing && !s->hold && s->device_rate != rate_of(s->device)) {
        s->hold = true; // the same device, but the unit has to be made anew
        s->hold_since = now;
    }

    // 3. On the way to another device: fade, let the last frames be heard, let go.
    if (s->hold) {
        if ((!s->quiet || heard_by(s, now) < s->read) && now - s->hold_since < DRAIN) {
            again(s, 10 * MS);
            return;
        }
        drop_unit(s, heard_by(s, now));
        s->moving = s->playing;
    }

    // 4. Play, if that is the wish.
    if (s->playing && !s->running) {
        s->idle_since = 0;
        chosen = default_device();
        OSStatus e = chosen ? open_unit(s, chosen) : kAudioHardwareBadDeviceError;
        if (!e) e = start(s);
        if (e) {
            bool gone = e == kAudioHardwareBadObjectError || e == kAudioHardwareBadDeviceError || !is_there(chosen);
            drop_unit(s, heard_by(s, now));
            if (!s->tries_since) s->tries_since = now;
            if (gone && s->moving) {
                s->playing = false;
                s->unplugged = true;
            } else if (now - s->tries_since < TRIES) {
                again(s, TRY);
                return;
            } else {
                s->error = e;
                s->playing = false;
            }
        }
        s->tries_since = 0;
    }
    if (!s->playing) {
        s->tries_since = 0;
        s->moving = false;
    }
    if (s->running && s->playing) {
        s->idle_since = 0;
        if (s->beats != s->started_beats) s->moving = false; // it has arrived
        again(s, WATCH);
        return;
    }

    // 5. Paused: let the fade reach the ear, then let the device sleep.
    if (s->running) {
        if (!s->idle_since) s->idle_since = now;
        uint64_t nap = NAP + s->latency, waited = now - s->idle_since;
        if (waited < nap) {
            again(s, nap - waited);
            return;
        }
        drop_unit(s, heard_by(s, now));
    }
    s->idle_since = 0;
    // No callback to do it: drop what was flushed here.
    if (s->dropped != s->flushed) go_back(s, s->flushed);
}

static void end(struct sm_speaker *s) {
    listen(s, kAudioObjectSystemObject, false);
    drop_unit(s, s->floor);
}

int32_t sm_speaker_connect(struct sm_speaker *s) {
    AudioDeviceID device = default_device();
    if (!device) return kAudioHardwareBadDeviceError;
    // Only to know the delay before the first sound; `step` opens it again when it is to play.
    s->device = device;
    s->device_rate = rate_of(device);
    open_queue(s);
    s->listener = Block_copy(^(UInt32 n, const AudioObjectPropertyAddress *what) {
        (void)n;
        (void)what;
        step(s);
    });
    measure(s);
    s->device = 0;
    listen(s, kAudioObjectSystemObject, true);
    return 0;
}

void sm_speaker_free(struct sm_speaker *s) {
    if (!s) return;
    if (s->listener) {
        s->playing = false;
        // A fade, not a click, if it was playing.
        for (int i = 0; i < 6 && s->gate && !s->quiet; i++) usleep(10000);
        s->closing = true;
        close_queue(s);
        Block_release(s->listener);
    }
    if (s->unit) {
        AudioUnitUninitialize(s->unit);
        AudioComponentInstanceDispose(s->unit);
    }
    free(s->ring);
    free(s);
}
