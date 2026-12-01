#include "mixer.h"
#include "test.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static uint32_t fake_ms;

static uint32_t fake_clock(void) { return fake_ms; }

static int32_t rms_stereo(const int16_t *st, int frames)
{
    int64_t sum = 0;
    for (int i = 0; i < frames * 2; i++) {
        int32_t s = st[i];
        sum += (int64_t)s * s;
    }
    if (frames == 0) return 0;
    return (int32_t)sqrt((double)sum / (frames * 2));
}

static void put16le(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32le(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t make_wav(uint8_t *out, size_t cap, int ch, int rate, const int16_t *samples, int nframes)
{
    uint32_t data_bytes = (uint32_t)nframes * (uint32_t)ch * 2u;
    uint32_t need = 44u + data_bytes;
    if (cap < need) return 0;
    memcpy(out, "RIFF", 4);
    put32le(out + 4, 36u + data_bytes);
    memcpy(out + 8, "WAVE", 4);
    memcpy(out + 12, "fmt ", 4);
    put32le(out + 16, 16u);
    put16le(out + 20, 1);
    put16le(out + 22, (uint16_t)ch);
    put32le(out + 24, (uint32_t)rate);
    put32le(out + 28, (uint32_t)rate * (uint32_t)ch * 2u);
    put16le(out + 32, (uint16_t)(ch * 2));
    put16le(out + 34, 16);
    memcpy(out + 36, "data", 4);
    put32le(out + 40, data_bytes);
    for (int i = 0; i < nframes * ch; i++)
        put16le(out + 44 + (uint32_t)i * 2u, (uint16_t)samples[i]);
    return need;
}

int main(void)
{
    mix_reset();
    mix_set_clock(fake_clock);
    fake_ms = 0;

    int16_t pcm[22050];
    for (int i = 0; i < 22050; i++)
        pcm[i] = (int16_t)(10000 * ((i & 64) ? 1 : -1));

    mix_sample_init(0);
    mix_sample_set_data(0, pcm, 22050);
    mix_sample_set_rate(0, 22050);
    mix_sample_set_loop(0, 1);
    mix_sample_start(0);
    CHECK_EQ(mix_sample_status(0), SMP_PLAYING);

    static int16_t out[44100 * 4 * 2];
    mix_render(out, 44100);
    CHECK(mix_sample_status(0) == SMP_DONE);
    CHECK(rms_stereo(out, 44100) > 1000);

    mix_sample_init(1);
    mix_sample_set_data(1, pcm, 22050);
    mix_sample_set_volume(1, 0);
    mix_sample_start(1);
    memset(out, 0, sizeof out);
    mix_render(out, 1024);
    CHECK(rms_stereo(out, 1024) == 0);

    mix_sample_init(2);
    mix_sample_set_data(2, pcm, 64);
    mix_sample_set_rate(2, 22050);
    mix_sample_set_loop(2, 0);
    mix_sample_start(2);
    mix_render(out, 44100 * 4);
    CHECK_EQ(mix_sample_status(2), SMP_PLAYING);

    mix_sample_end(2);
    mix_sample_init(3);
    mix_sample_set_data(3, pcm, 22050);
    mix_sample_set_pan(3, 0);
    mix_sample_start(3);
    memset(out, 0, sizeof out);
    mix_render(out, 256);
    int32_t lr = 0, rr = 0;
    for (int i = 0; i < 256; i++) {
        lr += abs(out[i * 2]);
        rr += abs(out[i * 2 + 1]);
    }
    CHECK(lr > rr * 4);

    mix_sample_init(4);
    mix_sample_set_data(4, pcm, 8);
    mix_sample_start(4);
    pcm[0] = 0;
    memset(out, 0, sizeof out);
    mix_render(out, 64);
    CHECK(rms_stereo(out, 64) > 500);

    uint8_t wav[4096];
    int16_t wpcm[] = { 5000, -5000, 3000, -3000 };
    uint32_t wlen = make_wav(wav, sizeof wav, 2, 22050, wpcm, 2);
    CHECK(wlen > 0);
    CHECK_EQ(mix_stream_open_wav(0, wav, wlen), 0);
    mix_stream_start(0);
    CHECK_EQ(mix_stream_status(0), SMP_PLAYING);
    memset(out, 0, sizeof out);
    mix_render(out, 2000);
    CHECK_EQ(mix_stream_status(0), SMP_DONE);

    wlen = make_wav(wav, sizeof wav, 1, 44100, wpcm, 2);
    CHECK_EQ(mix_stream_open_wav(1, wav, wlen), 0);

    memcpy(wav + 20, "BAD ", 4);
    CHECK_EQ(mix_stream_open_wav(2, wav, wlen), -1);

    mix_sample_init(5);
    mix_sample_set_data(5, pcm, 100);
    mix_sample_set_loop(5, 1);
    mix_sample_start(5);
    fake_ms = 0;
    mix_set_clock(fake_clock);
    while (mix_sample_status(5) == SMP_PLAYING && fake_ms < 5000) {
        fake_ms += 50;
        mix_service();
    }
    CHECK_EQ(mix_sample_status(5), SMP_DONE);

    {
        char tmp[] = "/tmp/mixcdXXXXXX";
        CHECK(mkdtemp(tmp) != NULL);
        char tpath[512];
        snprintf(tpath, sizeof tpath, "%s/tracks.txt", tmp);
        FILE *tf = fopen(tpath, "w");
        CHECK(tf != NULL);
        fprintf(tf, "1 0 150\n2 150 75\n");
        fclose(tf);

        const int pcm_frames = 44100;
        snprintf(tpath, sizeof tpath, "%s/track02.pcm", tmp);
        FILE *pf = fopen(tpath, "wb");
        CHECK(pf != NULL);
        for (int i = 0; i < pcm_frames; i++) {
            int16_t l = (int16_t)(8000 * ((i & 64) ? 1 : -1));
            int16_t r = l;
            fwrite(&l, 2, 1, pf);
            fwrite(&r, 2, 1, pf);
        }
        fclose(pf);

        CHECK_EQ(mix_cd_open(tmp), 0);
        CHECK_EQ(mix_cd_tracks(), 2);
        uint32_t ts = 0, te = 0;
        mix_cd_track_info(2, &ts, &te);
        CHECK_EQ(ts, 2000u);
        CHECK_EQ(te, 3000u);
        CHECK_EQ(mix_cd_volume(), 127);

        CHECK_EQ(mix_cd_play(2000, 2500), 1);
        CHECK_EQ(mix_cd_status(), RB_PLAYING);
        uint32_t p0 = mix_cd_position();
        fake_ms = 0;
        mix_set_clock(fake_clock);
        while (mix_cd_status() == RB_PLAYING && fake_ms < 5000) {
            fake_ms += 10;
            mix_service();
        }
        CHECK(mix_cd_position() > p0);
        CHECK_EQ(mix_cd_status(), RB_STOPPED);

        mix_cd_set_volume(80);
        CHECK_EQ(mix_cd_volume(), 80);
        mix_set_master(0);
        CHECK_EQ(mix_cd_play(2000, 2500), 1);
        memset(out, 0, sizeof out);
        fake_ms = 0;
        while (mix_cd_status() == RB_PLAYING) {
            fake_ms += 10;
            mix_service();
            mix_render(out, 1024);
        }
        CHECK(rms_stereo(out, 1024) > 100);

        CHECK_EQ(mix_cd_play(2150, 2500), 1);
        CHECK_EQ(mix_cd_status(), RB_PLAYING);
        fake_ms = 0;
        while (mix_cd_status() == RB_PLAYING && fake_ms < 3000) {
            fake_ms += 10;
            mix_service();
        }
        CHECK_EQ(mix_cd_status(), RB_STOPPED);
        CHECK(mix_cd_position() >= 2490u);

        mix_cd_close();
    }

    TEST_MAIN_END;
}