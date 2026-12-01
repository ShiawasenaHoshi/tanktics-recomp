#pragma once
#include <stdint.h>
enum { MIX_RATE = 44100, MIX_SAMPLES = 16, MIX_STREAMS = 4 };
enum { SMP_FREE = 1, SMP_DONE = 2, SMP_PLAYING = 4, SMP_STOPPED = 8 };
enum { RB_PLAYING = 1, RB_PAUSED = 2, RB_STOPPED = 3 };

void mix_reset(void);                       /* всё в исходное состояние (для тестов) */
void mix_set_master(int vol127);
/* сэмплы: i = 0..15 */
void mix_sample_init(int i);                /* SMP_DONE, rate 22050, vol 127, pan 64, loop 1, данных нет */
void mix_sample_set_data(int i, const int16_t *pcm, uint32_t frames); /* копирует; mono16 */
void mix_sample_set_rate(int i, int hz);
void mix_sample_set_volume(int i, int vol127);
void mix_sample_set_pan(int i, int pan127);
void mix_sample_set_loop(int i, int count); /* 0 = бесконечно */
void mix_sample_start(int i);               /* с начала; SMP_PLAYING, если данные есть */
void mix_sample_end(int i);                 /* SMP_DONE */
int  mix_sample_status(int i);
int  mix_sample_rate(int i);
int  mix_sample_volume(int i);
/* потоки: WAV целиком в памяти */
int  mix_stream_open_wav(int i, const uint8_t *file, uint32_t len); /* 0 ок, -1 неподдерживаемый WAV */
void mix_stream_start(int i);
void mix_stream_pause(int i, int on);
void mix_stream_close(int i);
void mix_stream_set_volume(int i, int vol127);
int  mix_stream_status(int i);
/* CD */
int  mix_cd_open(const char *audio_dir);    /* читает tracks.txt; 0 ок, -1 нет */
int  mix_cd_tracks(void);
void mix_cd_track_info(int n, uint32_t *start_ms, uint32_t *end_ms); /* n = 1..tracks */
int  mix_cd_play(uint32_t start_ms, uint32_t end_ms); /* 1 ок, 0 нет такой дорожки */
void mix_cd_stop(void);
int  mix_cd_status(void);
uint32_t mix_cd_position(void);             /* мс по шкале диска */
void mix_cd_set_volume(int vol127);
int  mix_cd_volume(void);
void mix_cd_close(void);
/* вывод */
void mix_render(int16_t *stereo, int frames); /* колбэк устройства; берёт мьютекс */
void mix_service(void);                     /* поток игры: подкачка CD-буфера; без устройства — досчёт времени */
int  mix_device_open(void);                 /* лениво: plat_audio_open(MIX_RATE, ...); 0 ок */
void mix_set_clock(uint32_t (*ticks_ms)(void)); /* для режима без устройства и для тестов */
int  mix_dump_open(const char *wav_path);   /* всё, что смешано, пишется в WAV (заголовок обновляется при закрытии) */
void mix_dump_close(void);
void mix_disable_device(int on);            /* --no-audio / --headless */