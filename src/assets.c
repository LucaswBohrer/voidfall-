/* VOIDFALL — assets.c
 * Loader de sprites (.rgba + manifest.txt) e de audio (WAV + mixer
 * proprio sobre SDL_OpenAudioDevice). Sem SDL_image / SDL_mixer:
 * o apt desta VM nao instala os -dev (libzstd com patch Hatch quebra
 * a cadeia), e o mesmo codigo sem dependencias extras compila igual
 * no PC e no Switch.
 */
#include "assets.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

/* ------------------------------------------------------------------ */
/* Sprites                                                             */
/* ------------------------------------------------------------------ */
SpriteSet sprites_load(SDL_Renderer *r, const char *dir)
{
    SpriteSet set = { NULL, 0 };
    char path[512];
    snprintf(path, sizeof(path), "%s/manifest.txt", dir);
    FILE *mf = fopen(path, "r");
    if (!mf) {
        fprintf(stderr, "[assets] sem manifest em %s — placeholders\n", dir);
        return set;
    }
    int cap = 32;
    set.frames = (SpriteFrame *)calloc((size_t)cap, sizeof(SpriteFrame));
    char name[48], file[64];
    int w, h, ax, ay;
    while (fscanf(mf, "%47s %d %d %d %d %63s", name, &w, &h, &ax, &ay, file) == 6) {
        if (set.count >= cap) {
            cap *= 2;
            set.frames = (SpriteFrame *)realloc(set.frames,
                                                (size_t)cap * sizeof(SpriteFrame));
        }
        SpriteFrame *f = &set.frames[set.count];
        memset(f, 0, sizeof(*f));
        snprintf(f->name, sizeof(f->name), "%s", name);
        f->w = w; f->h = h; f->ax = ax; f->ay = ay;
        snprintf(path, sizeof(path), "%s/%s", dir, file);
        FILE *fp = fopen(path, "rb");
        if (!fp) {
            fprintf(stderr, "[assets] frame nao encontrado: %s\n", path);
            continue;
        }
        size_t bytes = (size_t)w * (size_t)h * 4;
        Uint8 *px = (Uint8 *)malloc(bytes);
        if (!px || fread(px, 1, bytes, fp) != bytes) {
            fprintf(stderr, "[assets] frame incompleto: %s\n", path);
            free(px);
            fclose(fp);
            continue;
        }
        fclose(fp);
        SDL_Surface *s = SDL_CreateRGBSurfaceFrom(px, w, h, 32, w * 4,
                                                  0x000000FF, 0x0000FF00,
                                                  0x00FF0000, 0xFF000000);
        if (!s) {
            fprintf(stderr, "[assets] surface falhou: %s\n", name);
            free(px);
            continue;
        }
        f->tex = SDL_CreateTextureFromSurface(r, s);
        SDL_FreeSurface(s);
        free(px);
        if (!f->tex) {
            fprintf(stderr, "[assets] textura falhou: %s\n", name);
            continue;
        }
        SDL_SetTextureBlendMode(f->tex, SDL_BLENDMODE_BLEND);
        set.count++;
    }
    fclose(mf);
    printf("[assets] %d frames carregados de %s\n", set.count, dir);
    return set;
}

const SpriteFrame *sprites_find(SpriteSet *s, const char *name)
{
    if (!s) return NULL;
    for (int i = 0; i < s->count; i++)
        if (strcmp(s->frames[i].name, name) == 0)
            return &s->frames[i];
    return NULL;
}

void sprites_free(SpriteSet *s)
{
    if (!s) return;
    for (int i = 0; i < s->count; i++)
        if (s->frames[i].tex) SDL_DestroyTexture(s->frames[i].tex);
    free(s->frames);
    s->frames = NULL;
    s->count = 0;
}

void draw_frame(SDL_Renderer *r, const SpriteFrame *f, float feet_x,
                float feet_y, float height, bool flip)
{
    if (!f || !f->tex || f->h <= 0) return;
    float scale = height / (float)f->h;
    float dw = f->w * scale;
    float ax = f->ax * scale;
    float dx = flip ? (dw - ax) : ax;
    SDL_Rect dst = { (int)(feet_x - dx), (int)(feet_y - height),
                     (int)(dw + 0.5f), (int)(height + 0.5f) };
    SDL_RenderCopyEx(r, f->tex, NULL, &dst, 0, NULL,
                     flip ? SDL_FLIP_HORIZONTAL : SDL_FLIP_NONE);
}

/* ------------------------------------------------------------------ */
/* WAV PCM16 mono 44100 Hz                                             */
/* ------------------------------------------------------------------ */
static Uint16 rd16(const Uint8 *p) { return (Uint16)(p[0] | (p[1] << 8)); }
static Uint32 rd32(const Uint8 *p)
{
    return (Uint32)p[0] | ((Uint32)p[1] << 8) | ((Uint32)p[2] << 16) |
           ((Uint32)p[3] << 24);
}

bool wav_load(const char *path, WavData *out)
{
    memset(out, 0, sizeof(*out));
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        fprintf(stderr, "[audio] arquivo nao encontrado: %s\n", path);
        return false;
    }
    fseek(fp, 0, SEEK_END);
    long size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (size < 44) { fclose(fp); return false; }
    Uint8 *buf = (Uint8 *)malloc((size_t)size);
    if (!buf || fread(buf, 1, (size_t)size, fp) != (size_t)size) {
        free(buf);
        fclose(fp);
        return false;
    }
    fclose(fp);
    if (memcmp(buf, "RIFF", 4) != 0 || memcmp(buf + 8, "WAVE", 4) != 0) {
        fprintf(stderr, "[audio] nao e WAV: %s\n", path);
        free(buf);
        return false;
    }
    /* percorre os chunks: fmt, data (e ignora os demais) */
    size_t off = 12;
    int audio_fmt = -1, channels = 0, sample_rate = 0, bits = 0;
    const Uint8 *data = NULL;
    Uint32 data_len = 0;
    while (off + 8 <= (size_t)size) {
        Uint32 chunk_len = rd32(buf + off + 4);
        if (memcmp(buf + off, "fmt ", 4) == 0 && chunk_len >= 16) {
            audio_fmt = rd16(buf + off + 8);
            channels = rd16(buf + off + 10);
            sample_rate = (int)rd32(buf + off + 12);
            bits = rd16(buf + off + 22);
        } else if (memcmp(buf + off, "data", 4) == 0) {
            data = buf + off + 8;
            data_len = chunk_len;
        }
        off += 8 + chunk_len + (chunk_len & 1);
    }
    if (audio_fmt != 1 || bits != 16 || !data || data_len == 0) {
        fprintf(stderr, "[audio] WAV sem suporte (fmt=%d bits=%d): %s\n",
                audio_fmt, bits, path);
        free(buf);
        return false;
    }
    if (sample_rate != 44100)
        fprintf(stderr, "[audio] aviso: %s tem %d Hz (esperado 44100)\n",
                path, sample_rate);
    Uint32 total = data_len / (2 * (Uint32)channels);
    out->pcm = (Sint16 *)malloc(total * sizeof(Sint16));
    if (!out->pcm) { free(buf); return false; }
    if (channels == 1) {
        memcpy(out->pcm, data, total * sizeof(Sint16));
    } else {
        /* estereo -> mono (canal esquerdo) */
        const Sint16 *src = (const Sint16 *)data;
        for (Uint32 i = 0; i < total; i++)
            out->pcm[i] = src[i * (Uint32)channels];
    }
    out->frames = total;
    free(buf);
    return true;
}

void wav_free(WavData *w)
{
    if (!w) return;
    free(w->pcm);
    w->pcm = NULL;
    w->frames = 0;
}

/* ------------------------------------------------------------------ */
/* Motor de audio (SDL audio core)                                     */
/* ------------------------------------------------------------------ */
#define MAX_VOICES 6

typedef struct {
    const WavData *wav;
    Uint32 pos;
    bool active;
} Voice;

static SDL_AudioDeviceID g_dev = 0;
static bool g_audio_ok = false;
static float g_music_vol = 0.7f;
static float g_sfx_vol = 0.8f;
static const WavData *g_music = NULL;
static Uint32 g_music_pos = 0;
static Voice g_voices[MAX_VOICES];

static void audio_callback(void *userdata, Uint8 *stream, int len)
{
    (void)userdata;
    Sint16 *out = (Sint16 *)stream;
    int n = len / 2;
    memset(out, 0, (size_t)len);
    /* musica em loop */
    if (g_music && g_music->pcm && g_music->frames > 0) {
        for (int i = 0; i < n; i++) {
            out[i] += (Sint16)(g_music->pcm[g_music_pos] * g_music_vol * 0.9f);
            if (++g_music_pos >= g_music->frames) g_music_pos = 0;
        }
    }
    /* vozes de SFX */
    for (int v = 0; v < MAX_VOICES; v++) {
        Voice *vo = &g_voices[v];
        if (!vo->active || !vo->wav || !vo->wav->pcm) continue;
        for (int i = 0; i < n; i++) {
            if (vo->pos >= vo->wav->frames) { vo->active = false; break; }
            int s = out[i] + (int)(vo->wav->pcm[vo->pos] * g_sfx_vol);
            if (s > 32767) s = 32767;
            if (s < -32768) s = -32768;
            out[i] = (Sint16)s;
            vo->pos++;
        }
    }
}

bool audio_init(void)
{
    SDL_AudioSpec want, have;
    memset(&want, 0, sizeof(want));
    want.freq = 44100;
    want.format = AUDIO_S16SYS;
    want.channels = 1;
    want.samples = 2048;
    want.callback = audio_callback;
    g_dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (!g_dev) {
        fprintf(stderr, "[audio] sem dispositivo de audio: %s "
                        "(o jogo segue sem som)\n", SDL_GetError());
        g_audio_ok = false;
        return false;
    }
    g_audio_ok = true;
    SDL_PauseAudioDevice(g_dev, 0);
    printf("[audio] dispositivo aberto: %d Hz\n", have.freq);
    return true;
}

void audio_quit(void)
{
    if (g_dev) SDL_CloseAudioDevice(g_dev);
    g_dev = 0;
    g_audio_ok = false;
}

void audio_play_music(WavData *music)
{
    if (!g_audio_ok) return;
    SDL_LockAudioDevice(g_dev);
    g_music = music;
    g_music_pos = 0;
    SDL_UnlockAudioDevice(g_dev);
}

void audio_stop_music(void)
{
    if (!g_audio_ok) return;
    SDL_LockAudioDevice(g_dev);
    g_music = NULL;
    SDL_UnlockAudioDevice(g_dev);
}

void audio_play_sfx(WavData *sfx)
{
    if (!g_audio_ok || !sfx || !sfx->pcm || sfx->frames == 0) return;
    SDL_LockAudioDevice(g_dev);
    for (int v = 0; v < MAX_VOICES; v++) {
        if (!g_voices[v].active) {
            g_voices[v].wav = sfx;
            g_voices[v].pos = 0;
            g_voices[v].active = true;
            break;
        }
    }
    SDL_UnlockAudioDevice(g_dev);
}

void audio_set_music_vol(float v)
{
    if (v < 0) v = 0;
    if (v > 1) v = 1;
    g_music_vol = v;
}

void audio_set_sfx_vol(float v)
{
    if (v < 0) v = 0;
    if (v > 1) v = 1;
    g_sfx_vol = v;
}

bool audio_available(void) { return g_audio_ok; }
