#include "recomp.h"
#include "imports.h"
#include "paths.h"
#include "mixer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DIG_HANDLE  0x00010300u
#define RB_HANDLE   0x00010600u
#define SMP_HANDLE(i) (0x00010400u + (uint32_t)(i))
#define STR_HANDLE(i) (0x00010500u + (uint32_t)(i))

static uint16_t sample_used;
static uint32_t sample_guest_ptr[MIX_SAMPLES];
static uint32_t sample_guest_bytes[MIX_SAMPLES];
static int stream_busy[MIX_STREAMS];
static int sample_type_warned;

static void gstr(uint32_t a, char *buf, size_t cap)
{
    uint32_t n = mem_strlen(a);
    if (n >= cap) n = (uint32_t)cap - 1;
    mem_read_block(a, buf, n);
    buf[n] = 0;
}

static int sample_index(uint32_t h)
{
    if (h < SMP_HANDLE(0) || h >= SMP_HANDLE(MIX_SAMPLES)) return -1;
    return (int)(h - SMP_HANDLE(0));
}

static int stream_index(uint32_t h)
{
    if (h < STR_HANDLE(0) || h >= STR_HANDLE(MIX_STREAMS)) return -1;
    return (int)(h - STR_HANDLE(0));
}

static void mix_poll(void) { mix_service(); }

/* The game calls AIL_startup twice (digital at 0x406000, redbook at 0x406020): never reset state here. */
static uint32_t Startup(CPU *c)
{
    (void)c;
    return 1;
}

static uint32_t Shutdown(CPU *c) { (void)c; return 0; }

static uint32_t SetPref(CPU *c) { (void)c; return 0; }

static uint32_t WaveOutOpen(CPU *c)
{
    if (ARG(0)) WMEM32(ARG(0), DIG_HANDLE);
    mix_device_open();
    return 0;
}

static uint32_t DigConfig(CPU *c) { (void)c; return 0; }

static uint32_t SetMasterVol(CPU *c)
{
    mix_set_master((int)ARG(1));
    return 0;
}

static uint32_t AllocSample(CPU *c)
{
    (void)c;
    for (int i = 0; i < MIX_SAMPLES; i++) {
        if (!(sample_used & (1u << i))) {
            sample_used |= (uint16_t)(1u << i);
            sample_guest_ptr[i] = 0;
            sample_guest_bytes[i] = 0;
            return SMP_HANDLE(i);
        }
    }
    return 0;
}

static uint32_t ReleaseSample(CPU *c)
{
    int i = sample_index(ARG(0));
    if (i >= 0) {
        sample_used &= (uint16_t)~(1u << i);
        mix_sample_end(i);
        sample_guest_ptr[i] = 0;
        sample_guest_bytes[i] = 0;
    }
    return 0;
}

static uint32_t InitSample(CPU *c)
{
    int i = sample_index(ARG(0));
    if (i >= 0) mix_sample_init(i);
    return 0;
}

static uint32_t SetSampleType(CPU *c)
{
    if (ARG(1) != 1u && !sample_type_warned) {
        sample_type_warned = 1;
        fprintf(stderr, "[mss32] unsupported sample type %u (only 16-bit mono)\n", ARG(1));
    }
    return 0;
}

static uint32_t SetSampleAddr(CPU *c)
{
    int i = sample_index(ARG(0));
    if (i < 0) return 0;
    sample_guest_ptr[i] = ARG(1);
    sample_guest_bytes[i] = ARG(2);
    return 0;
}

static uint32_t SetSampleRate(CPU *c)
{
    int i = sample_index(ARG(0));
    if (i >= 0) mix_sample_set_rate(i, (int)ARG(1));
    return 0;
}

static uint32_t SetSampleVol(CPU *c)
{
    int i = sample_index(ARG(0));
    if (i >= 0) mix_sample_set_volume(i, (int)ARG(1));
    return 0;
}

static uint32_t SetSamplePan(CPU *c)
{
    int i = sample_index(ARG(0));
    if (i >= 0) mix_sample_set_pan(i, (int)ARG(1));
    return 0;
}

static uint32_t SetSampleLoop(CPU *c)
{
    int i = sample_index(ARG(0));
    if (i >= 0) mix_sample_set_loop(i, (int)ARG(1));
    return 0;
}

static uint32_t StartSample(CPU *c)
{
    int i = sample_index(ARG(0));
    if (i < 0) return 0;
    uint32_t p = sample_guest_ptr[i];
    uint32_t n = sample_guest_bytes[i];
    if (p && n >= 2) {
        uint32_t frames = n / 2u;
        int16_t *tmp = (int16_t *)malloc(frames * sizeof(int16_t));
        if (tmp) {
            for (uint32_t f = 0; f < frames; f++)
                tmp[f] = (int16_t)MEM16(p + f * 2u);
            mix_sample_set_data(i, tmp, frames);
            free(tmp);
        }
    }
    mix_sample_start(i);
    return 0;
}

static uint32_t EndSample(CPU *c)
{
    int i = sample_index(ARG(0));
    if (i >= 0) mix_sample_end(i);
    return 0;
}

static uint32_t SampleStatus(CPU *c)
{
    int i = sample_index(ARG(0));
    mix_poll();
    if (i < 0) return (uint32_t)SMP_DONE;
    return (uint32_t)mix_sample_status(i);
}

static uint32_t GetSampleRate(CPU *c)
{
    int i = sample_index(ARG(0));
    if (i < 0) return 22050u;
    return (uint32_t)mix_sample_rate(i);
}

static uint32_t GetSampleVol(CPU *c)
{
    int i = sample_index(ARG(0));
    if (i < 0) return 127u;
    return (uint32_t)mix_sample_volume(i);
}

static int stream_pick_slot(void)
{
    for (int i = 0; i < MIX_STREAMS; i++) {
        if (!stream_busy[i]) return i;
        if (mix_stream_status(i) == SMP_DONE) return i;
    }
    return -1;
}

static uint32_t OpenStream(CPU *c)
{
    char guest[260], host[1024];
    gstr(ARG(1), guest, sizeof guest);
    if (path_guest_to_host(guest, host, sizeof host) != 0) return 0;
    FILE *f = fopen(host, "rb");
    if (!f) return 0;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return 0; }
    long sz = ftell(f);
    if (sz < 0) { fclose(f); return 0; }
    if (fseek(f, 0, SEEK_SET) != 0) { fclose(f); return 0; }
    uint8_t *buf = (uint8_t *)malloc((size_t)sz);
    if (!buf) { fclose(f); return 0; }
    if (fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
        free(buf);
        fclose(f);
        return 0;
    }
    fclose(f);
    int slot = stream_pick_slot();
    if (slot < 0) {
        free(buf);
        return 0;
    }
    if (mix_stream_open_wav(slot, buf, (uint32_t)sz) != 0) {
        free(buf);
        return 0;
    }
    free(buf);
    stream_busy[slot] = 1;
    return STR_HANDLE(slot);
}

static uint32_t CloseStream(CPU *c)
{
    int i = stream_index(ARG(0));
    if (i >= 0) {
        mix_stream_close(i);
        stream_busy[i] = 0;
    }
    return 0;
}

static uint32_t StartStream(CPU *c)
{
    int i = stream_index(ARG(0));
    if (i >= 0) mix_stream_start(i);
    return 0;
}

static uint32_t PauseStream(CPU *c)
{
    int i = stream_index(ARG(0));
    if (i >= 0) mix_stream_pause(i, (int)ARG(1));
    return 0;
}

static uint32_t SetStreamVol(CPU *c)
{
    int i = stream_index(ARG(0));
    if (i >= 0) mix_stream_set_volume(i, (int)ARG(1));
    return 0;
}

static uint32_t StreamStatus(CPU *c)
{
    int i = stream_index(ARG(0));
    mix_poll();
    if (i < 0) return (uint32_t)SMP_DONE;
    return (uint32_t)mix_stream_status(i);
}

static uint32_t MemFreeLock(CPU *c) { (void)c; return 0; }

static uint32_t RbOpen(CPU *c)
{
    char host[1024];
    (void)c;
    if (path_guest_to_host("D:\\audio", host, sizeof host) == 0)
        mix_cd_open(host);
    if (ARG(0)) WMEM32(ARG(0), RB_HANDLE);
    return RB_HANDLE;
}

static uint32_t RbClose(CPU *c)
{
    (void)c;
    mix_cd_close();
    return 0;
}

static uint32_t RbTracks(CPU *c)
{
    (void)c;
    return (uint32_t)mix_cd_tracks();
}

static uint32_t RbTrackInfo(CPU *c)
{
    uint32_t s = 0, e = 0;
    mix_cd_track_info((int)ARG(1), &s, &e);
    if (ARG(2)) WMEM32(ARG(2), s);
    if (ARG(3)) WMEM32(ARG(3), e);
    return 0;
}

static uint32_t RbPlay(CPU *c)
{
    int ok = mix_cd_play(ARG(1), ARG(2));
    fprintf(stderr, "[audio] cd play %u..%u ms -> %d (volume %d)\n", ARG(1), ARG(2), ok, mix_cd_volume());
    return (uint32_t)ok;
}

static uint32_t RbStop(CPU *c)
{
    (void)c;
    mix_cd_stop();
    return 0;
}

static uint32_t RbStatus(CPU *c)
{
    (void)c;
    mix_poll();
    return (uint32_t)mix_cd_status();
}

static uint32_t RbPosition(CPU *c)
{
    (void)c;
    mix_poll();
    return mix_cd_position();
}
static uint32_t RbVolume(CPU *c) { (void)c; return (uint32_t)mix_cd_volume(); }
static uint32_t RbSetVolume(CPU *c)
{
    mix_cd_set_volume((int)ARG(1));
    return 0;
}

#define D(n, f, a) {"mss32.dll", n, f, a, STDCALL}
static const ImportDef defs[] = {
    D("_AIL_startup@0", Startup, 0), D("_AIL_shutdown@0", Shutdown, 0), D("_AIL_set_preference@8", SetPref, 2),
    D("_AIL_waveOutOpen@16", WaveOutOpen, 4), D("_AIL_waveOutClose@4", Shutdown, 1),
    D("_AIL_digital_configuration@16", DigConfig, 4), D("_AIL_set_digital_master_volume@8", SetMasterVol, 2),
    D("_AIL_allocate_sample_handle@4", AllocSample, 1), D("_AIL_release_sample_handle@4", ReleaseSample, 1),
    D("_AIL_init_sample@4", InitSample, 1), D("_AIL_set_sample_type@12", SetSampleType, 3), D("_AIL_set_sample_address@12", SetSampleAddr, 3),
    D("_AIL_set_sample_playback_rate@8", SetSampleRate, 2), D("_AIL_set_sample_volume@8", SetSampleVol, 2), D("_AIL_set_sample_pan@8", SetSamplePan, 2),
    D("_AIL_set_sample_loop_count@8", SetSampleLoop, 2), D("_AIL_start_sample@4", StartSample, 1), D("_AIL_end_sample@4", EndSample, 1),
    D("_AIL_sample_status@4", SampleStatus, 1), D("_AIL_sample_playback_rate@4", GetSampleRate, 1), D("_AIL_sample_volume@4", GetSampleVol, 1),
    D("_AIL_open_stream@12", OpenStream, 3), D("_AIL_close_stream@4", CloseStream, 1), D("_AIL_start_stream@4", StartStream, 1),
    D("_AIL_pause_stream@8", PauseStream, 2), D("_AIL_set_stream_volume@8", SetStreamVol, 2), D("_AIL_stream_status@4", StreamStatus, 1),
    D("_AIL_mem_free_lock@4", MemFreeLock, 1),
    D("_AIL_redbook_open@4", RbOpen, 1), D("_AIL_redbook_close@4", RbClose, 1), D("_AIL_redbook_tracks@4", RbTracks, 1),
    D("_AIL_redbook_track_info@16", RbTrackInfo, 4), D("_AIL_redbook_play@12", RbPlay, 3), D("_AIL_redbook_stop@4", RbStop, 1),
    D("_AIL_redbook_status@4", RbStatus, 1), D("_AIL_redbook_position@4", RbPosition, 1), D("_AIL_redbook_volume@4", RbVolume, 1),
    D("_AIL_redbook_set_volume@8", RbSetVolume, 2),
};
void mss32_register(void) { imports_register(defs, sizeof defs / sizeof defs[0]); }