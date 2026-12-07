/* VOIDFALL — assets.h
 * Carregamento de sprites (frames .rgba + manifest.txt, sem SDL_image)
 * e de audio (WAV PCM16 + mixer proprio sobre o audio core do SDL2,
 * sem SDL_mixer). Propositalmente sem dependencias extras: o mesmo
 * codigo compila no PC e no Switch homebrew.
 *
 * Sprites e audio sao arquivos separados, faceis de trocar: as sheets
 * v1 foram APROVADAS pelo Lucas (07/12); a trilha e os SFX ainda estao
 * pendentes de aprovacao dele — trocar o .wav/.rgba basta.
 */
#ifndef VOIDFALL_ASSETS_H
#define VOIDFALL_ASSETS_H

#include <SDL2/SDL.h>
#include <stdbool.h>

/* ------------------------------------------------------------------ */
/* Sprites                                                             */
/* ------------------------------------------------------------------ */
typedef struct {
    char name[48];
    SDL_Texture *tex;
    int w, h;      /* tamanho original do frame */
    int ax, ay;    /* ancora (pes) em pixels do frame */
} SpriteFrame;

typedef struct {
    SpriteFrame *frames;
    int count;
} SpriteSet;

/* Carrega <dir>/manifest.txt e os .rgba listados. Sem manifest ou sem
 * algum arquivo: retorna count 0 (o jogo usa os placeholders em codigo). */
SpriteSet sprites_load(SDL_Renderer *r, const char *dir);
const SpriteFrame *sprites_find(SpriteSet *s, const char *name);
void sprites_free(SpriteSet *s);

/* Desenha o frame com a ancora nos pes (feet_x, feet_y) do mundo, com
 * altura alvo em pixels. flip espelha em torno da ancora (o pe nao muda
 * de lugar). Se f for NULL, nao desenha nada. */
void draw_frame(SDL_Renderer *r, const SpriteFrame *f, float feet_x,
                float feet_y, float height, bool flip);

/* ------------------------------------------------------------------ */
/* Audio: WAV PCM16 mono 44100 Hz                                      */
/* ------------------------------------------------------------------ */
typedef struct {
    Sint16 *pcm;   /* amostras */
    Uint32 frames; /* numero de amostras */
} WavData;

bool wav_load(const char *path, WavData *out);
void wav_free(WavData *w);

/* Motor de audio: 1 trilha de musica em loop + ate 6 vozes de SFX.
 * Tudo no-op se nao houver dispositivo de audio (ex.: VM headless). */
bool audio_init(void);
void audio_quit(void);
void audio_play_music(WavData *music);   /* comeca (ou troca) o loop */
void audio_stop_music(void);
void audio_play_sfx(WavData *sfx);
void audio_set_music_vol(float v);       /* 0..1 */
void audio_set_sfx_vol(float v);         /* 0..1 */
bool audio_available(void);

#endif /* VOIDFALL_ASSETS_H */
