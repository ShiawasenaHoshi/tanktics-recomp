#include "mixer.h"
#include <pthread.h>

typedef void (*PlatAudioFill)(int16_t *stereo, int frames, void *ud);

__attribute__((weak)) int plat_audio_open(int rate, PlatAudioFill fill, void *ud)
{
    (void)rate;
    (void)fill;
    (void)ud;
    return -1;
}

__attribute__((weak)) void plat_audio_close(void) {}
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define MASTER_DEF 127
#define SVC_MAX_FRAMES (MIX_RATE)

typedef struct {
    int status;
    int rate;
    int vol;
    int pan;
    int loop;
    int loops_left;
    int16_t *pcm;
    uint32_t frames;
    uint32_t pos;
    uint32_t step;
} Voice;

typedef struct {
    int used;
    int status;
    int vol;
    int rate;
    int channels;
    int16_t *pcm;
    uint32_t frames;
    uint32_t pos;
    uint32_t step;
} Stream;

static pthread_mutex_t mix_mtx = PTHREAD_MUTEX_INITIALIZER;
static Voice voices[MIX_SAMPLES];
static Stream streams[MIX_STREAMS];
static int master = MASTER_DEF;
static int device_open;
static int device_disabled;
static int device_tried;
#define DUMP_RING_FRAMES (MIX_RATE * 4)
static pthread_mutex_t dump_mtx = PTHREAD_MUTEX_INITIALIZER;
static int16_t dump_ring[DUMP_RING_FRAMES * 2];
static uint32_t dump_ring_r, dump_ring_w, dump_ring_count;
static FILE *dump_fp;
static uint32_t dump_pcm_bytes;
static int dump_atexit_on;

typedef struct __attribute__((packed)) {
    char riff[4];
    uint32_t riff_size;
    char wave[4];
    char fmt_id[4];
    uint32_t fmt_size;
    uint16_t audio_format;
    uint16_t channels;
    uint32_t sample_rate;
    uint32_t byte_rate;
    uint16_t block_align;
    uint16_t bits_per_sample;
    char data_id[4];
    uint32_t data_size;
} WavHeader;
static uint32_t (*clock_ms)(void);
static uint32_t last_ms;
static uint64_t clock_frames_done;
static int cd_vol = 127;

#define CD_RING_FRAMES MIX_RATE

typedef struct {
    int number;
    uint32_t lba;
    uint32_t sectors;
    uint32_t start_ms;
    uint32_t end_ms;
} CdTrack;

typedef struct {
    char *dir;
    CdTrack *tracks;
    int ntracks;
    int status;
    FILE *pcm;
    int track_number;
    uint64_t play_start_ms;
    uint64_t play_end_ms;
    uint64_t segment_frames;
    uint64_t frames_out;
    uint64_t frames_fed;
    uint64_t position_ms;
    int16_t ring[CD_RING_FRAMES * 2];
    uint32_t ring_r;
    uint32_t ring_w;
    uint32_t ring_count;
} CdPlayer;

static CdPlayer cd = { .status = RB_STOPPED };

static void cd_ring_reset(void)
{
    cd.ring_r = cd.ring_w = cd.ring_count = 0;
}

static void cd_stop_locked(void)
{
    if (cd.pcm) {
        fclose(cd.pcm);
        cd.pcm = 0;
    }
    cd.status = RB_STOPPED;
    cd.frames_out = cd.frames_fed = cd.segment_frames = 0;
    cd_ring_reset();
    /* keep cd.position_ms for mix_cd_position after segment ends */
}

static void cd_free_catalog(void)
{
    free(cd.tracks);
    cd.tracks = 0;
    cd.ntracks = 0;
}

static void cd_shutdown_locked(void)
{
    cd_stop_locked();
    cd_free_catalog();
    free(cd.dir);
    cd.dir = 0;
}

static uint64_t ms_to_frames(uint64_t ms) { return ms * (uint64_t)MIX_RATE / 1000u; }

static void cd_push_locked(const int16_t *stereo_frame)
{
    if (cd.ring_count >= CD_RING_FRAMES) return;
    cd.ring[cd.ring_w * 2] = stereo_frame[0];
    cd.ring[cd.ring_w * 2 + 1] = stereo_frame[1];
    cd.ring_w = (cd.ring_w + 1) % CD_RING_FRAMES;
    cd.ring_count++;
}

static int cd_pop_locked(int16_t *stereo_frame)
{
    if (cd.ring_count == 0) return 0;
    stereo_frame[0] = cd.ring[cd.ring_r * 2];
    stereo_frame[1] = cd.ring[cd.ring_r * 2 + 1];
    cd.ring_r = (cd.ring_r + 1) % CD_RING_FRAMES;
    cd.ring_count--;
    return 1;
}

static void cd_mix_frame_locked(int32_t *acc_l, int32_t *acc_r)
{
    if (cd.status != RB_PLAYING) return;
    int16_t s[2];
    if (!cd_pop_locked(s)) {
        s[0] = s[1] = 0;
    }
    int32_t sl = (int32_t)((int64_t)s[0] * cd_vol / 127);
    int32_t sr = (int32_t)((int64_t)s[1] * cd_vol / 127);
    *acc_l += sl;
    *acc_r += sr;
    cd.frames_out++;
    cd.position_ms = cd.play_start_ms + cd.frames_out * 1000u / (uint64_t)MIX_RATE;
    /* Audio callback context: only flip the status; the file is closed on the game thread
     * (cd_service_fill / play / stop / close) so no fclose races a concurrent fread. */
    if (cd.frames_out >= cd.segment_frames)
        cd.status = RB_STOPPED;
}

static void cd_service_fill(void)
{
    FILE *f;
    uint64_t seg, fed;
    int st;
    pthread_mutex_lock(&mix_mtx);
    if (cd.status == RB_STOPPED && cd.pcm) cd_stop_locked(); /* segment ended in render */
    st = cd.status;
    f = cd.pcm;
    seg = cd.segment_frames;
    fed = cd.frames_fed;
    pthread_mutex_unlock(&mix_mtx);
    if (st != RB_PLAYING || !f || fed >= seg) return;

    uint8_t chunk[8192];
    for (;;) {
        pthread_mutex_lock(&mix_mtx);
        uint32_t space = cd.ring_count < CD_RING_FRAMES ? CD_RING_FRAMES - cd.ring_count : 0;
        fed = cd.frames_fed;
        seg = cd.segment_frames;
        f = cd.pcm;
        st = cd.status;
        pthread_mutex_unlock(&mix_mtx);
        if (st != RB_PLAYING || !f || fed >= seg || space == 0) break;

        uint64_t left = seg - fed;
        size_t max_frames = space;
        if (max_frames > left) max_frames = (size_t)left;
        size_t want_bytes = max_frames * 4u;
        if (want_bytes > sizeof chunk) want_bytes = sizeof chunk;

        size_t got = fread(chunk, 1, want_bytes, f);
        if (got < 4) break;
        size_t frames_got = got / 4u;

        pthread_mutex_lock(&mix_mtx);
        for (size_t i = 0; i < frames_got; i++) {
            int16_t frame[2];
            memcpy(frame, chunk + i * 4u, 4);
            cd_push_locked(frame);
            cd.frames_fed++;
            if (cd.frames_fed >= cd.segment_frames) break;
        }
        pthread_mutex_unlock(&mix_mtx);
    }
}

static int32_t sat32(int32_t v)
{
    if (v > 32767) return 32767;
    if (v < -32768) return -32768;
    return v;
}

static int pan_l(int pan) { int v = 127 - pan; return v < 64 ? v : 64; }
static int pan_r(int pan) { return pan < 64 ? pan : 64; }

static int32_t lerp_mono(const int16_t *pcm, uint32_t frames, uint32_t pos)
{
    uint32_t idx = pos >> 16;
    uint32_t frac = pos & 0xffffu;
    if (frames == 0 || idx >= frames) return 0;
    int32_t s0 = pcm[idx];
    if (idx + 1 >= frames) return s0;
    int32_t s1 = pcm[idx + 1];
    return s0 + (int32_t)(((int64_t)(s1 - s0) * frac) >> 16);
}

static void voice_scale_pan(int32_t s, int vol, int pan, int32_t *acc_l, int32_t *acc_r)
{
    int32_t scaled = (int32_t)((int64_t)s * vol * master / (127 * 127));
    *acc_l += scaled * pan_l(pan) / 64;
    *acc_r += scaled * pan_r(pan) / 64;
}

static void stream_scale_pan(int32_t sl, int32_t sr, int vol, int32_t *acc_l, int32_t *acc_r)
{
    int32_t l = (int32_t)((int64_t)sl * vol * master / (127 * 127));
    int32_t r = (int32_t)((int64_t)sr * vol * master / (127 * 127));
    *acc_l += l;
    *acc_r += r;
}

static void voice_advance(Voice *v)
{
    if (v->frames == 0) return;
    uint32_t idx = v->pos >> 16;
    if (idx < v->frames - 1) {
        v->pos += v->step;
        return;
    }
    v->pos += v->step;
    if (v->loop == 0) {
        v->pos = 0;
        return;
    }
    if (v->loops_left > 1) {
        v->loops_left--;
        v->pos = 0;
        return;
    }
    v->status = SMP_DONE;
    v->pos = 0;
}

static void stream_advance(Stream *st)
{
    if (st->frames == 0) return;
    uint32_t idx = st->pos >> 16;
    if (idx < st->frames - 1) {
        st->pos += st->step;
        return;
    }
    st->pos += st->step;
    st->status = SMP_DONE;
    st->pos = 0;
}

static void render_locked(int16_t *stereo, int frames)
{
    for (int f = 0; f < frames; f++) {
        int32_t acc_l = 0, acc_r = 0;
        for (int i = 0; i < MIX_SAMPLES; i++) {
            Voice *v = &voices[i];
            if (v->status != SMP_PLAYING || !v->pcm) continue;
            int32_t s = lerp_mono(v->pcm, v->frames, v->pos);
            voice_scale_pan(s, v->vol, v->pan, &acc_l, &acc_r);
            voice_advance(v);
        }
        for (int i = 0; i < MIX_STREAMS; i++) {
            Stream *st = &streams[i];
            if (!st->used || st->status != SMP_PLAYING || !st->pcm) continue;
            uint32_t idx = st->pos >> 16;
            uint32_t frac = st->pos & 0xffffu;
            int32_t sl = 0, sr = 0;
            if (st->channels == 1) {
                if (idx < st->frames) {
                    int32_t s0 = st->pcm[idx];
                    int32_t s1 = idx + 1 < st->frames ? st->pcm[idx + 1] : s0;
                    sl = s0 + (int32_t)(((int64_t)(s1 - s0) * frac) >> 16);
                    sr = sl;
                }
            } else {
                if (idx < st->frames) {
                    int32_t s0l = st->pcm[idx * 2];
                    int32_t s0r = st->pcm[idx * 2 + 1];
                    int32_t s1l = idx + 1 < st->frames ? st->pcm[(idx + 1) * 2] : s0l;
                    int32_t s1r = idx + 1 < st->frames ? st->pcm[(idx + 1) * 2 + 1] : s0r;
                    sl = s0l + (int32_t)(((int64_t)(s1l - s0l) * frac) >> 16);
                    sr = s0r + (int32_t)(((int64_t)(s1r - s0r) * frac) >> 16);
                }
            }
            stream_scale_pan(sl, sr, st->vol, &acc_l, &acc_r);
            stream_advance(st);
        }
        cd_mix_frame_locked(&acc_l, &acc_r);
        stereo[f * 2] = (int16_t)sat32(acc_l);
        stereo[f * 2 + 1] = (int16_t)sat32(acc_r);
    }
}

static int parse_wav(const uint8_t *file, uint32_t len, int16_t **out_pcm, uint32_t *out_frames, int *out_ch, int *out_rate)
{
    if (len < 44 || memcmp(file, "RIFF", 4) || memcmp(file + 8, "WAVE", 4)) return -1;
    uint32_t off = 12;
    int fmt_ok = 0, bits = 0, ch = 0, rate = 0;
    const uint8_t *data = 0;
    uint32_t data_len = 0;
    while (off + 8 <= len) {
        const uint8_t *ch_id = file + off;
        uint32_t csz;
        memcpy(&csz, file + off + 4, 4);
        off += 8;
        if (off + csz > len) break;
        if (!memcmp(ch_id, "fmt ", 4) && csz >= 16) {
            uint16_t fmt;
            memcpy(&fmt, file + off, 2);
            memcpy(&ch, file + off + 2, 2);
            memcpy(&rate, file + off + 4, 4);
            memcpy(&bits, file + off + 14, 2);
            fmt_ok = fmt == 1 && bits == 16 && (ch == 1 || ch == 2);
        } else if (!memcmp(ch_id, "data", 4)) {
            data = file + off;
            data_len = csz;
        }
        off += csz + (csz & 1u);
    }
    if (!fmt_ok || !data || data_len < 2) return -1;
    uint32_t samples = data_len / 2u / (uint32_t)ch;
    int16_t *pcm = (int16_t *)malloc(data_len);
    if (!pcm) return -1;
    memcpy(pcm, data, data_len);
    *out_pcm = pcm;
    *out_frames = samples;
    *out_ch = ch;
    *out_rate = rate;
    return 0;
}

void mix_reset(void)
{
    pthread_mutex_lock(&mix_mtx);
    for (int i = 0; i < MIX_SAMPLES; i++) {
        free(voices[i].pcm);
        memset(&voices[i], 0, sizeof voices[i]);
        voices[i].status = SMP_DONE;
        voices[i].rate = 22050;
        voices[i].vol = 127;
        voices[i].pan = 64;
        voices[i].loop = 1;
        voices[i].step = (uint32_t)((uint64_t)22050 * 65536u / MIX_RATE);
    }
    for (int i = 0; i < MIX_STREAMS; i++) {
        free(streams[i].pcm);
        memset(&streams[i], 0, sizeof streams[i]);
    }
    master = MASTER_DEF;
    device_open = 0;
    device_disabled = 0;
    device_tried = 0;
    clock_ms = 0;
    last_ms = 0;
    clock_frames_done = 0;
    cd_vol = 127;
    cd_shutdown_locked();
    pthread_mutex_unlock(&mix_mtx);
}

void mix_set_master(int vol127)
{
    if (vol127 < 0) vol127 = 0;
    if (vol127 > 127) vol127 = 127;
    pthread_mutex_lock(&mix_mtx);
    master = vol127;
    pthread_mutex_unlock(&mix_mtx);
}

void mix_sample_init(int i)
{
    if (i < 0 || i >= MIX_SAMPLES) return;
    pthread_mutex_lock(&mix_mtx);
    free(voices[i].pcm);
    memset(&voices[i], 0, sizeof voices[i]);
    voices[i].status = SMP_DONE;
    voices[i].rate = 22050;
    voices[i].vol = 127;
    voices[i].pan = 64;
    voices[i].loop = 1;
    voices[i].step = (uint32_t)((uint64_t)22050 * 65536u / MIX_RATE);
    pthread_mutex_unlock(&mix_mtx);
}

void mix_sample_set_data(int i, const int16_t *pcm, uint32_t frames)
{
    if (i < 0 || i >= MIX_SAMPLES) return;
    pthread_mutex_lock(&mix_mtx);
    free(voices[i].pcm);
    voices[i].pcm = 0;
    voices[i].frames = 0;
    if (pcm && frames) {
        voices[i].pcm = (int16_t *)malloc(frames * sizeof(int16_t));
        if (voices[i].pcm) {
            memcpy(voices[i].pcm, pcm, frames * sizeof(int16_t));
            voices[i].frames = frames;
        }
    }
    pthread_mutex_unlock(&mix_mtx);
}

void mix_sample_set_rate(int i, int hz)
{
    if (i < 0 || i >= MIX_SAMPLES) return;
    if (hz < 1) hz = 1;
    pthread_mutex_lock(&mix_mtx);
    voices[i].rate = hz;
    voices[i].step = (uint32_t)((uint64_t)(uint32_t)hz * 65536u / MIX_RATE);
    pthread_mutex_unlock(&mix_mtx);
}

void mix_sample_set_volume(int i, int vol127)
{
    if (i < 0 || i >= MIX_SAMPLES) return;
    if (vol127 < 0) vol127 = 0;
    if (vol127 > 127) vol127 = 127;
    pthread_mutex_lock(&mix_mtx);
    voices[i].vol = vol127;
    pthread_mutex_unlock(&mix_mtx);
}

void mix_sample_set_pan(int i, int pan127)
{
    if (i < 0 || i >= MIX_SAMPLES) return;
    if (pan127 < 0) pan127 = 0;
    if (pan127 > 127) pan127 = 127;
    pthread_mutex_lock(&mix_mtx);
    voices[i].pan = pan127;
    pthread_mutex_unlock(&mix_mtx);
}

void mix_sample_set_loop(int i, int count)
{
    if (i < 0 || i >= MIX_SAMPLES) return;
    pthread_mutex_lock(&mix_mtx);
    voices[i].loop = count;
    pthread_mutex_unlock(&mix_mtx);
}

void mix_sample_start(int i)
{
    if (i < 0 || i >= MIX_SAMPLES) return;
    pthread_mutex_lock(&mix_mtx);
    Voice *v = &voices[i];
    v->pos = 0;
    if (v->pcm && v->frames) {
        v->loops_left = v->loop == 0 ? 0 : v->loop;
        v->status = SMP_PLAYING;
    } else {
        v->status = SMP_DONE;
    }
    pthread_mutex_unlock(&mix_mtx);
}

void mix_sample_end(int i)
{
    if (i < 0 || i >= MIX_SAMPLES) return;
    pthread_mutex_lock(&mix_mtx);
    voices[i].status = SMP_DONE;
    voices[i].pos = 0;
    pthread_mutex_unlock(&mix_mtx);
}

int mix_sample_status(int i)
{
    if (i < 0 || i >= MIX_SAMPLES) return SMP_DONE;
    pthread_mutex_lock(&mix_mtx);
    int s = voices[i].status;
    pthread_mutex_unlock(&mix_mtx);
    return s;
}

int mix_sample_rate(int i)
{
    if (i < 0 || i >= MIX_SAMPLES) return 22050;
    pthread_mutex_lock(&mix_mtx);
    int r = voices[i].rate;
    pthread_mutex_unlock(&mix_mtx);
    return r;
}

int mix_sample_volume(int i)
{
    if (i < 0 || i >= MIX_SAMPLES) return 127;
    pthread_mutex_lock(&mix_mtx);
    int v = voices[i].vol;
    pthread_mutex_unlock(&mix_mtx);
    return v;
}

int mix_stream_open_wav(int i, const uint8_t *file, uint32_t len)
{
    if (i < 0 || i >= MIX_STREAMS) return -1;
    int16_t *pcm = 0;
    uint32_t frames = 0;
    int ch = 0, rate = 0;
    if (parse_wav(file, len, &pcm, &frames, &ch, &rate) != 0) return -1;
    pthread_mutex_lock(&mix_mtx);
    free(streams[i].pcm);
    streams[i].pcm = pcm;
    streams[i].frames = frames;
    streams[i].channels = ch;
    streams[i].rate = rate;
    streams[i].vol = 127;
    streams[i].step = (uint32_t)((uint64_t)(uint32_t)rate * 65536u / MIX_RATE);
    streams[i].pos = 0;
    streams[i].used = 1;
    streams[i].status = SMP_DONE;
    pthread_mutex_unlock(&mix_mtx);
    return 0;
}

void mix_stream_start(int i)
{
    if (i < 0 || i >= MIX_STREAMS) return;
    pthread_mutex_lock(&mix_mtx);
    if (!streams[i].used) {
        pthread_mutex_unlock(&mix_mtx);
        return;
    }
    streams[i].pos = 0;
    if (streams[i].pcm && streams[i].frames)
        streams[i].status = SMP_PLAYING;
    else
        streams[i].status = SMP_DONE;
    pthread_mutex_unlock(&mix_mtx);
}

void mix_stream_pause(int i, int on)
{
    if (i < 0 || i >= MIX_STREAMS || !streams[i].used) return;
    pthread_mutex_lock(&mix_mtx);
    if (on)
        streams[i].status = SMP_STOPPED;
    else if (streams[i].pcm && streams[i].frames)
        streams[i].status = SMP_PLAYING;
    pthread_mutex_unlock(&mix_mtx);
}

void mix_stream_close(int i)
{
    if (i < 0 || i >= MIX_STREAMS) return;
    pthread_mutex_lock(&mix_mtx);
    free(streams[i].pcm);
    memset(&streams[i], 0, sizeof streams[i]);
    pthread_mutex_unlock(&mix_mtx);
}

void mix_stream_set_volume(int i, int vol127)
{
    if (i < 0 || i >= MIX_STREAMS) return;
    if (vol127 < 0) vol127 = 0;
    if (vol127 > 127) vol127 = 127;
    pthread_mutex_lock(&mix_mtx);
    streams[i].vol = vol127;
    pthread_mutex_unlock(&mix_mtx);
}

int mix_stream_status(int i)
{
    if (i < 0 || i >= MIX_STREAMS || !streams[i].used) return SMP_DONE;
    pthread_mutex_lock(&mix_mtx);
    int s = streams[i].status;
    pthread_mutex_unlock(&mix_mtx);
    return s;
}

int mix_cd_open(const char *audio_dir)
{
    if (!audio_dir) return -1;
    char path[1024];
    snprintf(path, sizeof path, "%s/tracks.txt", audio_dir);
    FILE *f = fopen(path, "r");
    if (!f) return -1;

    CdTrack stack[100];
    int n = 0;
    while (n < 100 && fgets(path, (int)sizeof path, f)) {
        int num;
        uint32_t lba, sec;
        if (sscanf(path, "%d %u %u", &num, &lba, &sec) != 3) continue;
        stack[n].number = num;
        stack[n].lba = lba;
        stack[n].sectors = sec;
        stack[n].start_ms = (uint32_t)((uint64_t)lba * 1000u / 75u);
        stack[n].end_ms = (uint32_t)((uint64_t)(lba + sec) * 1000u / 75u);
        n++;
    }
    fclose(f);

    pthread_mutex_lock(&mix_mtx);
    cd_shutdown_locked();
    cd.dir = strdup(audio_dir);
    cd.ntracks = n;
    if (n > 0) {
        cd.tracks = (CdTrack *)malloc((size_t)n * sizeof(CdTrack));
        if (cd.tracks)
            memcpy(cd.tracks, stack, (size_t)n * sizeof(CdTrack));
        else
            cd.ntracks = 0;
    }
    cd.status = RB_STOPPED;
    pthread_mutex_unlock(&mix_mtx);
    return 0;
}

int mix_cd_tracks(void)
{
    pthread_mutex_lock(&mix_mtx);
    int t = cd.ntracks;
    pthread_mutex_unlock(&mix_mtx);
    return t;
}

void mix_cd_track_info(int n, uint32_t *start_ms, uint32_t *end_ms)
{
    uint32_t s = 0, e = 0;
    pthread_mutex_lock(&mix_mtx);
    if (n >= 1 && n <= cd.ntracks) {
        CdTrack *t = &cd.tracks[n - 1];
        s = t->start_ms;
        e = t->end_ms;
    }
    pthread_mutex_unlock(&mix_mtx);
    if (start_ms) *start_ms = s;
    if (end_ms) *end_ms = e;
}

int mix_cd_play(uint32_t start_ms, uint32_t end_ms)
{
    if (end_ms <= start_ms) return 0;
    char path[1024];
    FILE *pcm = 0;
    int number = 0;
    uint64_t track_start = 0, track_end = 0;
    uint64_t seg_start = start_ms;
    uint64_t seg_end = end_ms;

    pthread_mutex_lock(&mix_mtx);
    cd_stop_locked();
    for (int i = 0; i < cd.ntracks; i++) {
        CdTrack *t = &cd.tracks[i];
        if (start_ms >= t->start_ms && start_ms < t->end_ms) {
            number = t->number;
            track_start = t->start_ms;
            track_end = t->end_ms;
            break;
        }
    }
    if (!number || !cd.dir) {
        pthread_mutex_unlock(&mix_mtx);
        return 0;
    }
    uint64_t eff_end = end_ms < track_end ? end_ms : track_end;
    uint64_t seg_frames = ms_to_frames(eff_end - seg_start);
    if (seg_frames == 0) {
        pthread_mutex_unlock(&mix_mtx);
        return 0;
    }
    snprintf(path, sizeof path, "%s/track%02d.pcm", cd.dir, number);
    pthread_mutex_unlock(&mix_mtx);

    pcm = fopen(path, "rb");
    if (!pcm) return 0;

    uint64_t seek_bytes = (seg_start - track_start) * (uint64_t)MIX_RATE / 1000u * 4u;
    if (fseek(pcm, (long)seek_bytes, SEEK_SET) != 0) {
        fclose(pcm);
        return 0;
    }

    pthread_mutex_lock(&mix_mtx);
    cd.pcm = pcm;
    cd.track_number = number;
    cd.play_start_ms = seg_start;
    cd.play_end_ms = eff_end;
    cd.segment_frames = seg_frames;
    cd.frames_out = cd.frames_fed = 0;
    cd.position_ms = seg_start;
    cd_ring_reset();
    cd.status = RB_PLAYING;
    pthread_mutex_unlock(&mix_mtx);
    return 1;
}

void mix_cd_stop(void)
{
    pthread_mutex_lock(&mix_mtx);
    cd_stop_locked();
    pthread_mutex_unlock(&mix_mtx);
}

int mix_cd_status(void)
{
    pthread_mutex_lock(&mix_mtx);
    int s = cd.status;
    pthread_mutex_unlock(&mix_mtx);
    return s;
}

uint32_t mix_cd_position(void)
{
    pthread_mutex_lock(&mix_mtx);
    uint64_t pos = cd.position_ms;
    pthread_mutex_unlock(&mix_mtx);
    return (uint32_t)pos;
}

void mix_cd_set_volume(int vol127)
{
    if (vol127 < 0) vol127 = 0;
    if (vol127 > 127) vol127 = 127;
    pthread_mutex_lock(&mix_mtx);
    cd_vol = vol127;
    pthread_mutex_unlock(&mix_mtx);
}

int mix_cd_volume(void)
{
    pthread_mutex_lock(&mix_mtx);
    int v = cd_vol;
    pthread_mutex_unlock(&mix_mtx);
    return v;
}

void mix_cd_close(void)
{
    pthread_mutex_lock(&mix_mtx);
    cd_shutdown_locked();
    pthread_mutex_unlock(&mix_mtx);
}

void mix_render(int16_t *stereo, int frames)
{
    pthread_mutex_lock(&mix_mtx);
    render_locked(stereo, frames);
    pthread_mutex_unlock(&mix_mtx);
}

/* Clock mode: the mixer owes (now - clock_base) ms of audio; count it in frames so that frequent
 * calls with 0-1 ms deltas neither stall nor run ahead of real time. */

static void dump_write_pcm(const int16_t *stereo, int frames)
{
    if (!dump_fp || frames <= 0) return;
    size_t n = (size_t)frames * 2u * sizeof(int16_t);
    if (fwrite(stereo, 1, n, dump_fp) == n) dump_pcm_bytes += (uint32_t)n;
}

static void dump_ring_push(const int16_t *stereo, int frames)
{
    if (!dump_fp || frames <= 0) return;
    pthread_mutex_lock(&dump_mtx);
    int left = frames;
    while (left > 0) {
        uint32_t space = DUMP_RING_FRAMES - dump_ring_count;
        if (!space) break;
        int chunk = left;
        if ((uint32_t)chunk > space) chunk = (int)space;
        int room_to_end = (int)(DUMP_RING_FRAMES - dump_ring_w);
        if (chunk > room_to_end) chunk = room_to_end;
        memcpy(dump_ring + dump_ring_w * 2, stereo + (frames - left) * 2, (size_t)chunk * 2 * sizeof(int16_t));
        dump_ring_w = (dump_ring_w + (uint32_t)chunk) % DUMP_RING_FRAMES;
        dump_ring_count += (uint32_t)chunk;
        left -= chunk;
    }
    pthread_mutex_unlock(&dump_mtx);
}

static void dump_ring_drain(void)
{
    if (!dump_fp) return;
    static int16_t drain[DUMP_RING_FRAMES * 2];
    for (;;) {
        pthread_mutex_lock(&dump_mtx);
        uint32_t n = dump_ring_count;
        if (!n) {
            pthread_mutex_unlock(&dump_mtx);
            return;
        }
        if (n > DUMP_RING_FRAMES) n = DUMP_RING_FRAMES;
        int first = n;
        int room_to_end = (int)(DUMP_RING_FRAMES - dump_ring_r);
        if (first > room_to_end) first = room_to_end;
        memcpy(drain, dump_ring + dump_ring_r * 2, (size_t)first * 2 * sizeof(int16_t));
        if ((int)n > first)
            memcpy(drain + first * 2, dump_ring, (size_t)(n - (uint32_t)first) * 2 * sizeof(int16_t));
        dump_ring_r = (dump_ring_r + n) % DUMP_RING_FRAMES;
        dump_ring_count -= n;
        pthread_mutex_unlock(&dump_mtx);
        dump_write_pcm(drain, (int)n);
    }
}

static void dump_on_exit(void) { mix_dump_close(); }

static void device_audio_fill(int16_t *stereo, int frames, void *ud)
{
    (void)ud;
    mix_render(stereo, frames);
    dump_ring_push(stereo, frames);
}

static void service_advance(uint32_t now)
{
    if (device_open) return;
    if (!clock_ms) return;
    uint64_t due = (uint64_t)(uint32_t)(now - last_ms) * MIX_RATE / 1000u;
    if (due <= clock_frames_done) return;
    uint64_t want64 = due - clock_frames_done;
    int want = want64 > SVC_MAX_FRAMES ? SVC_MAX_FRAMES : (int)want64;
    static int16_t tmp[SVC_MAX_FRAMES * 2];
    cd_service_fill();
    pthread_mutex_lock(&mix_mtx);
    render_locked(tmp, want);
    clock_frames_done += (uint64_t)want;
    if (clock_frames_done >= (uint64_t)MIX_RATE * 60) { /* rebase every minute to keep now-last small */
        uint32_t secs = (uint32_t)(clock_frames_done / MIX_RATE);
        last_ms += secs * 1000u;
        clock_frames_done -= (uint64_t)secs * MIX_RATE;
    }
    pthread_mutex_unlock(&mix_mtx);
    dump_write_pcm(tmp, want);
}

void mix_service(void)
{
    cd_service_fill();
    if (device_open)
        dump_ring_drain();
    else
        service_advance(clock_ms ? clock_ms() : 0);
}

int mix_device_open(void)
{
    if (device_open) return 0;
    if (device_tried) return device_open ? 0 : -1;
    device_tried = 1;
    if (device_disabled) return -1;
    if (plat_audio_open(MIX_RATE, device_audio_fill, NULL) == 0) {
        device_open = 1;
        return 0;
    }
    return -1;
}

void mix_set_clock(uint32_t (*ticks_ms)(void))
{
    pthread_mutex_lock(&mix_mtx);
    clock_ms = ticks_ms;
    last_ms = ticks_ms ? ticks_ms() : 0;
    clock_frames_done = 0;
    pthread_mutex_unlock(&mix_mtx);
}

int mix_dump_open(const char *wav_path)
{
    if (!wav_path || dump_fp) return -1;
    FILE *f = fopen(wav_path, "wb");
    if (!f) return -1;
    WavHeader h;
    memcpy(h.riff, "RIFF", 4);
    h.riff_size = 36;
    memcpy(h.wave, "WAVE", 4);
    memcpy(h.fmt_id, "fmt ", 4);
    h.fmt_size = 16;
    h.audio_format = 1;
    h.channels = 2;
    h.sample_rate = MIX_RATE;
    h.byte_rate = MIX_RATE * 2u * sizeof(int16_t);
    h.block_align = 2u * (uint16_t)sizeof(int16_t);
    h.bits_per_sample = (uint16_t)(sizeof(int16_t) * 8);
    memcpy(h.data_id, "data", 4);
    h.data_size = 0;
    if (fwrite(&h, sizeof h, 1, f) != 1) {
        fclose(f);
        return -1;
    }
    dump_fp = f;
    dump_pcm_bytes = 0;
    dump_ring_r = dump_ring_w = dump_ring_count = 0;
    if (!dump_atexit_on) {
        dump_atexit_on = 1;
        atexit(dump_on_exit);
    }
    return 0;
}

void mix_dump_close(void)
{
    if (!dump_fp) return;
    long pos = ftell(dump_fp);
    if (pos >= 0 && dump_pcm_bytes > 0) {
        WavHeader h;
        memcpy(h.riff, "RIFF", 4);
        h.riff_size = 36 + dump_pcm_bytes;
        memcpy(h.wave, "WAVE", 4);
        memcpy(h.fmt_id, "fmt ", 4);
        h.fmt_size = 16;
        h.audio_format = 1;
        h.channels = 2;
        h.sample_rate = MIX_RATE;
        h.byte_rate = MIX_RATE * 2u * sizeof(int16_t);
        h.block_align = 2u * (uint16_t)sizeof(int16_t);
        h.bits_per_sample = (uint16_t)(sizeof(int16_t) * 8);
        memcpy(h.data_id, "data", 4);
        h.data_size = dump_pcm_bytes;
        fseek(dump_fp, 0, SEEK_SET);
        fwrite(&h, sizeof h, 1, dump_fp);
    }
    fclose(dump_fp);
    dump_fp = NULL;
    dump_pcm_bytes = 0;
}

void mix_disable_device(int on) { device_disabled = on ? 1 : 0; }