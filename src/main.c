/*
 * VOIDFALL — Capítulo 1: "Despertar nas Ruínas"
 * v0.3 — primeira versão "vestida": sprites reais das sheets v1
 * (APROVADAS pelo Lucas 07/12), tela inicial com menus, história no
 * jogo, trilha sonora e SFX autorais (ainda pendentes de aprovação
 * dele — arquivos separados em audio/, fáceis de trocar).
 * Multiplataforma (PC + Nintendo Switch homebrew)
 *
 * Build PC (Linux):  make -f Makefile.pc
 * Build Switch:      make            (gera voidfall.nro via devkitPro)
 *
 * Código único para os dois alvos: SDL2 + SDL2_ttf. As únicas diferenças
 * são guardadas por #ifdef __SWITCH__ (romfs, flags da janela).
 *
 * Controles APROVADOS pelo Lucas no OLED (07/12) — NÃO MUDAR o mapeamento:
 *   Mover: setas / analógico    Pular: Espaço / B    Atacar: X / Y
 *   Dash: Shift / L-R            Gancho: E / ZL (novo item, sem mudar nada)
 * Menus: setas / direcional para navegar, ENTER / START / A confirma,
 *   ESC / B volta.
 *
 * Sprites: frames .rgba carregados de assets/sprites (PC) ou
 * romfs:/sprites (Switch), com manifest.txt. Se algum arquivo faltar,
 * o jogo usa os placeholders em código (pixel maps) no lugar.
 * Audio: WAV PCM16 carregados de audio/ (PC) ou romfs:/audio (Switch),
 * tocados por um mixer próprio sobre o audio core do SDL2 (sem
 * SDL_mixer — o apt desta VM não instala os -dev).
 */
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include "assets.h"
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#ifdef __SWITCH__
#include <switch.h>
#endif

/* ------------------------------------------------------------------ */
/* Constantes                                                          */
/* ------------------------------------------------------------------ */
#define VIEW_W      960
#define VIEW_H      540
#define WORLD_W     7800
#define WORLD_H     540
#define FPS         60
#define GRAVITY     0.55f
#define MAX_FALL    14.0f
#define MOVE_SPEED  3.4f
#define AIR_SPEED   2.8f
#define JUMP_VEL    -12.0f
#define DASH_SPEED  9.0f
#define DASH_FRAMES 12
#define DASH_COOLDOWN 50
#define ATTACK_FRAMES 16
#define ATTACK_COOLDOWN 24
#define MAX_PARTICLES 192
#define MAX_PLATFORMS 32
#define MAX_ENEMIES 10   /* 4 patrulhas + ate 4 filhotes do chefe (+2 folga) */
#define MAX_BULLETS 16
#define MAX_RUNES 3
#define MAX_SCRAP 8
#define MAX_LASER_BOLTS 6
#define MAX_WEAPONS 6    /* tabela extensivel p/ os proximos capitulos */
#define MAX_ARMORS 6
#define MAX_CHESTS 3
#define MAX_NPCS 2
#define AURA_R 90        /* raio da aura corrompida do Guardiao */
#define LASER_COST 20    /* energia por tiro (0..100, recarrega sozinha) */
#define LASER_MAX_ENERGY 100
#define POTION_MAX 5     /* maximo de pocoes carregadas */
#define POTION_HEAL 4    /* meia-vidas curadas por pocao (= 2 coracoes) */
#define SCRAP_VALUE 5    /* moedas por ferro-velho (venda no cap. 2) */
#define RARE_SCRAP_VALUE 15
#define ARMOR_SCRAP_VALUE 40

typedef enum {
    ST_MENU, ST_OPTIONS, ST_CREDITS, ST_SUPPORT, ST_INTRO,
    ST_PLAY, ST_DEAD, ST_WIN, ST_LORE,
    ST_DIFFICULTY, ST_SLOTS, ST_INVENTORY, ST_DIALOG
} GameState;

/* Dificuldade (escolha no novo jogo; salva no slot). Nao e soulslike:
 * a morte nunca tira coletaveis — so volta ao checkpoint com tudo. */
typedef enum { DIFF_EASY = 0, DIFF_NORMAL = 1, DIFF_HARD = 2 } Difficulty;

/* HP do jogador em MEIAS-vidas (coracoes no HUD: cheio/meio/vazio).
 * Andarilho 5 coracoes, Sobrevivente 3, Pesadelo 2. */
static const int DIFF_MAX_HP[3]    = { 10, 6, 4 };
static const int DIFF_ENEMY_HP[3]  = { 2, 3, 4 };
static const int DIFF_BOSS_HP[3]   = { 4, 6, 8 };
/* dano por fonte, em meias-vidas (Pesadelo: golpe pesado = 1,5 coracao;
 * nunca mata de uma vez: com 2 coracoes, sobra meio coracao) */
static const int DIFF_DMG_HIT[3]   = { 1, 2, 2 };   /* contato / tiro */
static const int DIFF_DMG_SLAM[3]  = { 1, 2, 3 };   /* golpe pesado */
static const int DIFF_DMG_AURA[3]  = { 1, 2, 2 };   /* aura do chefe */
static const int DIFF_INVULN[3]    = { 90, 60, 45 };
static const int DIFF_FIRE_CD[3]   = { 200, 150, 100 };
static const float DIFF_CHASE[3]   = { 1.2f, 1.5f, 1.9f };
static const float DIFF_BOSS_WALK[3] = { 0.8f, 1.0f, 1.3f };
static const char *DIFF_NAMES[3]   = { "ANDARILHO", "SOBREVIVENTE", "PESADELO" };
static const char *DIFF_DESCS[3]   = {
    "Facil: mais coracoes, inimigos fracos",
    "Normal: o jogo como foi feito",
    "Dificil: desafiador, mas justo"
};

/* Configurações (salvas em save.dat junto com o checkpoint). */
typedef struct {
    int music_vol;   /* 0..10 */
    int sfx_vol;     /* 0..10 */
    int brightness;  /* 50..150 (%) */
    int quality;     /* 0 = alta, 1 = baixa */
    int lighting;    /* 0 = desligada, 1 = ligada */
} Settings;

/* ------------------------------------------------------------------ */
/* Pixel art em código (placeholders até chegarem os sprite sheets)   */
/* Legenda de cores:                                                   */
/*  '.' transparente  'K' manto  'C' borda do manto  'H' capuz        */
/*  'S' pele  'E' olho  'R' runa ciano  'M' metal  'D' metal escuro   */
/*  'T' espada teal  'B' sangue  'X' olho vermelho  'Y' ouro         */
/*  'W' branco  'G' verde musgo                                       */
/* ------------------------------------------------------------------ */
static const char *SPR_PLAYER[] = {
    ".....HHHHHH.....",
    "...HHHHHHHHHH...",
    "..HHHHHHHHHHHH..",
    "..HHHSSSSSSHHH..",
    "..HHHSSESSESHH..",
    "..HHHSSSSSSHHH..",
    "...HHSSSSSSHH...",
    "....SSSSSSSS....",
    "..KKKKKKKKKKKK..",
    ".KKKKRKKKKRKKKK.",
    ".MKKKKKKKKKKKKK.",
    ".MKKKKKKKKKKKKK.",
    ".KKKRKKKKKKRKKK.",
    "..KKKKKKKKKKKK..",
    "..KKKKKKKKKKKK..",
    "..KKKKKKKKKKKK..",
    "..KKK.KKKK.KKK..",
    "..KKK.KKKK.KKK..",
    "..DDD......DDD..",
    "..DDD......DDD..",
};
#define SPR_PLAYER_W 16
#define SPR_PLAYER_H 20

static const char *SPR_ROBOT[] = {
    ".....MMMMMM.....",
    "....MMMMMMMM....",
    "....MDDDDDDM....",
    "....MDXDDXDM....",
    "....MDDDDDDM....",
    ".....MMMMMM.....",
    "...MMMMMMMMMM...",
    "..MMMMMMMMMMMM..",
    "..MMDMMMMMMDMM..",
    "..MMDMMMMMMDMM..",
    "...MMMMMMMMMM...",
    "....MM....MM....",
    "....MM....MM....",
    "...DDD....DDD...",
};
#define SPR_ROBOT_W 16
#define SPR_ROBOT_H 14

static const char *SPR_RUNE2[] = {
    "....RR....",
    "...RWWC...",
    "..RWWWWC..",
    ".RWWWWWWC.",
    ".RWWWWWWC.",
    "..RWWWWC..",
    "...RWWC...",
    "....RR....",
    ".....C....",
};
#define SPR_RUNE_W 10
#define SPR_RUNE_H 9

static const char *SPR_HEART[] = {
    ".RR.RR.",
    "RRRRRRR",
    "RRRRRRR",
    ".RRRRR.",
    "..RRR..",
    "...R...",
};
#define SPR_HEART_W 7
#define SPR_HEART_H 6

/* Gancho de Plasma (item do cap. 1) */
static const char *SPR_HOOK[] = {
    "....TT......",
    "...T..T.....",
    "..T....T....",
    "..T....T....",
    "..T....T....",
    "..T....T....",
    "..T....T....",
    "...T..T.....",
    "....TT......",
    "...T..T.....",
    "..T....T....",
    "..T..TT.....",
};
#define SPR_HOOK_W 12
#define SPR_HOOK_H 12

/* Núcleo de Memória (lore) */
static const char *SPR_MEMORY[] = {
    ".....Y......",
    "....YYY.....",
    "...YYYYY....",
    "..YYWYYYY...",
    ".YYYYYYYYY..",
    "..YYYYYYY...",
    "...YYYYY....",
    "....YYY.....",
    ".....Y......",
};
#define SPR_MEMORY_W 11
#define SPR_MEMORY_H 9

static SDL_Color palette_color(char c)
{
    switch (c) {
        case 'K': return (SDL_Color){ 38, 38, 64, 255 };   /* manto escuro */
        case 'C': return (SDL_Color){ 52, 52, 84, 255 };   /* borda do manto */
        case 'H': return (SDL_Color){ 24, 24, 40, 255 };   /* capuz */
        case 'S': return (SDL_Color){ 232, 185, 138, 255 };/* pele */
        case 'E': return (SDL_Color){ 255, 255, 255, 255 };/* olho */
        case 'R': return (SDL_Color){ 0, 229, 255, 255 };  /* runa ciano */
        case 'M': return (SDL_Color){ 138, 143, 154, 255 };/* metal */
        case 'D': return (SDL_Color){ 74, 77, 87, 255 };   /* metal escuro */
        case 'T': return (SDL_Color){ 46, 230, 200, 255 }; /* espada teal */
        case 'B': return (SDL_Color){ 192, 32, 32, 255 };  /* sangue */
        case 'X': return (SDL_Color){ 255, 42, 42, 255 };  /* olho vermelho */
        case 'Y': return (SDL_Color){ 255, 215, 94, 255 }; /* ouro */
        case 'W': return (SDL_Color){ 240, 255, 255, 255 };/* branco */
        case 'G': return (SDL_Color){ 90, 140, 90, 255 };  /* musgo */
        default:  return (SDL_Color){ 0, 0, 0, 0 };
    }
}

/* ------------------------------------------------------------------ */
/* Estruturas                                                          */
/* ------------------------------------------------------------------ */
typedef struct { float x, y, w, h; } RectF;

typedef struct {
    float x, y, vx, vy;
    int w, h;
    int facing;          /* -1 esquerda, +1 direita */
    int hp, max_hp;
    bool on_ground;
    int coyote, jump_buffer;
    int dash_timer, dash_cd;
    int attack_timer, attack_cd;
    int invuln;          /* frames de invencibilidade após dano */
    bool dead;
    bool has_hook;       /* Gancho de Plasma obtido */
    bool grappling;      /* sendo puxado pelo gancho */
    float gx, gy;        /* ponto de ancoragem do gancho */
    int grapple_boost;   /* frames com vx preservado após soltar o gancho */
    int jumps_used;      /* 1 = pulo do chao, 2 = pulo duplo usado */
    bool air_action_used; /* 1 acao aerea por salto: pulo duplo OU dash */
} Player;

typedef enum { EN_PATROL, EN_SHOOTER } EnemyType;

typedef struct {
    float x, y;
    float min_x, max_x;
    float vx;
    int hp;
    bool alive;
    int flash;
    EnemyType type;
    int fire_cd;         /* atirador: frames até o próximo tiro */
    bool minion;         /* filhote invocado pelo Guardiao */
    bool chasing;        /* perseguindo o jogador */
    bool returning;      /* desistiu: voltando p/ a patrulha */
    float home_x;        /* ponto de patrulha (p/ onde voltar) */
} Enemy;

typedef struct {
    float x, y, vx;
    int life;
    bool alive;
} LaserBolt;             /* tiro da Arma Laser (jogador) */

typedef struct {
    float x, y;          /* posicao no mundo */
    int id;              /* 0 = nook secreto, 1 = plataforma A, 2 = arena */
    bool opened;
} Chest;

typedef struct {
    float x, y;
    const char *name;
    int kind;            /* 0 = sobrevivente, 1 = mercador */
    float day_x, night_x;   /* sobrevivente: trabalho / descanso */
    float patrol_min, patrol_max; /* mercador: vai e volta */
    float vx;            /* direcao atual da patrulha */
} NPC;

/* Armas — tabela extensivel (capitulos futuros adicionam linhas). */
typedef struct {
    const char *name;
    int dmg;             /* dano por golpe em HP de inimigo */
    bool ranged;         /* false = espada (corpo a corpo) */
} WeaponDef;
static const WeaponDef WEAPONS[MAX_WEAPONS] = {
    { "Espada de Energia", 1, false },
    { "Espada Runica", 2, false },
    { "Arma Laser", 1, true },
    { NULL, 0, false }, { NULL, 0, false }, { NULL, 0, false }
};
#define W_SWORD 0
#define W_RUNIC 1
#define W_LASER 2

/* Armaduras — defesa em meias-vidas por golpe (min. 1 de dano sempre). */
typedef struct {
    const char *name;
    int def;
    int value;           /* valor de venda (cap. 2, Refugio de Ferro) */
} ArmorDef;
static const ArmorDef ARMORS[MAX_ARMORS] = {
    { "Sem armadura", 0, 0 },
    { "Armadura de Sucata", 1, ARMOR_SCRAP_VALUE },
    { NULL, 0, 0 }, { NULL, 0, 0 }, { NULL, 0, 0 }, { NULL, 0, 0 }
};
#define A_NONE 0
#define A_SCRAP 1

typedef struct {
    float x, y, vx, vy;
    int life;
    bool alive;
} Bullet;

typedef struct {
    float x, y, vx, vy;
    int life, max_life;
    SDL_Color color;
    int size;
} Particle;

typedef struct {
    float x, y, w, h;
    bool active;         /* porta do Núcleo: desativa quando o puzzle abre */
} Platform;

typedef struct {
    float x, y, w, h;
    SDL_Color color;
    int order;           /* posição na sequência correta (0,1,2) */
    bool pressed;
} Plate;

typedef enum { B_WALK, B_TELEGRAPH, B_CHARGE, B_WINDUP, B_SLAM, B_STUNNED, B_DEAD } BossState;

typedef struct {
    float x, y;
    int w, h;
    int hp;
    bool dead;
    BossState state;
    int state_timer;
    int dir;             /* -1 esquerda, +1 direita */
    int flash;
    bool slam_hit_done;  /* o golpe pesado já causou dano neste ciclo */
    int next_spawn_hp;   /* proximo HP em que invoca filhotes (max-2, -2...) */
} Boss;

/* Checkpoint: tudo que o jogador já conquistou quando o checkpoint foi
 * salvo. Morrer volta para o último checkpoint com o progresso mantido
 * (nada de soulslike: runas, ferro e coletáveis NUNCA se perdem). */
typedef struct {
    float px, py;
    int hp;              /* em meias-vidas */
    int max_hp;          /* em meias-vidas (dificuldade + coracao secreto) */
    int rune_count;
    bool rune_taken[MAX_RUNES];
    int scrap;
    bool scrap_taken[MAX_SCRAP];
    bool memory_taken;
    bool puzzle_solved;
    int puzzle_step;
    bool boss_dead;
    bool has_hook;
    int difficulty;
    int weapons_owned;   /* bitmask (bit i = arma i) */
    int armors_owned;    /* bitmask */
    int weapon;          /* arma equipada */
    int armor;           /* armadura equipada */
    int potions;
    int relic_count;
    int rare_scrap;
    bool secret_lit[3];  /* runas do puzzle secreto */
    bool secret_heart;   /* coracao antigo ja coletado */
    bool chest_open[MAX_CHESTS];
    int laser_energy_max;
} Checkpoint;

typedef struct {
    SDL_Window *window;
    SDL_Renderer *renderer;
    TTF_Font *font_big;    /* 64px — título */
    TTF_Font *font_med;    /* 24px — textos */
    TTF_Font *font_small;  /* 16px — HUD */
    SDL_Texture *tex_player;
    SDL_Texture *tex_robot;
    SDL_Texture *tex_rune;
    SDL_Texture *tex_heart;
    SDL_Texture *tex_slash;
    SDL_Texture *tex_hook;
    SDL_Texture *tex_memory;
    SDL_Texture *tex_vignette;  /* vinheta de iluminacao (pre-renderizada) */
    SDL_GameController *pad;
    GameState state;
    /* v0.3 — sprites reais, audio, menus, save */
    SpriteSet sprites;
    bool sprites_ok;
    SpriteSet scenery;   /* tileset + fundo em parallax */
    bool scenery_ok;
    SpriteSet laser_set; /* arma laser (arte aprovada) */
    bool laser_ok;
    SpriteSet logo_set;  /* logo VOIDFALL (banner do titulo) */
    bool logo_ok;
    SpriteSet items_set; /* itens v1 (pocao, armadura, espada, ferro, bau, runa) */
    bool items_ok;
    WavData wav_music, wav_sword, wav_jump, wav_hurt, wav_pickup;
    WavData wav_die, wav_grapple, wav_boss_hit, wav_boss_die;
    WavData wav_click, wav_door, wav_laser;
    Settings settings;
    bool has_save;       /* existe algum slot ocupado */
    int menu_sel;        /* item selecionado no menu principal */
    int opt_sel;         /* linha selecionada nas opcoes */
    int intro_page;      /* pagina da intro (0..2) */
    int shot_mode;       /* 0 = normal, 1 = menu, 2 = intro, 3 = inventario,
                          * 4 = dialogo, 5 = teste do buraco final */
    int shot_frames;     /* frames renderizados no modo --shot-* */
    /* dificuldade + slots (3) */
    int difficulty;      /* Difficulty */
    int slot;            /* slot atual (1..3, 0 = nenhum) */
    int diff_sel;        /* dificuldade selecionada na tela */
    int slots_sel;       /* slot selecionado na tela */
    int slots_mode;      /* 0 = novo jogo, 1 = continuar */
    bool slot_occupied[3];
    int slot_diff[3];    /* dificuldade de cada slot */
    int slot_runes[3];   /* runas de cada slot */
    float slot_x[3];     /* x do checkpoint de cada slot (p/ a secao) */
    int slot_time[3];    /* tempo de jogo (frames) de cada slot */
    /* inventario / equipamento */
    int weapons_owned;   /* bitmask */
    int armors_owned;    /* bitmask */
    int weapon;          /* arma equipada */
    int armor;           /* armadura equipada */
    int potions;
    int relic_count;
    int rare_scrap;
    float laser_energy;  /* 0..laser_energy_max (recarrega sozinha) */
    int laser_energy_max;
    int laser_cd;        /* frames ate o proximo tiro */
    int inv_sel;         /* linha selecionada no inventario */
    /* mundo: segredos, baus, NPCs, dia/noite */
    bool secret_lit[3];
    bool secret_heart;   /* coracao antigo coletado */
    bool secret_reward;  /* coracao antigo revelado (aguardando coleta) */
    RectF secret_heart_pos;
    Chest chests[MAX_CHESTS];
    NPC npcs[MAX_NPCS];
    int time_min;        /* relogio do mundo (min 0..1439; comeca 09:00) */
    /* dialogo */
    int dialog_npc;      /* indice do NPC em conversa */
    int dialog_line;     /* linha atual */
    int dialog_shop;     /* 0 = falas, 1 = pergunta de compra, 2 = resultado */
    /* chefe */
    int boss_max_hp;     /* por dificuldade */
    Player player;
    Enemy enemies[MAX_ENEMIES];
    int n_enemies;
    Bullet bullets[MAX_BULLETS];
    LaserBolt laser_bolts[MAX_LASER_BOLTS];
    Particle particles[MAX_PARTICLES];
    Platform platforms[MAX_PLATFORMS];
    int n_platforms;
    int door_idx;          /* porta do Núcleo (abre com o puzzle) */
    RectF runes[MAX_RUNES];
    bool rune_taken[MAX_RUNES];
    RectF scrap[MAX_SCRAP];
    bool scrap_taken[MAX_SCRAP];
    RectF memory;          /* núcleo de memória (lore) */
    bool memory_taken;
    Plate plates[3];
    int puzzle_step;       /* 0..3 (3 = resolvido) */
    bool puzzle_solved;
    Boss boss;
    bool boss_active;      /* jogador entrou na arena */
    RectF hook_pickup;     /* Gancho de Plasma no chão após o chefe */
    bool hook_pickup_active;
    RectF laser_pickup;    /* Arma Laser (opcional, plataforma nas Ruinas) */
    bool laser_pickup_active;
    RectF sword_pickup;    /* Espada Runica (opcional, plataforma nas Ruinas) */
    bool sword_pickup_active;
    RectF relic_pickup;    /* Reliquia Antiga (opcional, secao A) */
    bool relic_pickup_active;
    RectF secret_stones[3]; /* runas do puzzle secreto (plataformas da B) */
    float anchor_x, anchor_y;  /* ponto de gancho (anel ciano) */
    RectF goal;            /* portão de saída do capítulo */
    float cam_x;
    int frames;            /* frames desde o início da fase */
    int rune_count;
    int scrap_count;
    int intro_timer;       /* banner do capítulo 1 */
    char message[192];     /* banner de evento (mensagem grande) */
    int msg_timer;
    bool seen_b, seen_c;   /* banners das seções B e C já mostrados */
    Checkpoint checkpoint; /* último checkpoint salvo */
    bool zl_prev;          /* ZL (Switch): borda de subida do gatilho */
    bool zr_prev;          /* ZR (Switch): troca de arma */
    bool smoke;            /* modo --smoke: piloto automático p/ teste */
    int smoke_frames;
    const char *shot_file; /* --shot <arquivo>: salva screenshot BMP ao fim */
    int smoke_stall;       /* frames sem progredir (p/ pular no piloto) */
    int smoke_jump_hold;   /* frames segurando o pulo (pulo variável) */
    float smoke_last_x;
    int smoke_plate_wait;  /* piloto: frames parado sobre a placa-alvo */
    bool debug_kit;        /* --debug-kit: laser/espada/armadura/pocoes */
    int gap_mode;          /* --test-gap: 1 = pulo duplo, 2 = dash no ar */
    int playtime;          /* tempo total de jogo (frames, nao zera) */
} Game;

/* ------------------------------------------------------------------ */
/* Level — Ruínas de Aeth, capítulo 1 (v0.2: 3 seções, 7800 px)       */
/*                                                                     */
/* Seção A — Despertar (x 0–2400): tutorial, 1 runa, 1 inimigo.       */
/* Seção B — Ruínas (x 2400–4800): 2 runas, memória, ferro-velho,     */
/*   3 inimigos (1 atirador).                                         */
/* Seção C — Sala do Núcleo (x 4800–7800): puzzle das placas, arena   */
/*   do Guardião Enferrujado, Gancho de Plasma, saída.                */
/* ------------------------------------------------------------------ */
/* Aplica a dificuldade aos valores que dependem dela (chamado no novo
 * jogo e antes de cada level_build; o checkpoint restaura o resto). */
static void apply_difficulty(Game *g)
{
    if (g->difficulty < 0 || g->difficulty > 2) g->difficulty = DIFF_NORMAL;
    g->boss_max_hp = DIFF_BOSS_HP[g->difficulty];
    g->player.max_hp = DIFF_MAX_HP[g->difficulty];
}

static const char *section_name(float x)
{
    if (x < 2400) return "Despertar";
    if (x < 4800) return "Ruinas de Aeth";
    if (x < 5900) return "Sala do Nucleo";
    if (x < 7100) return "Arena do Guardiao";
    return "Saida";
}

static void level_build(Game *g)
{
    g->n_platforms = 0;
    Platform *p = g->platforms;
#define ADD_PLAT(_x,_y,_w,_h) \
    do { p[g->n_platforms++] = (Platform){ (_x), (_y), (_w), (_h), true }; } while (0)
    /* chão — seção A (2 buracos de 90px: pulo corrido folgado) */
    ADD_PLAT(0,    500, 700,  40);
    ADD_PLAT(790,  500, 710,  40);
    ADD_PLAT(1590, 500, 810,  40);
    /* chão — seção B (2 buracos de 120px) */
    ADD_PLAT(2400, 500, 600,  40);
    ADD_PLAT(3120, 500, 680,  40);
    ADD_PLAT(3920, 500, 880,  40);
    /* chão — seção C (contínuo: puzzle + arena) */
    ADD_PLAT(4800, 500, 2300, 40);
    /* plataforma de saída (depois do buraco final de 350px: só de gancho) */
    ADD_PLAT(7450, 500, 350,  40);
    /* plataformas flutuantes — seção A */
    ADD_PLAT(250,  420, 140, 24);
    ADD_PLAT(480,  340, 140, 24);
    ADD_PLAT(900,  410, 160, 24);
    ADD_PLAT(1150, 330, 140, 24);
    /* (1450,420) ficava SOBRE o arco do pulo do buraco 2 (1500–1590):
     * o jogador batia a cabeça nela e o pulo morria — o piloto morria
     * no buraco 25 vezes seguidas. Plataforma movida para depois do
     * buraco, sobre chão seguro. */
    ADD_PLAT(1650, 420, 120, 24);
    ADD_PLAT(1750, 350, 160, 24);
    ADD_PLAT(2050, 420, 140, 24);
    /* plataformas flutuantes — seção B */
    ADD_PLAT(2550, 420, 140, 24);
    ADD_PLAT(2750, 340, 140, 24);
    ADD_PLAT(3300, 420, 140, 24);
    ADD_PLAT(3500, 340, 140, 24);
    ADD_PLAT(3700, 260, 140, 24);
    ADD_PLAT(4100, 410, 160, 24);
    ADD_PLAT(4300, 330, 140, 24);
    ADD_PLAT(4550, 420, 120, 24);
    /* porta do Núcleo: parede que só abre quando o puzzle é resolvido */
    g->door_idx = g->n_platforms;
    ADD_PLAT(5780, 200, 24, 300);
#undef ADD_PLAT

    /* fragmentos de runa: todos no caminho principal */
    g->runes[0] = (RectF){ 600,  462, 20, 28 };
    g->runes[1] = (RectF){ 3400, 462, 20, 28 };
    g->runes[2] = (RectF){ 4400, 462, 20, 28 };
    for (int i = 0; i < MAX_RUNES; i++) g->rune_taken[i] = false;

    /* ferro-velho (moeda): nas plataformas, fora do caminho óbvio */
    g->scrap[0] = (RectF){ 300,  392, 14, 14 };
    g->scrap[1] = (RectF){ 520,  312, 14, 14 };
    g->scrap[2] = (RectF){ 950,  382, 14, 14 };
    g->scrap[3] = (RectF){ 1200, 302, 14, 14 };
    g->scrap[4] = (RectF){ 2600, 392, 14, 14 };
    g->scrap[5] = (RectF){ 3550, 312, 14, 14 };
    g->scrap[6] = (RectF){ 3750, 232, 14, 14 };
    g->scrap[7] = (RectF){ 4350, 302, 14, 14 };
    for (int i = 0; i < MAX_SCRAP; i++) g->scrap_taken[i] = false;

    /* núcleo de memória (lore): no alto, na plataforma mais alta da B */
    g->memory = (RectF){ 3740, 224, 24, 28 };
    g->memory_taken = false;

    /* inimigos (HP por dificuldade; patrulha persegue — ver update_play) */
    int ehp = DIFF_ENEMY_HP[g->difficulty];
    g->n_enemies = 4;
    g->enemies[0] = (Enemy){ 1100, 472, 880, 1360, 1.0f, ehp, true, 0, EN_PATROL, 0, false, false, false, 1100 };
    g->enemies[1] = (Enemy){ 2700, 472, 2450, 2950, 1.0f, ehp, true, 0, EN_PATROL, 0, false, false, false, 2700 };
    g->enemies[2] = (Enemy){ 3550, 312, 3550, 3550, 0.0f, ehp, true, 0, EN_SHOOTER, DIFF_FIRE_CD[g->difficulty], false, false, false, 3550 };
    g->enemies[3] = (Enemy){ 4300, 472, 4000, 4700, 1.0f, ehp, true, 0, EN_PATROL, 0, false, false, false, 4300 };
    for (int i = 0; i < MAX_BULLETS; i++) g->bullets[i].alive = false;
    for (int i = 0; i < MAX_LASER_BOLTS; i++) g->laser_bolts[i].alive = false;

    /* --- exploracao opcional (mundo aberto estilo Elden Ring, cap. 1) ---
     * Tudo fora do caminho principal; o jogador que nao consegue o chefe
     * volta aqui para ficar mais forte antes de tentar de novo. */
    /* Arma Laser: plataforma (2750,340), nas Ruinas */
    g->laser_pickup = (RectF){ 2790, 300, 28, 28 };
    g->laser_pickup_active = true;
    /* Espada Runica (dano 2): plataforma (4100,410), nas Ruinas */
    g->sword_pickup = (RectF){ 4140, 372, 28, 28 };
    g->sword_pickup_active = true;
    /* Reliquia Antiga (colecao, nao vendavel): plataforma (2050,420) */
    g->relic_pickup = (RectF){ 2090, 382, 24, 24 };
    g->relic_pickup_active = true;
    /* Puzzle secreto: 3 runas escondidas nas plataformas altas da B.
     * Acender as 3 revela um Coracao Antigo (+1 coracao maximo) no nook. */
    g->secret_stones[0] = (RectF){ 3520, 312, 18, 18 };
    g->secret_stones[1] = (RectF){ 3720, 232, 18, 18 };
    g->secret_stones[2] = (RectF){ 4320, 302, 18, 18 };
    for (int i = 0; i < 3; i++) g->secret_lit[i] = false;
    g->secret_heart = false;
    g->secret_reward = false;
    g->secret_heart_pos = (RectF){ 4600, 452, 24, 24 };
    /* Baus: 0 = nook secreto (parede falsa em x 4450), 1 = plataforma A,
     * 2 = arena do chefe. Conteudo: ver open_chest(). */
    g->chests[0] = (Chest){ 4620, 464, 0, false };
    g->chests[1] = (Chest){ 1790, 312, 1, false };
    g->chests[2] = (Chest){ 7000, 464, 2, false };
    /* NPCs: Doru trabalha nas Ruinas de dia e descansa a noite;
     * Vess, o mercador, circula entre x 3000 e 4500. */
    g->npcs[0] = (NPC){ 2600, 458, "Doru, o Catador", 0,
                        2600, 3400, 0, 0, 0 };
    g->npcs[1] = (NPC){ 3400, 458, "Vess, o Mercador", 1,
                        0, 0, 3000, 4500, 0.4f };

    /* puzzle das placas — a ordem certa está desenhada na parede:
     * ciano (B) -> ouro (C) -> vermelho (A). */
    g->plates[0] = (Plate){ 5050, 472, 60, 28, { 192, 32, 32, 255 }, 2, false }; /* A vermelha */
    g->plates[1] = (Plate){ 5250, 472, 60, 28, { 0, 229, 255, 255 }, 0, false }; /* B ciano   */
    g->plates[2] = (Plate){ 5450, 472, 60, 28, { 255, 215, 94, 255 }, 1, false }; /* C ouro    */
    g->puzzle_step = 0;
    g->puzzle_solved = false;

    /* mini-chefe: Guardião Enferrujado (arena x 5900–7100) */
    g->boss.x = 6600; g->boss.y = 416;
    g->boss.w = 96; g->boss.h = 84;
    g->boss.hp = g->boss_max_hp; g->boss.dead = false;
    g->boss.state = B_WALK; g->boss.state_timer = 90;
    g->boss.dir = -1; g->boss.flash = 0; g->boss.slam_hit_done = false;
    /* invoca 2 filhotes a cada 2 de HP perdido (max. 4 ativos) */
    g->boss.next_spawn_hp = g->boss_max_hp - 2;
    g->boss_active = false;

    g->hook_pickup_active = false;
    g->hook_pickup = (RectF){ 0, 0, 24, 24 };
    g->anchor_x = 7330; g->anchor_y = 320;   /* anel ciano sobre o buraco final */

    g->goal = (RectF){ 7700, 380, 44, 120 };   /* portão de saída do capítulo */

    g->player.x = 60; g->player.y = 440;
    g->player.vx = 0; g->player.vy = 0; g->player.grapple_boost = 0; g->player.grappling = false;
    g->player.w = 28; g->player.h = 42;
    g->player.facing = 1;
    g->player.hp = g->player.max_hp;
    g->player.on_ground = false;
    g->player.coyote = 0; g->player.jump_buffer = 0;
    g->player.dash_timer = 0; g->player.dash_cd = 0;
    g->player.attack_timer = 0; g->player.attack_cd = 0;
    g->player.invuln = 0; g->player.dead = false;
    g->player.has_hook = false; g->player.grappling = false; g->player.grapple_boost = 0;
    g->player.jumps_used = 0; g->player.air_action_used = false;
    g->laser_cd = 0;

    g->cam_x = 0;
    g->frames = 0;
    g->rune_count = 0;
    g->scrap_count = 0;
    g->intro_timer = 240;   /* 4s de banner */
    g->msg_timer = 0;
    g->message[0] = '\0';
    g->seen_b = false; g->seen_c = false;
    g->smoke_plate_wait = 0;
    memset(g->particles, 0, sizeof(g->particles));
}

/* ------------------------------------------------------------------ */
/* Checkpoints                                                         */
/* ------------------------------------------------------------------ */
static void save_game(Game *g);   /* definido na secao de save/load */
static void save_checkpoint(Game *g)
{
    Checkpoint *c = &g->checkpoint;
    c->px = g->player.x; c->py = g->player.y;
    c->hp = g->player.hp;
    c->max_hp = g->player.max_hp;
    c->rune_count = g->rune_count;
    memcpy(c->rune_taken, g->rune_taken, sizeof(c->rune_taken));
    c->scrap = g->scrap_count;
    memcpy(c->scrap_taken, g->scrap_taken, sizeof(c->scrap_taken));
    c->memory_taken = g->memory_taken;
    c->puzzle_solved = g->puzzle_solved;
    c->puzzle_step = g->puzzle_step;
    c->boss_dead = g->boss.dead;
    c->has_hook = g->player.has_hook;
    c->difficulty = g->difficulty;
    c->weapons_owned = g->weapons_owned;
    c->armors_owned = g->armors_owned;
    c->weapon = g->weapon;
    c->armor = g->armor;
    c->potions = g->potions;
    c->relic_count = g->relic_count;
    c->rare_scrap = g->rare_scrap;
    memcpy(c->secret_lit, g->secret_lit, sizeof(c->secret_lit));
    c->secret_heart = g->secret_heart;
    for (int i = 0; i < MAX_CHESTS; i++)
        c->chest_open[i] = g->chests[i].opened;
    c->laser_energy_max = g->laser_energy_max;
    save_game(g);   /* auto-save em disco a cada checkpoint */
}

static void restore_checkpoint(Game *g)
{
    Checkpoint *c = &g->checkpoint;
    g->difficulty = c->difficulty;
    apply_difficulty(g);
    g->player.x = c->px; g->player.y = c->py;
    g->player.vx = 0; g->player.vy = 0;
    g->player.max_hp = c->max_hp > 0 ? c->max_hp : DIFF_MAX_HP[g->difficulty];
    g->player.hp = c->hp > 0 ? c->hp : g->player.max_hp;
    if (g->player.hp > g->player.max_hp) g->player.hp = g->player.max_hp;
    g->player.dead = false;
    g->player.invuln = DIFF_INVULN[g->difficulty];
    g->player.grappling = false;
    g->player.grapple_boost = 0;
    g->player.jumps_used = 0;
    g->player.air_action_used = false;
    g->player.has_hook = c->has_hook;
    g->rune_count = c->rune_count;
    memcpy(g->rune_taken, c->rune_taken, sizeof(g->rune_taken));
    g->scrap_count = c->scrap;
    memcpy(g->scrap_taken, c->scrap_taken, sizeof(g->scrap_taken));
    g->memory_taken = c->memory_taken;
    g->puzzle_solved = c->puzzle_solved;
    g->puzzle_step = c->puzzle_step;
    g->platforms[g->door_idx].active = !c->puzzle_solved;
    /* placas pressionadas: reconstroi a partir do passo atual */
    for (int i = 0; i < 3; i++)
        g->plates[i].pressed = (g->plates[i].order < c->puzzle_step);
    g->boss.dead = c->boss_dead;
    g->boss_active = false;
    if (c->boss_dead) {
        g->boss.hp = 0;
        g->boss.state = B_DEAD;
    } else {
        g->boss.hp = g->boss_max_hp;
        g->boss.state = B_WALK;
        g->boss.state_timer = 90;
        g->boss.x = 6600; g->boss.y = 416;
        g->boss.next_spawn_hp = g->boss_max_hp - 2;
    }
    /* Gancho: se o chefe esta morto e o jogador ainda nao tem o
     * gancho, o drop volta no chao (senao, morrer depois de matar o
     * chefe tornava o capitulo impossivel de vencer — o gancho sumia
     * e nao havia como atravessar o buraco final). */
    if (c->boss_dead && !c->has_hook) {
        g->hook_pickup = (RectF){ g->boss.x + 36, 460, 24, 24 };
        g->hook_pickup_active = true;
    } else {
        g->hook_pickup_active = false;
    }
    for (int i = 0; i < MAX_BULLETS; i++) g->bullets[i].alive = false;
    for (int i = 0; i < MAX_LASER_BOLTS; i++) g->laser_bolts[i].alive = false;
    /* inventario / equipamento (morte nao tira nada) */
    g->weapons_owned = c->weapons_owned;
    g->armors_owned = c->armors_owned;
    g->weapon = c->weapon;
    g->armor = c->armor;
    g->potions = c->potions;
    g->relic_count = c->relic_count;
    g->rare_scrap = c->rare_scrap;
    g->laser_energy_max = c->laser_energy_max > 0 ? c->laser_energy_max
                                                  : LASER_MAX_ENERGY;
    g->laser_energy = g->laser_energy_max;
    g->laser_cd = 0;
    /* pickups opcionais: some se ja foi coletado (antes do checkpoint) */
    g->laser_pickup_active = !(c->weapons_owned & (1 << W_LASER));
    g->sword_pickup_active = !(c->weapons_owned & (1 << W_RUNIC));
    g->relic_pickup_active = (c->relic_count == 0);
    memcpy(g->secret_lit, c->secret_lit, sizeof(g->secret_lit));
    g->secret_heart = c->secret_heart;
    g->secret_reward = !c->secret_heart &&
        c->secret_lit[0] && c->secret_lit[1] && c->secret_lit[2];
    for (int i = 0; i < MAX_CHESTS; i++)
        g->chests[i].opened = c->chest_open[i];
    /* NPCs voltam para a posicao da hora atual */
    g->npcs[0].x = (g->time_min >= 360 && g->time_min < 1080)
                   ? g->npcs[0].day_x : g->npcs[0].night_x;
    /* a câmera volta para o checkpoint */
    g->cam_x = g->player.x + g->player.w / 2 - VIEW_W / 2;
    if (g->cam_x < 0) g->cam_x = 0;
    if (g->cam_x > WORLD_W - VIEW_W) g->cam_x = WORLD_W - VIEW_W;
}

/* ------------------------------------------------------------------ */
/* Save / configurações (v0.3)                                         */
/* 3 slots (save1/2/3.dat) com dificuldade + checkpoint + inventario;  */
/* settings.dat separado (global). Auto-save a cada checkpoint e ao    */
/* derrotar o chefe. No Switch os arquivos ficam no SD (sdmc:/switch/ */
/* — pasta do homebrew; o jogo tolera falha de escrita e segue).       */
/* ------------------------------------------------------------------ */
static void slot_path(int slot, char *buf, size_t n)
{
#ifdef __SWITCH__
    snprintf(buf, n, "sdmc:/switch/voidfall_save%d.dat", slot);
#else
    snprintf(buf, n, "save%d.dat", slot);
#endif
}

static void settings_path(char *buf, size_t n)
{
#ifdef __SWITCH__
    snprintf(buf, n, "sdmc:/switch/voidfall_settings.dat");
#else
    snprintf(buf, n, "settings.dat");
#endif
}

static void settings_apply_audio(Game *g)
{
    audio_set_music_vol(g->settings.music_vol / 10.0f);
    audio_set_sfx_vol(g->settings.sfx_vol / 10.0f);
}

static void settings_clamp(Game *g)
{
    Settings *s = &g->settings;
    if (s->music_vol < 0) s->music_vol = 0;
    if (s->music_vol > 10) s->music_vol = 10;
    if (s->sfx_vol < 0) s->sfx_vol = 0;
    if (s->sfx_vol > 10) s->sfx_vol = 10;
    if (s->brightness < 50) s->brightness = 50;
    if (s->brightness > 150) s->brightness = 150;
    if (s->quality < 0) s->quality = 0;
    if (s->quality > 1) s->quality = 1;
    if (s->lighting < 0) s->lighting = 0;
    if (s->lighting > 1) s->lighting = 1;
}

static void save_settings(Game *g)
{
    char path[128];
    settings_path(path, sizeof(path));
    FILE *fp = fopen(path, "w");
    if (!fp) return;
    Settings *s = &g->settings;
    fprintf(fp, "VOIDFALLSET\n%d %d %d %d %d\n",
            s->music_vol, s->sfx_vol, s->brightness, s->quality, s->lighting);
    fclose(fp);
}

static bool load_settings(Game *g)
{
    char path[128];
    settings_path(path, sizeof(path));
    FILE *fp = fopen(path, "r");
    if (!fp) return false;
    char magic[16] = { 0 };
    Settings *s = &g->settings;
    bool ok = false;
    if (fscanf(fp, "%15s", magic) == 1 && strcmp(magic, "VOIDFALLSET") == 0) {
        int v[5];
        if (fscanf(fp, "%d %d %d %d %d", &v[0], &v[1], &v[2], &v[3], &v[4]) == 5) {
            s->music_vol = v[0]; s->sfx_vol = v[1]; s->brightness = v[2];
            s->quality = v[3]; s->lighting = v[4];
            ok = true;
        }
    }
    fclose(fp);
    if (ok) settings_clamp(g);
    return ok;
}

static void save_game(Game *g)
{
    if (g->slot < 1 || g->slot > 3) return;   /* sem jogo ativo: nada a salvar */
    char path[128];
    slot_path(g->slot, path, sizeof(path));
    FILE *fp = fopen(path, "w");
    if (!fp) return;
    Checkpoint *c = &g->checkpoint;
    fprintf(fp, "VOIDFALL3\n%d %d\n", c->difficulty, g->playtime);
    fprintf(fp, "%f %f %d %d %d %d %d %d %d %d %d\n",
            c->px, c->py, c->hp, c->max_hp, c->rune_count, c->scrap,
            c->memory_taken ? 1 : 0, c->puzzle_solved ? 1 : 0,
            c->puzzle_step, c->boss_dead ? 1 : 0, c->has_hook ? 1 : 0);
    fprintf(fp, "%d %d %d %d %d %d %d %d %d %d %d\n",
            c->rune_taken[0] ? 1 : 0, c->rune_taken[1] ? 1 : 0,
            c->rune_taken[2] ? 1 : 0,
            c->scrap_taken[0] ? 1 : 0, c->scrap_taken[1] ? 1 : 0,
            c->scrap_taken[2] ? 1 : 0, c->scrap_taken[3] ? 1 : 0,
            c->scrap_taken[4] ? 1 : 0, c->scrap_taken[5] ? 1 : 0,
            c->scrap_taken[6] ? 1 : 0, c->scrap_taken[7] ? 1 : 0);
    fprintf(fp, "%d %d %d %d %d %d %d\n",
            c->weapons_owned, c->armors_owned, c->weapon, c->armor,
            c->potions, c->relic_count, c->rare_scrap);
    fprintf(fp, "%d %d %d %d %d %d %d %d\n",
            c->secret_lit[0] ? 1 : 0, c->secret_lit[1] ? 1 : 0,
            c->secret_lit[2] ? 1 : 0, c->secret_heart ? 1 : 0,
            c->chest_open[0] ? 1 : 0, c->chest_open[1] ? 1 : 0,
            c->chest_open[2] ? 1 : 0, c->laser_energy_max);
    fclose(fp);
    printf("[save] slot %d salvo (secao: %s, runas %d/3)\n",
           g->slot, section_name(c->px), c->rune_count);
}

/* Le um slot para um Checkpoint (sem aplicar ao jogo). */
static bool load_slot_file(int slot, Checkpoint *c, int *playtime)
{
    char path[128];
    slot_path(slot, path, sizeof(path));
    FILE *fp = fopen(path, "r");
    if (!fp) return false;
    char magic[16] = { 0 };
    bool ok = false;
    *playtime = 0;
    if (fscanf(fp, "%15s", magic) == 1 && strcmp(magic, "VOIDFALL3") == 0) {
        int diff, pt;
        if (fscanf(fp, "%d %d", &diff, &pt) == 2) {
            c->difficulty = diff;
            *playtime = pt;
            int mt, ps, bd, hk;
            if (fscanf(fp, "%f %f %d %d %d %d %d %d %d %d %d",
                       &c->px, &c->py, &c->hp, &c->max_hp, &c->rune_count,
                       &c->scrap, &mt, &ps, &c->puzzle_step, &bd, &hk) == 11) {
                c->memory_taken = mt != 0;
                c->puzzle_solved = ps != 0;
                c->boss_dead = bd != 0;
                c->has_hook = hk != 0;
                int rt[3], st[8];
                if (fscanf(fp, "%d %d %d %d %d %d %d %d %d %d %d",
                           &rt[0], &rt[1], &rt[2], &st[0], &st[1], &st[2],
                           &st[3], &st[4], &st[5], &st[6], &st[7]) == 11) {
                    for (int i = 0; i < 3; i++) c->rune_taken[i] = rt[i] != 0;
                    for (int i = 0; i < 8; i++) c->scrap_taken[i] = st[i] != 0;
                    int sl[3], sh, co[3], lem;
                    if (fscanf(fp, "%d %d %d %d %d %d %d",
                               &c->weapons_owned, &c->armors_owned, &c->weapon,
                               &c->armor, &c->potions, &c->relic_count,
                               &c->rare_scrap) == 7 &&
                        fscanf(fp, "%d %d %d %d %d %d %d %d",
                               &sl[0], &sl[1], &sl[2], &sh, &co[0], &co[1],
                               &co[2], &lem) == 8) {
                        for (int i = 0; i < 3; i++) c->secret_lit[i] = sl[i] != 0;
                        c->secret_heart = sh != 0;
                        for (int i = 0; i < 3; i++) c->chest_open[i] = co[i] != 0;
                        c->laser_energy_max = lem;
                        ok = true;
                    }
                }
            }
        }
    }
    fclose(fp);
    return ok;
}

/* Carrega um slot e entra no jogo (continua do checkpoint). */
static bool load_slot(Game *g, int slot)
{
    Checkpoint c;
    memset(&c, 0, sizeof(c));
    int playtime = 0;
    if (!load_slot_file(slot, &c, &playtime)) return false;
    g->slot = slot;
    g->checkpoint = c;
    g->difficulty = c.difficulty;
    apply_difficulty(g);
    level_build(g);
    g->playtime = playtime;   /* level_build zera frames; playtime e separado */
    restore_checkpoint(g);
    printf("[save] slot %d carregado (secao: %s, runas %d/3, %s)\n",
           slot, section_name(c.px), c.rune_count, DIFF_NAMES[g->difficulty]);
    return true;
}

/* Escaneia os 3 slots p/ a tela de slots (ocupado? dificuldade? secao?). */
static void scan_slots(Game *g)
{
    g->has_save = false;
    for (int i = 0; i < 3; i++) {
        Checkpoint c;
        memset(&c, 0, sizeof(c));
        int playtime = 0;
        g->slot_occupied[i] = load_slot_file(i + 1, &c, &playtime);
        if (g->slot_occupied[i]) {
            g->has_save = true;
            g->slot_diff[i] = c.difficulty;
            g->slot_runes[i] = c.rune_count;
            g->slot_x[i] = c.px;
            g->slot_time[i] = playtime;
        }
    }
}

/* (load_save do formato antigo save.dat unico foi removido: os saves
 * agora sao 3 slots VOIDFALL3 via load_slot/scan_slots.) */

/* ------------------------------------------------------------------ */
/* Menus (v0.3)                                                        */
/* ------------------------------------------------------------------ */
#define MENU_ITEMS 6
#define OPT_ITEMS 6

/* Input — mapeamento APROVADO no OLED, não mudar.
 * (typedef movido para ca: as funcoes de update de menu, definidas
 * antes da secao de input, desreferenciam Input.) */
typedef struct Input {
    bool left, right, jump_held, jump_pressed;
    bool attack_pressed, dash_pressed, grapple_pressed, start_pressed;
    bool swap_pressed;   /* Q (PC) / ZR (Switch): troca de arma */
    bool potion_pressed; /* F (PC) / Y (Switch): usar pocao */
    /* menus: bordas de subida (só disparam uma vez por toque) */
    bool up_pressed, down_pressed, menu_left, menu_right;
    bool confirm_pressed, back_pressed;
} Input;

extern bool g_quit;   /* definido apos input_poll; o menu usa p/ SAIR */
static void show_msg(Game *g, const char *text, int frames);

static void start_new_game(Game *g, int slot, int diff)
{
    g->slot = slot;
    g->difficulty = diff;
    apply_difficulty(g);
    g->weapons_owned = (1 << W_SWORD);
    g->armors_owned = (1 << A_NONE);
    g->weapon = W_SWORD;
    g->armor = A_NONE;
    g->potions = 0;
    g->relic_count = 0;
    g->rare_scrap = 0;
    g->laser_energy_max = LASER_MAX_ENERGY;
    g->laser_energy = (float)LASER_MAX_ENERGY;
    g->laser_cd = 0;
    g->time_min = 540;   /* 09:00 */
    g->playtime = 0;
    level_build(g);
    save_checkpoint(g);   /* checkpoint inicial: o despertar */
    scan_slots(g);
    g->intro_page = 0;
    g->state = ST_INTRO;
    printf("[jogo] novo jogo: slot %d, %s\n", slot, DIFF_NAMES[diff]);
}

static void update_menu(Game *g, Input *in)
{
    if (in->up_pressed) {
        g->menu_sel = (g->menu_sel + MENU_ITEMS - 1) % MENU_ITEMS;
        audio_play_sfx(&g->wav_click);
    }
    if (in->down_pressed) {
        g->menu_sel = (g->menu_sel + 1) % MENU_ITEMS;
        audio_play_sfx(&g->wav_click);
    }
    if (!in->confirm_pressed) return;
    audio_play_sfx(&g->wav_click);
    switch (g->menu_sel) {
        case 0: /* NOVO JOGO — escolhe a dificuldade primeiro */
            g->diff_sel = DIFF_NORMAL;
            g->state = ST_DIFFICULTY;
            break;
        case 1: /* CONTINUAR — escolhe o slot */
            if (g->has_save) {
                g->slots_mode = 1;
                g->slots_sel = 0;
                g->state = ST_SLOTS;
            }
            break;
        case 2: g->opt_sel = 0; g->state = ST_OPTIONS; break;
        case 3: g->state = ST_CREDITS; break;
        case 4: g->state = ST_SUPPORT; break;
        case 5: g_quit = true; break;
    }
}

static void update_difficulty(Game *g, Input *in)
{
    /* 0..2 = dificuldades, 3 = voltar */
    if (in->up_pressed) {
        g->diff_sel = (g->diff_sel + 3) % 4;
        audio_play_sfx(&g->wav_click);
    }
    if (in->down_pressed) {
        g->diff_sel = (g->diff_sel + 1) % 4;
        audio_play_sfx(&g->wav_click);
    }
    if (in->back_pressed) { g->state = ST_MENU; return; }
    if (!in->confirm_pressed) return;
    audio_play_sfx(&g->wav_click);
    if (g->diff_sel == 3) { g->state = ST_MENU; return; }
    g->slots_mode = 0;
    g->slots_sel = 0;
    g->state = ST_SLOTS;
}

static void update_slots(Game *g, Input *in)
{
    if (in->up_pressed) {
        g->slots_sel = (g->slots_sel + 2) % 3;
        audio_play_sfx(&g->wav_click);
    }
    if (in->down_pressed) {
        g->slots_sel = (g->slots_sel + 1) % 3;
        audio_play_sfx(&g->wav_click);
    }
    if (in->back_pressed) {
        g->state = (g->slots_mode == 0) ? ST_DIFFICULTY : ST_MENU;
        return;
    }
    if (!in->confirm_pressed) return;
    int slot = g->slots_sel + 1;
    if (g->slots_mode == 1) {
        /* continuar: so slots ocupados */
        if (!g->slot_occupied[g->slots_sel]) return;
        audio_play_sfx(&g->wav_click);
        if (load_slot(g, slot)) {
            g->state = ST_PLAY;
            g->intro_timer = 180;
            char buf[128];
            snprintf(buf, sizeof(buf), "%s — %s",
                     section_name(g->player.x), DIFF_NAMES[g->difficulty]);
            show_msg(g, buf, 180);
        }
    } else {
        /* novo jogo: o slot escolhido e (re)comecado */
        audio_play_sfx(&g->wav_click);
        start_new_game(g, slot, g->diff_sel);
    }
}

/* Inventario (pause): armas, armaduras, itens. Confirmar equipa a arma /
 * armadura ou usa a pocao. Estruturado p/ mais armas e armaduras. */
static void update_inventory(Game *g, Input *in)
{
    /* conta as linhas visiveis (armas e armaduras que o jogador tem) */
    int rows = 0;
    for (int w = 0; w < MAX_WEAPONS; w++)
        if (WEAPONS[w].name && (g->weapons_owned & (1 << w))) rows++;
    for (int a = 0; a < MAX_ARMORS; a++)
        if (ARMORS[a].name && (g->armors_owned & (1 << a))) rows++;
    rows += 5;   /* pocao, runa, memoria, reliquia, ferro-velho (+raro) */
    if (in->up_pressed) {
        g->inv_sel = (g->inv_sel + rows - 1) % rows;
        audio_play_sfx(&g->wav_click);
    }
    if (in->down_pressed) {
        g->inv_sel = (g->inv_sel + 1) % rows;
        audio_play_sfx(&g->wav_click);
    }
    if (in->back_pressed) {
        g->state = ST_PLAY;
        save_checkpoint(g);   /* pausa tambem salva o inventario */
        return;
    }
    if (!in->confirm_pressed) return;
    /* descobre qual linha e a selecionada (mesma ordem do render) */
    int idx = g->inv_sel;
    for (int w = 0; w < MAX_WEAPONS; w++) {
        if (!WEAPONS[w].name || !(g->weapons_owned & (1 << w))) continue;
        if (idx == 0) {
            if (g->weapon != w) {
                g->weapon = w;
                audio_play_sfx(&g->wav_click);
                printf("[jogo] arma equipada: %s\n", WEAPONS[w].name);
            }
            return;
        }
        idx--;
    }
    for (int a = 0; a < MAX_ARMORS; a++) {
        if (!ARMORS[a].name || !(g->armors_owned & (1 << a))) continue;
        if (idx == 0) {
            if (g->armor != a) {
                g->armor = a;
                audio_play_sfx(&g->wav_click);
                printf("[jogo] armadura equipada: %s\n", ARMORS[a].name);
            }
            return;
        }
        idx--;
    }
    if (idx == 0) {
        /* pocao: usar */
        if (g->potions > 0 && g->player.hp < g->player.max_hp) {
            g->potions--;
            g->player.hp += POTION_HEAL;
            if (g->player.hp > g->player.max_hp) g->player.hp = g->player.max_hp;
            audio_play_sfx(&g->wav_pickup);
            printf("[jogo] pocao usada no inventario (restam %d)\n", g->potions);
        }
        return;
    }
    /* runa / memoria / reliquia / ferro-velho: so informacao */
    (void)idx;
}

/* Falas dos NPCs (mudam com o progresso e com dia/noite). */
static int dialog_lines(Game *g, const char ***out)
{
    static const char *doru_day_alive[] = {
        "Doru, o Catador: 'Cuidado la na frente. O Guardiao nao dorme.'",
        "Doru: 'Ele so fica atordoado depois do golpe pesado. Ai e a hora.'",
        "Doru: 'Se nao der conta dele, explore. Tem coisa boa escondida.'",
        "Doru: 'Vi uma parede rachada la na frente... parece oca. E um brilho numa plataforma alta.'",
    };
    static const char *doru_night_alive[] = {
        "Doru, o Catador: 'A noite as Ruinas ficam piores. Descanso aqui.'",
        "Doru: 'De dia eu cato ferro-velho. De noite, nem os robos andam tanto.'",
    };
    static const char *doru_dead[] = {
        "Doru, o Catador: 'Voce derrubou o Guardiao?! Entao e verdade...'",
        "Doru: 'O caminho pro Nucleo ta aberto. Vai la e descobre quem fez isso.'",
        "Doru: 'Se precisar de ferro-velho, eu to sempre por aqui.'",
    };
    static const char *vess_alive[] = {
        "Vess, o Mercador: 'Pocoes, pocoes! Cura na hora, sem efeito colateral.'",
        "Vess: 'Troco por ferro-velho. 3 por uma pocao. Negocio justo, ne?'",
    };
    static const char *vess_dead[] = {
        "Vess, o Mercador: 'Ouvi dizer que o Guardiao caiu. Bons tempos voltando?'",
        "Vess: 'Pocoes, pocoes! Aproveita que o caminho ta livre.'",
    };
    NPC *npc = &g->npcs[g->dialog_npc];
    bool is_day = (g->time_min >= 360 && g->time_min < 1080);
    if (npc->kind == 0) {
        if (g->boss.dead) { *out = doru_dead; return 3; }
        if (is_day) { *out = doru_day_alive; return 4; }
        *out = doru_night_alive; return 2;
    }
    if (g->boss.dead) { *out = vess_dead; return 2; }
    *out = vess_alive; return 2;
}

static void update_dialog(Game *g, Input *in)
{
    NPC *npc = &g->npcs[g->dialog_npc];
    if (in->back_pressed) { g->state = ST_PLAY; return; }
    if (!in->confirm_pressed) return;
    audio_play_sfx(&g->wav_click);
    if (npc->kind == 1 && g->dialog_shop == 0) {
        /* mercador: depois das falas, abre a pergunta de compra */
        const char **lines = NULL;
        int n = dialog_lines(g, &lines);
        if (g->dialog_line >= n - 1) {
            g->dialog_shop = 1;
            return;
        }
        g->dialog_line++;
        return;
    }
    if (npc->kind == 1 && g->dialog_shop == 1) {
        /* comprar pocao por 3 ferro-velho (max. 5 carregadas)
         * resultado: 2 = comprou, 3 = mochila cheia, 4 = ferro insuficiente */
        if (g->scrap_count >= 3 && g->potions < POTION_MAX) {
            g->scrap_count -= 3;
            g->potions++;
            g->dialog_shop = 2;
            save_checkpoint(g);
            printf("[jogo] pocao comprada (ferro-velho: %d)\n", g->scrap_count);
        } else if (g->potions >= POTION_MAX) {
            g->dialog_shop = 3;
        } else {
            g->dialog_shop = 4;
        }
        return;
    }
    if (npc->kind == 1 && g->dialog_shop >= 2) {
        g->state = ST_PLAY;
        return;
    }
    const char **lines = NULL;
    int n = dialog_lines(g, &lines);
    if (g->dialog_line < n - 1) g->dialog_line++;
    else g->state = ST_PLAY;
}

static void update_options(Game *g, Input *in)
{
    Settings *s = &g->settings;
    if (in->up_pressed) {
        g->opt_sel = (g->opt_sel + OPT_ITEMS - 1) % OPT_ITEMS;
        audio_play_sfx(&g->wav_click);
    }
    if (in->down_pressed) {
        g->opt_sel = (g->opt_sel + 1) % OPT_ITEMS;
        audio_play_sfx(&g->wav_click);
    }
    int d = 0;
    if (in->menu_left) d = -1;
    if (in->menu_right) d = 1;
    if (d != 0) {
        switch (g->opt_sel) {
            case 0:
                s->music_vol += d;
                settings_clamp(g);
                settings_apply_audio(g);
                break;
            case 1:
                s->sfx_vol += d;
                settings_clamp(g);
                settings_apply_audio(g);
                break;
            case 2:
                s->brightness += d * 10;
                settings_clamp(g);
                break;
            case 3: s->quality = 1 - s->quality; break;
            case 4: s->lighting = 1 - s->lighting; break;
            default: break;
        }
        audio_play_sfx(&g->wav_click);
    }
    if (in->confirm_pressed && g->opt_sel == OPT_ITEMS - 1) {
        save_game(g);
        g->state = ST_MENU;
        audio_play_sfx(&g->wav_click);
    }
    if (in->back_pressed) {
        save_game(g);
        g->state = ST_MENU;
    }
}

static void update_intro(Game *g, Input *in)
{
    if (!in->confirm_pressed && !in->back_pressed) return;
    audio_play_sfx(&g->wav_click);
    if (g->intro_page < 2) {
        g->intro_page++;
    } else {
        g->state = ST_PLAY;
    }
}

static void update_lore(Game *g, Input *in)
{
    if (in->confirm_pressed || in->back_pressed) {
        audio_play_sfx(&g->wav_click);
        g->state = ST_PLAY;
    }
}

static void update_text_screen(Game *g, Input *in)
{
    if (in->confirm_pressed || in->back_pressed) {
        audio_play_sfx(&g->wav_click);
        g->state = ST_MENU;
    }
}

/* ------------------------------------------------------------------ */
/* Utilidades de desenho                                               */
/* ------------------------------------------------------------------ */
static SDL_Texture *texture_from_map(SDL_Renderer *r, const char **rows,
                                     int w, int h)
{
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32,
                                                    SDL_PIXELFORMAT_RGBA32);
    if (!s) return NULL;
    Uint32 *px = (Uint32 *)s->pixels;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            char c = rows[y][x];
            if (c == '.' || c == ' ') { px[y * w + x] = 0; continue; }
            SDL_Color col = palette_color(c);
            px[y * w + x] = SDL_MapRGBA(s->format, col.r, col.g, col.b, col.a);
        }
    }
    SDL_Texture *t = SDL_CreateTextureFromSurface(r, s);
    SDL_FreeSurface(s);
    if (t) SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    return t;
}

/* Arco de golpe da espada (teal), gerado por trigonometria. */
static SDL_Texture *make_slash_texture(SDL_Renderer *r)
{
    const int S = 64;
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, S, S, 32,
                                                    SDL_PIXELFORMAT_RGBA32);
    if (!s) return NULL;
    Uint32 *px = (Uint32 *)s->pixels;
    memset(px, 0, (size_t)S * S * 4);
    for (int a = -75; a <= 15; a++) {
        double rad = a * M_PI / 180.0;
        for (int rad_i = 18; rad_i <= 30; rad_i++) {
            int x = S / 2 + (int)(cos(rad) * rad_i);
            int y = S / 2 + (int)(sin(rad) * rad_i);
            if (x >= 0 && x < S && y >= 0 && y < S) {
                Uint8 alpha = (Uint8)(255 - (rad_i - 18) * 18);
                px[y * S + x] = SDL_MapRGBA(s->format, 46, 230, 200, alpha);
            }
        }
    }
    SDL_Texture *t = SDL_CreateTextureFromSurface(r, s);
    SDL_FreeSurface(s);
    if (t) SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    return t;
}

static void draw_text(Game *g, TTF_Font *font, const char *text,
                      int x, int y, SDL_Color color, bool centered)
{
    if (!font || !text) return;
    SDL_Surface *s = TTF_RenderUTF8_Blended(font, text, color);
    if (!s) return;
    SDL_Texture *t = SDL_CreateTextureFromSurface(g->renderer, s);
    SDL_Rect dst = { x, y, s->w, s->h };
    if (centered) dst.x = x - s->w / 2;
    SDL_RenderCopy(g->renderer, t, NULL, &dst);
    SDL_DestroyTexture(t);
    SDL_FreeSurface(s);
}

static void show_msg(Game *g, const char *text, int frames)
{
    snprintf(g->message, sizeof(g->message), "%s", text);
    g->msg_timer = frames;
}

static void spawn_burst(Game *g, float x, float y, SDL_Color c, int n,
                        float speed)
{
    for (int i = 0; i < n; i++) {
        for (int j = 0; j < MAX_PARTICLES; j++) {
            if (g->particles[j].life <= 0) {
                Particle *p = &g->particles[j];
                p->x = x; p->y = y;
                float a = (float)(rand() % 360) * (float)M_PI / 180.0f;
                float v = speed * (0.4f + (float)(rand() % 100) / 100.0f);
                p->vx = cosf(a) * v;
                p->vy = sinf(a) * v - 1.5f;
                p->life = p->max_life = 25 + rand() % 25;
                p->color = c;
                p->size = 2 + rand() % 3;
                break;
            }
        }
    }
}

/* ------------------------------------------------------------------ */
/* Física / colisão                                                    */
/* ------------------------------------------------------------------ */
static bool rects_overlap(float ax, float ay, float aw, float ah,
                          float bx, float by, float bw, float bh)
{
    return ax < bx + bw && ax + aw > bx && ay < by + bh && ay + ah > by;
}

static void move_and_collide(Game *g, Player *pl)
{
    /* eixo X (plataformas inativas — porta aberta — não colidem) */
    pl->x += pl->vx;
    for (int i = 0; i < g->n_platforms; i++) {
        Platform *p = &g->platforms[i];
        if (!p->active) continue;
        if (rects_overlap(pl->x, pl->y, pl->w, pl->h, p->x, p->y, p->w, p->h)) {
            if (pl->vx > 0) pl->x = p->x - pl->w;
            else if (pl->vx < 0) pl->x = p->x + p->w;
            pl->vx = 0;
        }
    }
    if (pl->x < 0) { pl->x = 0; pl->vx = 0; }
    if (pl->x > WORLD_W - pl->w) { pl->x = WORLD_W - pl->w; pl->vx = 0; }

    /* eixo Y */
    pl->y += pl->vy;
    pl->on_ground = false;
    for (int i = 0; i < g->n_platforms; i++) {
        Platform *p = &g->platforms[i];
        if (!p->active) continue;
        if (rects_overlap(pl->x, pl->y, pl->w, pl->h, p->x, p->y, p->w, p->h)) {
            if (pl->vy > 0) { pl->y = p->y - pl->h; pl->on_ground = true; }
            else if (pl->vy < 0) { pl->y = p->y + p->h; }
            pl->vy = 0;
        }
    }
}

static bool ground_ahead(Game *g, float x, float y)
{
    /* há chão logo abaixo de (x, y)? usado pelo piloto automático. */
    for (int i = 0; i < g->n_platforms; i++) {
        Platform *p = &g->platforms[i];
        if (!p->active) continue;
        if (x >= p->x && x <= p->x + p->w && y >= p->y - 4 && y <= p->y + 30)
            return true;
    }
    return false;
}

/* ------------------------------------------------------------------ */
/* Input — leitura do teclado/controle (typedef movido p/ antes dos  */
/* updates de menu; o mapeamento continua o APROVADO no OLED)         */
/* ------------------------------------------------------------------ */
static void input_poll(Game *g, Input *in)
{
    memset(in, 0, sizeof(*in));
    const Uint8 *keys = SDL_GetKeyboardState(NULL);
    if (keys[SDL_SCANCODE_LEFT] || keys[SDL_SCANCODE_A]) in->left = true;
    if (keys[SDL_SCANCODE_RIGHT] || keys[SDL_SCANCODE_D]) in->right = true;
    in->jump_held = keys[SDL_SCANCODE_SPACE] || keys[SDL_SCANCODE_Z] ||
                    keys[SDL_SCANCODE_K];

    if (g->pad) {
        SDL_GameControllerUpdate();
        if (SDL_GameControllerGetButton(g->pad, SDL_CONTROLLER_BUTTON_DPAD_LEFT))
            in->left = true;
        if (SDL_GameControllerGetButton(g->pad, SDL_CONTROLLER_BUTTON_DPAD_RIGHT))
            in->right = true;
        Sint16 ax = SDL_GameControllerGetAxis(g->pad, SDL_CONTROLLER_AXIS_LEFTX);
        if (ax < -12000) in->left = true;
        if (ax > 12000) in->right = true;
        if (SDL_GameControllerGetButton(g->pad, SDL_CONTROLLER_BUTTON_A))
            in->jump_held = true;
        /* ZL = gancho (gatilho analógico: borda de subida) */
        bool zl = SDL_GameControllerGetAxis(g->pad,
                    SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 16000;
        if (zl && !g->zl_prev) in->grapple_pressed = true;
        g->zl_prev = zl;
        /* ZR = troca de arma (borda de subida) */
        bool zr = SDL_GameControllerGetAxis(g->pad,
                    SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 16000;
        if (zr && !g->zr_prev) in->swap_pressed = true;
        g->zr_prev = zr;
    }

    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        if (ev.type == SDL_QUIT) {
            extern bool g_quit;
            g_quit = true;
        } else if (ev.type == SDL_KEYDOWN && !ev.key.repeat) {
            switch (ev.key.keysym.sym) {
                case SDLK_SPACE: case SDLK_z: case SDLK_k:
                    in->jump_pressed = true; break;
                case SDLK_x: case SDLK_j:
                    in->attack_pressed = true; break;
                case SDLK_LSHIFT: case SDLK_RSHIFT: case SDLK_l:
                    in->dash_pressed = true; break;
                case SDLK_e: case SDLK_c:   /* gancho (PC) */
                    in->grapple_pressed = true; break;
                case SDLK_q:   /* troca de arma (PC) */
                    in->swap_pressed = true; break;
                case SDLK_f:   /* usar pocao (PC) */
                    in->potion_pressed = true; break;
                case SDLK_RETURN: case SDLK_KP_ENTER:
                    in->start_pressed = true;
                    in->confirm_pressed = true; break;
                case SDLK_ESCAPE:
                    in->back_pressed = true; break;
                case SDLK_UP: case SDLK_w:
                    in->up_pressed = true; break;
                case SDLK_DOWN: case SDLK_s:
                    in->down_pressed = true; break;
                case SDLK_LEFT: case SDLK_a:
                    in->menu_left = true; break;
                case SDLK_RIGHT: case SDLK_d:
                    in->menu_right = true; break;
            }
        } else if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
            switch (ev.cbutton.button) {
                case SDL_CONTROLLER_BUTTON_A:
                    in->jump_pressed = true;
                    in->confirm_pressed = true; break;
                case SDL_CONTROLLER_BUTTON_X:
                    in->attack_pressed = true; break;
                case SDL_CONTROLLER_BUTTON_Y:
                    in->potion_pressed = true; break;
                case SDL_CONTROLLER_BUTTON_B:
                    in->back_pressed = true; break;
                case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:
                case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
                    in->dash_pressed = true; break;
                case SDL_CONTROLLER_BUTTON_START:
                    in->start_pressed = true;
                    in->confirm_pressed = true; break;
                case SDL_CONTROLLER_BUTTON_DPAD_UP:
                    in->up_pressed = true; break;
                case SDL_CONTROLLER_BUTTON_DPAD_DOWN:
                    in->down_pressed = true; break;
                case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
                    in->menu_left = true; break;
                case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
                    in->menu_right = true; break;
            }
        }
    }
}

bool g_quit = false;

/* ------------------------------------------------------------------ */
/* Piloto automático do modo --smoke                                  */
/* Fases: explorar -> puzzle (placas na ordem) -> chefe -> gancho.     */
/* ------------------------------------------------------------------ */
static void smoke_move_toward(Game *g, Input *in, float target_x)
{
    Player *pl = &g->player;
    float cx = pl->x + pl->w / 2;
    if (cx < target_x - 12) in->right = true;
    else if (cx > target_x + 12) in->left = true;
    else return;  /* chegou: fica parado */
    /* pular buraco à frente (na direção do movimento) */
    if (pl->on_ground) {
        float front = in->right ? pl->x + pl->w + 12 : pl->x - 12;
        if (!ground_ahead(g, front, pl->y + pl->h + 12)) {
            in->jump_pressed = true;
            g->smoke_jump_hold = 14;
            /* buraco largo: dash no ar para garantir a travessia */
            if (!ground_ahead(g, in->right ? pl->x + pl->w + 150 : pl->x - 150,
                              pl->y + pl->h + 12))
                in->dash_pressed = true;
        }
    }
}

static void input_smoke(Game *g, Input *in)
{
    memset(in, 0, sizeof(*in));
    Player *pl = &g->player;

    /* pocao de emergencia: vida critica (<=1 coracao) e ha pocoes. */
    if (g->potions > 0 && pl->hp <= 2)
        in->potion_pressed = true;

    /* --- FASE CHEFE: o Guardião está ativo --- */
    if (g->boss_active && !g->boss.dead) {
        Boss *b = &g->boss;
        float dx = (b->x + b->w / 2) - (pl->x + pl->w / 2);
        /* filhotes: o piloto precisa MATA-LOS com a espada (a espada
         * empurra 14px por golpe, entao da para matar sem tomar dano
         * de contato). So pular por cima nao basta: eles acumulam
         * (max. 4) e comem as vidas dele — o chefe volta com HP cheio
         * a cada morte do piloto e a luta nunca acaba. Excecao: na
         * hora do golpe pesado, desviar tem prioridade sobre matar. */
        bool minion_close = false;
        float mdx_close = 0;
        for (int i = 0; i < g->n_enemies; i++) {
            Enemy *e = &g->enemies[i];
            if (!e->alive || !e->minion) continue;
            float mdx = (e->x + 16) - (pl->x + pl->w / 2);
            if (fabsf(mdx) < 70 && fabsf(e->y - pl->y) < 60) {
                minion_close = true;
                mdx_close = mdx;
                break;
            }
        }
        bool boss_slamming = (b->state == B_WINDUP || b->state == B_SLAM ||
                              b->state == B_TELEGRAPH);
        if (minion_close && pl->on_ground && boss_slamming) {
            in->jump_pressed = true;
            g->smoke_jump_hold = 14;
        }
        /* Encostado na parede esquerda com o chefe PERTO à direita: o
         * recuo não funciona — o chefe encosta e o dano por contato come
         * as vidas. Saída: DASH ATRAVÉS dele (i-frames, 108px) para o
         * lado aberto da arena. Só dispara com o chefe perto (dx<200):
         * disparar de longe fazia o piloto avançar para cima do chefe
         * sem necessidade (bug do v0.2f). */
        if (minion_close && pl->on_ground && !boss_slamming &&
            b->state != B_STUNNED) {
            /* matar o filhote ENTRE os atordoamentos. Durante o
             * atordoamento o chefe e a prioridade (a janela e de 120f
             * e o piloto precisa de 2+ golpes nela) — antes, matar
             * filhote roubava a janela e o piloto so dava 3 golpes
             * por vida (precisa de 6) sem matar o filhote (2/3). */
            if (mdx_close > 0) in->right = true; else in->left = true;
            in->attack_pressed = true;
        } else if (pl->x < 6150 && dx > 0 && dx < 200 && b->state != B_STUNNED && pl->on_ground) {
            if (pl->dash_cd <= 0) {
                in->right = true;   /* facing p/ a direita antes do dash */
                in->dash_pressed = true;
            } else {
                in->jump_pressed = true;
                g->smoke_jump_hold = 14;
                in->right = true;
            }
        } else if (b->state == B_STUNNED) {
            /* janela de dano: chegar perto e atacar — mas sair de perto
             * antes do atordoamento acabar, senão o chefe acorda em cima
             * do jogador e o dano por contato come as 3 vidas. */
            if (b->state_timer < 25) {
                if (fabsf(dx) < 120 && pl->dash_cd <= 0) {
                    if (dx > 0) in->left = true; else in->right = true;
                    in->dash_pressed = true;
                } else if (fabsf(dx) < 220) {
                    if (dx > 0) in->left = true; else in->right = true;
                }
            } else if (minion_close && pl->on_ground) {
                /* filhote colado DURANTE o atordoamento: espada nele
                 * primeiro. Os filhotes nascem colados no chefe (a
                 * cada 2 de HP) e chegam no piloto no meio do
                 * atordoamento — ignorar = 2 golpes = morte. Um golpe
                 * empurra o filhote 14px; o piloto volta ao chefe no
                 * proximo frame. (Antes, o ramo de matar filhote era
                 * excluido durante o atordoamento e o piloto morria
                 * dentro da janela.) */
                if (mdx_close > 0) in->right = true; else in->left = true;
                in->attack_pressed = true;
            } else if (fabsf(dx) > 60) {
                /* longe do chefe atordoado: fechar a distância rápido
                 * (dash) para aproveitar a janela de dano */
                if (fabsf(dx) > 150 && pl->dash_cd <= 0 && pl->on_ground) {
                    if (dx > 0) in->right = true; else in->left = true;
                    in->dash_pressed = true;
                } else if (dx > 0) in->right = true; else in->left = true;
            } else {
                in->attack_pressed = true;
            }
        } else if (b->state == B_WINDUP) {
            /* golpe pesado: o pulo tem de começar ~20f antes do golpe
             * (state_timer) para cobrir o golpe inteiro (o pulo dura
             * 43f, o golpe começa em ~20f e dura 12f). Antes disso,
             * só afastar se o chefe estiver colado — recuar o tempo
             * todo era o que empurrava o piloto para a parede. */
            if (b->state_timer <= 20 && pl->on_ground) {
                in->jump_pressed = true;
                g->smoke_jump_hold = 14;
            } else if (fabsf(dx) < 80) {
                if (dx > 0) in->left = true; else in->right = true;
            }
        } else if (b->state == B_SLAM) {
            /* se ainda estiver no chão (o pulo do windup falhou),
             * pular agora — a zona de dano é baixa (y 436..500). */
            if (pl->on_ground) {
                in->jump_pressed = true;
                g->smoke_jump_hold = 14;
            }
        } else if (b->state == B_CHARGE) {
            /* investida: NUNCA pular por cima do chefe — a geometria
             * não fecha (96px de largura, o piloto cai em cima dele
             * e toma dano por contato no ar). Fugir com dash (i-frames)
             * quando ele está perto; andar para longe se não. */
            if (fabsf(dx) < 180 && pl->dash_cd <= 0 && pl->on_ground) {
                in->dash_pressed = true;
                if (dx > 0) in->left = true; else in->right = true;
            } else if (fabsf(dx) < 220) {
                if (dx > 0) in->left = true; else in->right = true;
            }
        } else {
            /* WALK / TELEGRAPH: manter a luta no meio da arena
             * (x ~6500) e uma distância maior (250px) — a investida
             * do chefe só alcança o piloto se ele estiver perto. */
            bool minions_alive = false;
            for (int i = 0; i < g->n_enemies; i++) {
                Enemy *e = &g->enemies[i];
                if (e->alive && e->minion) { minions_alive = true; break; }
            }
            if (minions_alive && fabsf(dx) > 150) {
                /* filhotes vivos: ficar PARADO e deixa-los vir ate a
                 * espada (o ramo de matar, la em cima, ataca quando
                 * chegam perto). Fugir deles para sempre so acumula
                 * filhotes (max. 4) e o piloto morre no proximo
                 * atordoamento sem nunca matar nenhum. So recua se o
                 * chefe estiver colado (vai dar o golpe pesado). */
            } else if (fabsf(dx) < 250) {
                if (dx > 0 && pl->x > 6300) in->left = true;
                else if (dx < 0 && pl->x < 6750) in->right = true;
            } else if (pl->x < 6400) {
                in->right = true;
            } else if (pl->x > 6600) {
                in->left = true;
            }
        }
    } else if (!g->puzzle_solved && pl->x > 4700) {
        /* FASE PUZZLE: placas na ordem certa (ciano -> ouro -> vermelha) */
        static const float plate_cx[3] = { 5280, 5480, 5080 }; /* B, C, A */
        float target = plate_cx[g->puzzle_step];
        float cx = pl->x + pl->w / 2;
        /* pular por cima de placa errada no caminho */
        if (pl->on_ground) {
            for (int i = 0; i < 3; i++) {
                if (g->plates[i].order == g->puzzle_step) continue;
                float pcx = g->plates[i].x + g->plates[i].w / 2;
                if (fabsf(pcx - cx) < 70 &&
                    ((pcx > cx && target > cx) || (pcx < cx && target < cx))) {
                    in->jump_pressed = true;
                    g->smoke_jump_hold = 14;
                }
            }
        }
        smoke_move_toward(g, in, target);
    } else if (g->hook_pickup_active) {
        /* FASE GANCHO (drop): ir ate o Gancho e coletar. O drop cai
         * ao lado do chefe morto (b->x+36); o piloto pode estar do
         * lado oposto e precisa voltar para pegar — andar so para a
         * direita deixava o gancho para tras e o piloto caia no
         * buraco final sem ele, em loop. */
        smoke_move_toward(g, in,
                          g->hook_pickup.x + g->hook_pickup.w / 2);
    } else if (pl->has_hook && pl->x > 6800 && pl->x < 7450) {
        /* FASE GANCHO: atravessar o buraco final. O anel está em
         * (7330, 320) e o alcance é 380px — a partir de x~7020 já
         * dá para disparar. (Bug do v0.2i: o limite x<7020 com
         * smoke_move_toward(7040) travava o piloto em x=7019: o
         * centro 7033 já estava dentro da tolerância de 12px do
         * alvo, então ele nem andava nem atirava o gancho.) */
        float cx = pl->x + pl->w / 2, cy = pl->y + pl->h / 2;
        float dx = 7330 - cx, dy = 320 - cy;
        float dist = sqrtf(dx * dx + dy * dy);
        if (dist <= 380 && pl->on_ground && !pl->grappling) {
            in->grapple_pressed = true;
        } else if (pl->x < 7040) {
            in->right = true;   /* andar até a borda, sem passar dela */
        }
    } else {
        /* FASE EXPLORAR: andar para a direita, pular buracos */
        smoke_move_toward(g, in, 99999);
    /* travar: pular (parede, placa, inimigo na frente) */
    if (fabsf(pl->x - g->smoke_last_x) < 0.5f) g->smoke_stall++;
    else g->smoke_stall = 0;
    g->smoke_last_x = pl->x;
    if (g->smoke_stall > 25 && pl->on_ground) {
        in->jump_pressed = true;
        g->smoke_jump_hold = 14;
        g->smoke_stall = 0;
    }
    /* inimigo à frente: pular por cima em vez de trocar golpes.
     * O piloto não precisa matar inimigos do caminho — o combate a
     * sério é só com o chefe (fase própria). Trocar dano 1:1 com
     * patrulhas custava todas as vidas do piloto na seção B. */
    for (int i = 0; i < g->n_enemies; i++) {
        Enemy *e = &g->enemies[i];
        if (!e->alive) continue;
        float dx = e->x - pl->x;
        if (fabsf(dx) < 70 && fabsf(e->y - pl->y) < 60 && pl->on_ground) {
            in->jump_pressed = true;
            g->smoke_jump_hold = 14;
        }
    }
    /* desviar de projétil: pular */
    for (int i = 0; i < MAX_BULLETS; i++) {
        Bullet *b = &g->bullets[i];
        if (!b->alive) continue;
        if (fabsf(b->x - (pl->x + pl->w / 2)) < 90 &&
            fabsf(b->y - (pl->y + pl->h / 2)) < 40 && pl->on_ground) {
            in->jump_pressed = true;
            g->smoke_jump_hold = 14;
        }
    }
    /* cair no buraco: salvar com o PULO DUPLO (acao aerea).
     * O knockback de um hit (vy=-6) joga o jogador para o ar na beira
     * do buraco — o pulo do chao nao dispara porque ele ja esta no ar,
     * e sem isso ele cai no gap e morre. Um jogador humano faria o
     * mesmo: e para isso que o pulo duplo existe. So dispara caindo
     * (vy>0) e sem chao abaixo nem 40px a frente. */
    if (!pl->on_ground && !pl->grappling && !pl->air_action_used &&
        pl->vy > 0) {
        float feet_y = pl->y + pl->h + 12;
        if (!ground_ahead(g, pl->x + pl->w / 2, feet_y) &&
            !ground_ahead(g, pl->x + pl->w + 40, feet_y)) {
            in->jump_pressed = true;
            g->smoke_jump_hold = 14;
        }
    }
    }

    /* segurar o pulo (pulo variável) — tem que vir DEPOIS do trigger,
     * senão o frame do pulo já nasce cortado (bug do v0.1). */
    if (g->smoke_jump_hold > 0) {
        in->jump_held = true;
        g->smoke_jump_hold--;
    }
}

/* ------------------------------------------------------------------ */
/* Update                                                              */
/* ------------------------------------------------------------------ */
/* Dano ao jogador (em meias-vidas). A armadura reduz o dano (min. 1
 * meia-vida — nenhum golpe fica gratis). Morte NAO tira coletaveis:
 * restore_checkpoint devolve tudo que estava no ultimo checkpoint. */
static void hurt_player(Game *g, float from_x, int dmg_half)
{
    Player *pl = &g->player;
    if (pl->invuln > 0 || pl->dash_timer > 0 || pl->grappling) return;
    int def = ARMORS[g->armor].def;
    int dmg = dmg_half - def;
    if (dmg < 1) dmg = 1;
    pl->hp -= dmg;
    pl->invuln = DIFF_INVULN[g->difficulty];
    pl->vy = -6;
    pl->vx = (pl->x + pl->w / 2 < from_x) ? -5 : 5;
    spawn_burst(g, pl->x + pl->w / 2, pl->y + pl->h / 2,
                (SDL_Color){ 192, 32, 32, 255 }, 14, 3.0f);
    audio_play_sfx(&g->wav_hurt);
    printf("[jogo] jogador atingido! -%d meia-vida (hp=%d/%d)\n",
           dmg, pl->hp, pl->max_hp);
    if (pl->hp <= 0) {
        pl->hp = 0;
        pl->dead = true;
        g->state = ST_DEAD;
        printf("[jogo] jogador morreu (volta ao checkpoint com tudo)\n");
    }
}

/* O Guardiao invoca filhotes: 2 por vez, max. 4 ativos. */
static void spawn_minions(Game *g, int n)
{
    int active = 0;
    for (int i = 0; i < g->n_enemies; i++)
        if (g->enemies[i].alive && g->enemies[i].minion) active++;
    int want = n;
    if (active + want > 4) want = 4 - active;
    if (want <= 0) return;
    Boss *b = &g->boss;
    int ehp = DIFF_ENEMY_HP[g->difficulty];
    for (int k = 0; k < want && g->n_enemies < MAX_ENEMIES; k++) {
        float sx = b->x + b->w / 2 + (k == 0 ? -140 : 140);
        if (sx < 5950) sx = 5950;
        if (sx > 7040) sx = 7040;
        Enemy *e = &g->enemies[g->n_enemies++];
        *e = (Enemy){ sx, 472, 5920, 7080, 1.0f, ehp, true, 0, EN_PATROL, 0,
                      true, false, false, sx };
        spawn_burst(g, sx + 16, 472, (SDL_Color){ 160, 16, 16, 255 }, 20, 3.0f);
    }
    show_msg(g, "O GUARDIAO INVOCA FILHOTES!", 180);
    printf("[jogo] Guardiao invocou %d filhote(s) (ativos: %d)\n",
           want, active + want);
}

static void update_boss(Game *g)
{
    Boss *b = &g->boss;
    Player *pl = &g->player;
    if (b->dead) return;
    if (b->flash > 0) b->flash--;
    if (b->state_timer > 0) b->state_timer--;
    float dx = (pl->x + pl->w / 2) - (b->x + b->w / 2);
    float adx = fabsf(dx);
    b->dir = (dx >= 0) ? 1 : -1;

    switch (b->state) {
        case B_WALK:
            b->x += (dx > 0 ? DIFF_BOSS_WALK[g->difficulty]
                            : -DIFF_BOSS_WALK[g->difficulty]);
            if (adx < 150) { b->state = B_WINDUP; b->state_timer = 40; }
            else if (b->state_timer <= 0) { b->state = B_TELEGRAPH; b->state_timer = 30; }
            break;
        case B_TELEGRAPH:
            /* pisca: investida vindo */
            if (b->state_timer <= 0) {
                b->state = B_CHARGE; b->state_timer = 45;
                b->dir = (dx >= 0) ? 1 : -1;
            }
            break;
        case B_CHARGE:
            b->x += b->dir * 6.0f;
            if (b->x < 5920) { b->x = 5920; b->state = B_WALK; b->state_timer = 60; }
            if (b->x > 7080 - b->w) { b->x = 7080 - b->w; b->state = B_WALK; b->state_timer = 60; }
            if (b->state_timer <= 0) { b->state = B_WALK; b->state_timer = 90; }
            break;
        case B_WINDUP:
            if (b->state_timer <= 0) {
                b->state = B_SLAM; b->state_timer = 12;
                b->slam_hit_done = false;
            }
            break;
        case B_SLAM: {
            /* zona de dano do golpe pesado, na frente do chefe
             * (110px: quem fica encostado na parede da arena ainda
             * escapa por pouco — antes, com 130px, a margem era de 1px) */
            float zx = (b->dir > 0) ? b->x + b->w - 10 : b->x - 100;
            if (!b->slam_hit_done &&
                rects_overlap(pl->x, pl->y, pl->w, pl->h, zx, b->y + 20, 110, 64)) {
                b->slam_hit_done = true;
                hurt_player(g, b->x + b->w / 2, DIFF_DMG_SLAM[g->difficulty]);
            }
            if (b->state_timer <= 0) {
                b->state = B_STUNNED; b->state_timer = 120;
                printf("[jogo] Guardiao atordoado! Ataque agora!\n");
            }
            break;
        }
        case B_STUNNED:
            /* faíscas enquanto está atordoado */
            if (g->frames % 12 == 0)
                spawn_burst(g, b->x + b->w / 2, b->y + 10,
                            (SDL_Color){ 255, 215, 94, 255 }, 4, 1.5f);
            if (b->state_timer <= 0) { b->state = B_WALK; b->state_timer = 90; }
            break;
        case B_DEAD:
            break;
    }

    /* dano por contato (menos quando atordoado ou morto) */
    if (b->state != B_STUNNED && b->state != B_DEAD &&
        rects_overlap(pl->x, pl->y, pl->w, pl->h, b->x, b->y, b->w, b->h))
        hurt_player(g, b->x + b->w / 2, DIFF_DMG_HIT[g->difficulty]);

    /* --- AURA CORROMPIDA: anel vermelho escuro pulsante ao redor dele.
     * Encostar da dano; no telegraph/windup ela pulsa mais forte e muda
     * de cor (o aviso visual do golpe pesado). Desligada atordoado. --- */
    if (b->state != B_STUNNED && b->state != B_DEAD) {
        float bcx = b->x + b->w / 2, bcy = b->y + b->h / 2;
        float pcx = pl->x + pl->w / 2, pcy = pl->y + pl->h / 2;
        float dx = pcx - bcx, dy = pcy - bcy;
        if (dx * dx + dy * dy < (float)AURA_R * AURA_R)
            hurt_player(g, bcx, DIFF_DMG_AURA[g->difficulty]);
        /* faiscas da aura na borda do anel */
        if (g->frames % 6 == 0) {
            float ang = (float)(rand() % 360) * (float)M_PI / 180.0f;
            spawn_burst(g, bcx + cosf(ang) * AURA_R,
                        bcy + sinf(ang) * AURA_R * 0.8f,
                        (SDL_Color){ 160, 16, 16, 255 }, 1, 0.8f);
        }
    }

    /* o chefe nunca sai da arena (o WALK não travava as bordas) */
    if (b->x < 5920) b->x = 5920;
    if (b->x > 7080 - b->w) b->x = 7080 - b->w;
}

static void update_play(Game *g, Input *in)
{
    Player *pl = &g->player;
    g->frames++;
    g->playtime++;
    if (g->intro_timer > 0) g->intro_timer--;
    if (g->msg_timer > 0) g->msg_timer--;

    if (pl->jump_buffer > 0) pl->jump_buffer--;
    if (pl->coyote > 0) pl->coyote--;
    if (pl->dash_cd > 0) pl->dash_cd--;
    if (pl->attack_cd > 0) pl->attack_cd--;
    if (pl->attack_timer > 0) pl->attack_timer--;
    if (pl->invuln > 0) pl->invuln--;
    if (g->laser_cd > 0) g->laser_cd--;
    /* energia do laser recarrega sozinha (sem municao escassa) */
    if (g->laser_energy < g->laser_energy_max) {
        g->laser_energy += 0.8f;
        if (g->laser_energy > g->laser_energy_max)
            g->laser_energy = (float)g->laser_energy_max;
    }

    /* --- troca rapida de arma (Q / ZR) --- */
    if (in->swap_pressed) {
        int next = -1;
        for (int k = 1; k <= MAX_WEAPONS; k++) {
            int w = (g->weapon + k) % MAX_WEAPONS;
            if (WEAPONS[w].name && (g->weapons_owned & (1 << w))) { next = w; break; }
        }
        if (next >= 0 && next != g->weapon) {
            g->weapon = next;
            audio_play_sfx(&g->wav_click);
            char buf[96];
            snprintf(buf, sizeof(buf), "%s equipada!", WEAPONS[next].name);
            show_msg(g, buf, 90);
            printf("[jogo] arma trocada: %s\n", WEAPONS[next].name);
        }
    }

    /* --- pocao de cura (F / Y): uso rapido, max. 5 carregadas --- */
    if (in->potion_pressed) {
        if (g->potions <= 0) {
            show_msg(g, "Sem pocoes! Procure baus ou o mercador.", 120);
        } else if (pl->hp >= pl->max_hp) {
            show_msg(g, "HP ja esta cheio.", 90);
        } else {
            g->potions--;
            pl->hp += POTION_HEAL;
            if (pl->hp > pl->max_hp) pl->hp = pl->max_hp;
            audio_play_sfx(&g->wav_pickup);
            spawn_burst(g, pl->x + pl->w / 2, pl->y + pl->h / 2,
                        (SDL_Color){ 46, 230, 120, 255 }, 12, 2.0f);
            show_msg(g, "Pocao usada! +2 coracoes", 120);
            printf("[jogo] pocao usada (restam %d)\n", g->potions);
        }
    }

    /* --- relogio do mundo: 1 min de jogo a cada 15 frames
     * (dia inteiro = 6 min reais). Dia 06:00-18:00, resto e noite. --- */
    if (g->frames % 15 == 0) g->time_min = (g->time_min + 1) % 1440;
    /* --- rotinas dos NPCs (eles tem VIDA: mudam de lugar/horario) --- */
    {
        NPC *doru = &g->npcs[0];
        bool is_day = (g->time_min >= 360 && g->time_min < 1080);
        float target = is_day ? doru->day_x : doru->night_x;
        if (fabsf(doru->x - target) > 2) {
            doru->x += (target > doru->x) ? 0.8f : -0.8f;
            doru->vx = (target > doru->x) ? 0.8f : -0.8f;
        } else doru->vx = 0;
        NPC *vess = &g->npcs[1];
        vess->x += vess->vx;
        if (vess->x < vess->patrol_min) { vess->x = vess->patrol_min; vess->vx = 0.4f; }
        if (vess->x > vess->patrol_max) { vess->x = vess->patrol_max; vess->vx = -0.4f; }
    }

    /* --- checkpoints de seção --- */
    if (!g->seen_b && pl->x >= 2400) {
        g->seen_b = true;
        show_msg(g, "RUINAS DE AETH", 180);
        save_checkpoint(g);
    }
    if (!g->seen_c && pl->x >= 4800) {
        g->seen_c = true;
        show_msg(g, "SALA DO NUCLEO", 180);
        save_checkpoint(g);
    }
    /* --- arena do chefe: entrou, a saída fecha --- */
    if (!g->boss_active && !g->boss.dead && pl->x >= 5900) {
        g->boss_active = true;
        save_checkpoint(g);
        /* checkpoint dentro da arena (e não na porta): renascer
         * encostado na parede esquerda, com o chefe em cima, era
         * morte quase certa — para o piloto e para um humano. */
        g->checkpoint.px = 6200; g->checkpoint.py = 458;
        show_msg(g, "GUARDIAO ENFERRUJADO", 200);
        printf("[jogo] chefe ativado\n");
    }

    /* --- movimento horizontal --- */
    float target = 0;
    if (in->left)  { target = -MOVE_SPEED; pl->facing = -1; }
    if (in->right) { target = MOVE_SPEED;  pl->facing = 1; }
    float accel = pl->on_ground ? 0.6f : 0.35f;
    if (pl->grapple_boost > 0) {
        pl->grapple_boost--;   /* impulso do gancho: vx preservado */
    } else {
        if (pl->vx < target) pl->vx = fminf(pl->vx + accel, target);
        else if (pl->vx > target) pl->vx = fmaxf(pl->vx - accel, target);
        if (!in->left && !in->right && pl->on_ground) pl->vx *= 0.7f;
    }

    /* --- pulo (coyote time + jump buffer) + PULO DUPLO ---
     * 1 acao aerea por salto: pulo duplo OU dash no ar (nao os dois).
     * E o que garante que o buraco final (350px) continue exigindo o
     * Gancho: alcance maximo com pulo duplo ~317px; com dash ~256px. */
    if (in->jump_pressed) pl->jump_buffer = 6;
    if (pl->jump_buffer > 0) {
        if (pl->on_ground || pl->coyote > 0) {
            pl->vy = JUMP_VEL;
            pl->on_ground = false;
            pl->coyote = 0;
            pl->jump_buffer = 0;
            pl->jumps_used = 1;
            pl->air_action_used = false;
            audio_play_sfx(&g->wav_jump);
        } else if (!pl->air_action_used) {
            /* pulo duplo: serve para passar por cima do chefe */
            pl->vy = JUMP_VEL * 0.92f;
            pl->jump_buffer = 0;
            pl->jumps_used = 2;
            pl->air_action_used = true;
            audio_play_sfx(&g->wav_jump);
            spawn_burst(g, pl->x + pl->w / 2, pl->y + pl->h,
                        (SDL_Color){ 0, 229, 255, 255 }, 6, 1.5f);
        }
    }
    if (!in->jump_held && pl->vy < -4) pl->vy = -4;  /* pulo variável */

    /* --- dash (com i-frames) — tambem no ar, 1 vez por salto --- */
    if (in->dash_pressed && pl->dash_cd <= 0 && pl->dash_timer <= 0) {
        bool can_air = !pl->on_ground && !pl->air_action_used;
        if (pl->on_ground || can_air) {
            if (!pl->on_ground) pl->air_action_used = true;
            pl->dash_timer = DASH_FRAMES;
            pl->dash_cd = DASH_COOLDOWN;
            if (pl->invuln < DASH_FRAMES + 2) pl->invuln = DASH_FRAMES + 2;
        }
    }
    if (pl->dash_timer > 0) {
        pl->dash_timer--;
        pl->vx = pl->facing * DASH_SPEED;
        pl->vy = 0;
    } else if (!pl->grappling) {
        pl->vy += GRAVITY;
        if (pl->vy > MAX_FALL) pl->vy = MAX_FALL;
    }

    /* --- Gancho de Plasma --- */
    if (in->grapple_pressed && pl->has_hook && !pl->grappling) {
        float cx = pl->x + pl->w / 2, cy = pl->y + pl->h / 2;
        float dx = g->anchor_x - cx, dy = g->anchor_y - cy;
        float dist = sqrtf(dx * dx + dy * dy);
        if (dist <= 380) {
            pl->grappling = true;
            pl->gx = g->anchor_x; pl->gy = g->anchor_y;
            audio_play_sfx(&g->wav_grapple);
            printf("[jogo] gancho disparado!\n");
        }
    }
    if (pl->grappling) {
        float cx = pl->x + pl->w / 2, cy = pl->y + pl->h / 2;
        float dx = pl->gx - cx, dy = pl->gy - cy;
        float dist = sqrtf(dx * dx + dy * dy);
        if (dist < 24) {
            pl->grappling = false;
            /* impulso para a plataforma de saída: vx alto e preservado
             * por 24 frames — sem isso, a desaceleração no ar (vx -> 0)
             * matava o impulso em ~12 frames e o jogador caía no
             * buraco final (bug do v0.2j: 47 quedas no smoke). */
            pl->vy = -6; pl->vx = 9; pl->grapple_boost = 24;
            pl->air_action_used = false;   /* gancho da uma acao aerea nova */
            printf("[jogo] gancho soltou — impulso!\n");
        } else {
            pl->x += dx / dist * 11.0f;
            pl->y += dy / dist * 11.0f;
            pl->vx = 0; pl->vy = 0;
        }
    }

    /* --- ataque: espada (corpo a corpo) ou Arma Laser (tiro) --- */
    if (in->attack_pressed && pl->attack_cd <= 0) {
        if (WEAPONS[g->weapon].ranged) {
            /* laser: tiro longo teal; energia recarrega sozinha */
            if (g->laser_energy >= LASER_COST && g->laser_cd <= 0) {
                for (int i = 0; i < MAX_LASER_BOLTS; i++) {
                    if (g->laser_bolts[i].alive) continue;
                    g->laser_bolts[i].x = pl->x + pl->w / 2 + pl->facing * 20;
                    g->laser_bolts[i].y = pl->y + 16;
                    g->laser_bolts[i].vx = pl->facing * 10.0f;
                    g->laser_bolts[i].life = 90;
                    g->laser_bolts[i].alive = true;
                    break;
                }
                g->laser_energy -= LASER_COST;
                g->laser_cd = 14;
                pl->attack_cd = 14;
                pl->attack_timer = 6;   /* pose de tiro (mostra a arma) */
                audio_play_sfx(&g->wav_laser);
            } else if (g->laser_energy < LASER_COST) {
                show_msg(g, "ENERGIA DO LASER RECARREGANDO...", 60);
            }
        } else {
            pl->attack_timer = ATTACK_FRAMES;
            pl->attack_cd = ATTACK_COOLDOWN;
            audio_play_sfx(&g->wav_sword);
        }
    }
    if (pl->attack_timer > 0 && !WEAPONS[g->weapon].ranged) {
        float hx = (pl->facing > 0) ? pl->x + pl->w - 6 : pl->x - 38;
        int sword_dmg = WEAPONS[g->weapon].dmg;
        /* inimigos */
        for (int i = 0; i < g->n_enemies; i++) {
            Enemy *e = &g->enemies[i];
            if (!e->alive) continue;
            if (rects_overlap(hx, pl->y - 6, 44, 54, e->x, e->y, 32, 28)) {
                e->hp -= sword_dmg;
                e->flash = 8;
                e->x += pl->facing * 14;
                spawn_burst(g, e->x + 16, e->y + 14,
                            (SDL_Color){ 192, 32, 32, 255 }, 10, 2.5f);
                printf("[jogo] inimigo atingido! hp=%d\n", e->hp);
                if (e->hp <= 0) {
                    e->alive = false;
                    spawn_burst(g, e->x + 16, e->y + 14,
                                (SDL_Color){ 192, 32, 32, 255 }, 26, 4.0f);
                    spawn_burst(g, e->x + 16, e->y + 14,
                                (SDL_Color){ 138, 143, 154, 255 }, 16, 3.0f);
                    audio_play_sfx(&g->wav_die);
                    printf("[jogo] inimigo destruído!\n");
                }
                pl->attack_timer = 0;
                break;
            }
        }
        /* projéteis: a espada corta */
        if (pl->attack_timer > 0) {
            for (int i = 0; i < MAX_BULLETS; i++) {
                Bullet *b = &g->bullets[i];
                if (!b->alive) continue;
                if (rects_overlap(hx, pl->y - 6, 44, 54, b->x - 4, b->y - 4, 8, 8)) {
                    b->alive = false;
                    spawn_burst(g, b->x, b->y,
                                (SDL_Color){ 0, 229, 255, 255 }, 8, 2.0f);
                    pl->attack_timer = 0;
                    break;
                }
            }
        }
        /* chefe: só toma dano atordoado — a armadura resiste ao resto */
        if (pl->attack_timer > 0 && g->boss_active && !g->boss.dead) {
            Boss *b = &g->boss;
            if (rects_overlap(hx, pl->y - 6, 44, 54, b->x, b->y, b->w, b->h)) {
                if (b->state == B_STUNNED) {
                    b->hp -= sword_dmg;
                    b->flash = 8;
                    spawn_burst(g, b->x + b->w / 2, b->y + b->h / 2,
                                (SDL_Color){ 192, 32, 32, 255 }, 14, 3.0f);
                    audio_play_sfx(&g->wav_boss_hit);
                    printf("[jogo] Guardiao atingido! hp=%d\n", b->hp);
                    if (b->hp <= 0) {
                        b->dead = true;
                        b->state = B_DEAD;
                        g->boss_active = false;
                        audio_play_sfx(&g->wav_boss_die);
                        spawn_burst(g, b->x + b->w / 2, b->y + b->h / 2,
                                    (SDL_Color){ 192, 32, 32, 255 }, 40, 5.0f);
                        spawn_burst(g, b->x + b->w / 2, b->y + b->h / 2,
                                    (SDL_Color){ 138, 143, 154, 255 }, 30, 4.0f);
                        g->hook_pickup = (RectF){ b->x + 36, 460, 24, 24 };
                        g->hook_pickup_active = true;
                        /* os filhotes sao energia do Guardiao: morrem
                         * com ele (senao eles perseguiriam o jogador
                         * para sempre depois da luta e ele pularia por
                         * cima do Gancho sem coletar). */
                        for (int i = 0; i < g->n_enemies; i++) {
                            Enemy *e = &g->enemies[i];
                            if (e->alive && e->minion) {
                                e->alive = false;
                                spawn_burst(g, e->x + 16, e->y + 14,
                                            (SDL_Color){ 192, 32, 32, 255 },
                                            10, 2.5f);
                            }
                        }
                        show_msg(g, "GUARDIAO DERROTADO!", 200);
                        save_checkpoint(g);
                        printf("[jogo] Guardiao destruido! Gancho de Plasma liberado.\n");
                    } else if (b->hp <= b->next_spawn_hp) {
                        /* a cada 2 de HP perdido, invoca 2 filhotes */
                        b->next_spawn_hp -= 2;
                        spawn_minions(g, 2);
                    }
                } else {
                    spawn_burst(g, b->x + b->w / 2, b->y + 20,
                                (SDL_Color){ 160, 160, 160, 255 }, 6, 1.5f);
                    printf("[jogo] a armadura resiste — espere ele ficar atordoado!\n");
                }
                pl->attack_timer = 0;
            }
        }
    }

    if (!pl->grappling) move_and_collide(g, pl);
    if (pl->on_ground) {
        pl->coyote = 6;
        pl->jumps_used = 0;
        pl->air_action_used = false;
    }

    /* arena do chefe: não dá para sair enquanto ele vive */
    if (g->boss_active && !g->boss.dead && pl->x < 5900) {
        pl->x = 5900;
        if (pl->vx < 0) pl->vx = 0;
    }

    /* --- queda no buraco = morte --- */
    if (pl->y > WORLD_H + 80) {
        g->state = ST_DEAD;
        printf("[jogo] jogador caiu no buraco (x=%.0f y=%.0f vx=%.1f vy=%.1f chao=%d)\n",
               pl->x, pl->y, pl->vx, pl->vy, pl->on_ground ? 1 : 0);
        return;
    }

    /* --- inimigos: patrulha, atirador, dano por contato --- */
    for (int i = 0; i < g->n_enemies; i++) {
        Enemy *e = &g->enemies[i];
        if (!e->alive) continue;
        if (e->flash > 0) e->flash--;
        if (e->type == EN_PATROL) {
            /* PERSEGUICAO: o jogador entrou no alcance (260px, mesmo
             * nivel) e o robo passa a seguir. Desiste se o jogador se
             * afastar demais (380px) e volta para a patrulha. O jogador
             * corre mais rapido (3.4) do que o robo persegue — da p/
             * fugir. O atirador nao persegue (fica parado e atira). */
            float pdx = (pl->x + pl->w / 2) - (e->x + 16);
            float pdy = (pl->y + pl->h / 2) - (e->y + 14);
            if (!e->chasing && fabsf(pdx) < 260 && fabsf(pdy) < 100)
                e->chasing = true;
            if (e->chasing) {
                if (fabsf(pdx) > 380 || fabsf(pdy) > 160) {
                    e->chasing = false;
                    e->returning = true;
                } else {
                    e->vx = (pdx > 0) ? DIFF_CHASE[g->difficulty]
                                      : -DIFF_CHASE[g->difficulty];
                    e->x += e->vx;
                }
            } else if (e->returning) {
                float hdx = e->home_x - e->x;
                if (fabsf(hdx) < 8) { e->returning = false; e->vx = 1.0f; }
                else {
                    e->vx = (hdx > 0) ? 1.0f : -1.0f;
                    e->x += e->vx;
                }
            } else {
                e->x += e->vx;
                if (e->x < e->min_x) { e->x = e->min_x; e->vx = 1.0f; }
                if (e->x > e->max_x) { e->x = e->max_x; e->vx = -1.0f; }
            }
        } else {  /* EN_SHOOTER: parado, mira no jogador e atira */
            if (e->fire_cd > 0) e->fire_cd--;
            float dx = (pl->x + pl->w / 2) - (e->x + 16);
            float dy = (pl->y + pl->h / 2) - (e->y + 14);
            if (e->fire_cd <= 0 && fabsf(dx) < 420 && fabsf(dy) < 220) {
                for (int j = 0; j < MAX_BULLETS; j++) {
                    if (g->bullets[j].alive) continue;
                    float len = sqrtf(dx * dx + dy * dy);
                    g->bullets[j].x = e->x + 16;
                    g->bullets[j].y = e->y + 14;
                    g->bullets[j].vx = dx / len * 4.0f;
                    g->bullets[j].vy = dy / len * 4.0f;
                    g->bullets[j].life = 300;
                    g->bullets[j].alive = true;
                    e->fire_cd = 150;
                    break;
                }
            }
        }
        if (rects_overlap(pl->x, pl->y, pl->w, pl->h, e->x, e->y, 32, 28))
            hurt_player(g, e->x + 16, DIFF_DMG_HIT[g->difficulty]);
    }

    /* --- projéteis --- */
    for (int i = 0; i < MAX_BULLETS; i++) {
        Bullet *b = &g->bullets[i];
        if (!b->alive) continue;
        b->x += b->vx; b->y += b->vy;
        if (--b->life <= 0) { b->alive = false; continue; }
        bool hit_wall = false;
        for (int j = 0; j < g->n_platforms; j++) {
            Platform *p = &g->platforms[j];
            if (!p->active) continue;
            if (rects_overlap(b->x - 3, b->y - 3, 6, 6, p->x, p->y, p->w, p->h)) {
                hit_wall = true; break;
            }
        }
        if (hit_wall) { b->alive = false; continue; }
        if (rects_overlap(pl->x, pl->y, pl->w, pl->h, b->x - 4, b->y - 4, 8, 8)) {
            b->alive = false;
            hurt_player(g, b->x, DIFF_DMG_HIT[g->difficulty]);
        }
    }

    /* --- tiros do laser (jogador) --- */
    for (int i = 0; i < MAX_LASER_BOLTS; i++) {
        LaserBolt *lb = &g->laser_bolts[i];
        if (!lb->alive) continue;
        lb->x += lb->vx;
        if (--lb->life <= 0) { lb->alive = false; continue; }
        bool hit_wall = false;
        for (int j = 0; j < g->n_platforms; j++) {
            Platform *p = &g->platforms[j];
            if (!p->active) continue;
            if (rects_overlap(lb->x - 4, lb->y - 3, 8, 6, p->x, p->y, p->w, p->h)) {
                hit_wall = true; break;
            }
        }
        if (hit_wall) {
            lb->alive = false;
            spawn_burst(g, lb->x, lb->y, (SDL_Color){ 0, 229, 255, 255 }, 6, 2.0f);
            continue;
        }
        bool consumed = false;
        for (int j = 0; j < g->n_enemies; j++) {
            Enemy *e = &g->enemies[j];
            if (!e->alive) continue;
            if (rects_overlap(lb->x - 4, lb->y - 3, 8, 6, e->x, e->y, 32, 28)) {
                e->hp -= WEAPONS[W_LASER].dmg;
                e->flash = 8;
                spawn_burst(g, e->x + 16, e->y + 14,
                            (SDL_Color){ 0, 229, 255, 255 }, 10, 2.5f);
                printf("[jogo] laser acertou! inimigo hp=%d\n", e->hp);
                if (e->hp <= 0) {
                    e->alive = false;
                    spawn_burst(g, e->x + 16, e->y + 14,
                                (SDL_Color){ 192, 32, 32, 255 }, 26, 4.0f);
                    audio_play_sfx(&g->wav_die);
                    printf("[jogo] inimigo destruído!\n");
                }
                lb->alive = false;
                consumed = true;
                break;
            }
        }
        if (consumed) continue;
        /* chefe: a armadura resiste, menos atordoado */
        if (g->boss_active && !g->boss.dead) {
            Boss *b = &g->boss;
            if (rects_overlap(lb->x - 4, lb->y - 3, 8, 6, b->x, b->y, b->w, b->h)) {
                lb->alive = false;
                if (b->state == B_STUNNED) {
                    b->hp -= WEAPONS[W_LASER].dmg;
                    b->flash = 8;
                    audio_play_sfx(&g->wav_boss_hit);
                    printf("[jogo] Guardiao atingido pelo laser! hp=%d\n", b->hp);
                    if (b->hp <= 0) {
                        b->dead = true;
                        b->state = B_DEAD;
                        g->boss_active = false;
                        audio_play_sfx(&g->wav_boss_die);
                        spawn_burst(g, b->x + b->w / 2, b->y + b->h / 2,
                                    (SDL_Color){ 192, 32, 32, 255 }, 40, 5.0f);
                        g->hook_pickup = (RectF){ b->x + 36, 460, 24, 24 };
                        g->hook_pickup_active = true;
                        /* os filhotes sao energia do Guardiao: morrem
                         * com ele (idem morte por espada). */
                        for (int i = 0; i < g->n_enemies; i++) {
                            Enemy *e = &g->enemies[i];
                            if (e->alive && e->minion) {
                                e->alive = false;
                                spawn_burst(g, e->x + 16, e->y + 14,
                                            (SDL_Color){ 192, 32, 32, 255 },
                                            10, 2.5f);
                            }
                        }
                        show_msg(g, "GUARDIAO DERROTADO!", 200);
                        save_checkpoint(g);
                        printf("[jogo] Guardiao destruido! Gancho de Plasma liberado.\n");
                    } else if (b->hp <= b->next_spawn_hp) {
                        b->next_spawn_hp -= 2;
                        spawn_minions(g, 2);
                    }
                } else {
                    spawn_burst(g, lb->x, lb->y,
                                (SDL_Color){ 160, 160, 160, 255 }, 6, 1.5f);
                }
            }
        }
    }

    /* --- chefe --- */
    if (g->boss_active && !g->boss.dead) update_boss(g);

    /* --- fragmentos de runa --- */
    for (int i = 0; i < MAX_RUNES; i++) {
        if (g->rune_taken[i]) continue;
        float bob = sinf(g->frames * 0.06f) * 5.0f;
        if (rects_overlap(pl->x, pl->y, pl->w, pl->h,
                          g->runes[i].x, g->runes[i].y + bob,
                          g->runes[i].w, g->runes[i].h)) {
            g->rune_taken[i] = true;
            g->rune_count++;
            spawn_burst(g, g->runes[i].x + 10, g->runes[i].y + 14,
                        (SDL_Color){ 0, 229, 255, 255 }, 18, 2.5f);
            audio_play_sfx(&g->wav_pickup);
            printf("[jogo] fragmento de runa coletado! total=%d/3\n", g->rune_count);
        }
    }

    /* --- ferro-velho --- */
    for (int i = 0; i < MAX_SCRAP; i++) {
        if (g->scrap_taken[i]) continue;
        if (rects_overlap(pl->x, pl->y, pl->w, pl->h,
                          g->scrap[i].x, g->scrap[i].y,
                          g->scrap[i].w, g->scrap[i].h)) {
            g->scrap_taken[i] = true;
            g->scrap_count++;
            spawn_burst(g, g->scrap[i].x + 7, g->scrap[i].y + 7,
                        (SDL_Color){ 255, 215, 94, 255 }, 8, 2.0f);
            audio_play_sfx(&g->wav_pickup);
            printf("[jogo] ferro-velho coletado! total=%d\n", g->scrap_count);
        }
    }

    /* --- núcleo de memória (lore): abre a tela de texto --- */
    if (!g->memory_taken &&
        rects_overlap(pl->x, pl->y, pl->w, pl->h,
                      g->memory.x, g->memory.y, g->memory.w, g->memory.h)) {
        g->memory_taken = true;
        audio_play_sfx(&g->wav_pickup);
        g->state = ST_LORE;
        printf("[jogo] núcleo de memória coletado!\n");
    }

    /* --- puzzle das placas --- */
    if (!g->puzzle_solved) {
        for (int i = 0; i < 3; i++) {
            Plate *pt = &g->plates[i];
            if (rects_overlap(pl->x, pl->y, pl->w, pl->h,
                              pt->x, pt->y, pt->w, pt->h)) {
                if (pt->order == g->puzzle_step) {
                    pt->pressed = true;
                    g->puzzle_step++;
                    audio_play_sfx(&g->wav_click);
                    printf("[jogo] placa certa! passo %d/3\n", g->puzzle_step);
                    if (g->puzzle_step >= 3) {
                        g->puzzle_solved = true;
                        g->platforms[g->door_idx].active = false;
                        audio_play_sfx(&g->wav_door);
                        show_msg(g, "O CAMINHO SE ABRIU", 200);
                        printf("[jogo] puzzle resolvido! porta do Núcleo aberta.\n");
                    }
                } else if (pt->order < g->puzzle_step) {
                    /* placa já pressionada: nada (o jogador está parado nela) */
                } else {
                    /* placa errada: reinicia a sequência */
                    for (int j = 0; j < 3; j++) g->plates[j].pressed = false;
                    g->puzzle_step = 0;
                    printf("[jogo] placa errada! sequência reiniciada.\n");
                }
                break;
            }
        }
    }

    /* --- Gancho de Plasma (drop do chefe) --- */
    if (g->hook_pickup_active &&
        rects_overlap(pl->x, pl->y, pl->w, pl->h,
                      g->hook_pickup.x, g->hook_pickup.y,
                      g->hook_pickup.w, g->hook_pickup.h)) {
        g->hook_pickup_active = false;
        pl->has_hook = true;
        audio_play_sfx(&g->wav_pickup);
        show_msg(g, "GANCHO DE PLASMA OBTIDO! E / ZL perto do anel", 300);
        save_checkpoint(g);
        printf("[jogo] Gancho de Plasma obtido!\n");
    }

    /* --- Arma Laser (opcional, nas Ruinas) --- */
    if (g->laser_pickup_active &&
        rects_overlap(pl->x, pl->y, pl->w, pl->h,
                      g->laser_pickup.x, g->laser_pickup.y,
                      g->laser_pickup.w, g->laser_pickup.h)) {
        g->laser_pickup_active = false;
        g->weapons_owned |= (1 << W_LASER);
        g->laser_energy = (float)g->laser_energy_max;
        audio_play_sfx(&g->wav_pickup);
        show_msg(g, "ARMA LASER OBTIDA! Q / ZR troca de arma", 300);
        save_checkpoint(g);
        printf("[jogo] Arma Laser obtida!\n");
    }

    /* --- Espada Runica (opcional, nas Ruinas; dano 2) --- */
    if (g->sword_pickup_active &&
        rects_overlap(pl->x, pl->y, pl->w, pl->h,
                      g->sword_pickup.x, g->sword_pickup.y,
                      g->sword_pickup.w, g->sword_pickup.h)) {
        g->sword_pickup_active = false;
        g->weapons_owned |= (1 << W_RUNIC);
        audio_play_sfx(&g->wav_pickup);
        show_msg(g, "ESPADA RUNICA OBTIDA! Dano maior que a espada comum", 300);
        save_checkpoint(g);
        printf("[jogo] Espada Runica obtida!\n");
    }

    /* --- Reliquia Antiga (colecao; NAO e vendavel) --- */
    if (g->relic_pickup_active &&
        rects_overlap(pl->x, pl->y, pl->w, pl->h,
                      g->relic_pickup.x, g->relic_pickup.y,
                      g->relic_pickup.w, g->relic_pickup.h)) {
        g->relic_pickup_active = false;
        g->relic_count++;
        audio_play_sfx(&g->wav_pickup);
        show_msg(g, "RELIQUIA ANTIGA! De antes do Colapso. (nao vendavel)", 300);
        save_checkpoint(g);
        printf("[jogo] Reliquia Antiga obtida!\n");
    }

    /* --- Puzzle secreto: 3 runas escondidas nas plataformas da B --- */
    for (int i = 0; i < 3; i++) {
        if (g->secret_lit[i]) continue;
        if (rects_overlap(pl->x, pl->y, pl->w, pl->h,
                          g->secret_stones[i].x, g->secret_stones[i].y,
                          g->secret_stones[i].w, g->secret_stones[i].h)) {
            g->secret_lit[i] = true;
            audio_play_sfx(&g->wav_pickup);
            spawn_burst(g, g->secret_stones[i].x + 9, g->secret_stones[i].y + 9,
                        (SDL_Color){ 255, 215, 94, 255 }, 14, 2.5f);
            int lit = (g->secret_lit[0] ? 1 : 0) + (g->secret_lit[1] ? 1 : 0) +
                      (g->secret_lit[2] ? 1 : 0);
            char buf[96];
            snprintf(buf, sizeof(buf), "RUNA SECRETA %d/3 acesa!", lit);
            show_msg(g, buf, 180);
            printf("[jogo] runa secreta %d/3\n", lit);
            if (lit == 3 && !g->secret_heart) {
                g->secret_reward = true;
                audio_play_sfx(&g->wav_door);
                show_msg(g, "SEGREDO DESVENDADO! Algo brilha no nook...", 300);
                printf("[jogo] puzzle secreto resolvido — Coracao Antigo revelado\n");
            }
            save_checkpoint(g);
        }
    }

    /* --- Coracao Antigo (+1 coracao maximo) --- */
    if (g->secret_reward && !g->secret_heart &&
        rects_overlap(pl->x, pl->y, pl->w, pl->h,
                      g->secret_heart_pos.x, g->secret_heart_pos.y,
                      g->secret_heart_pos.w, g->secret_heart_pos.h)) {
        g->secret_heart = true;
        g->secret_reward = false;
        pl->max_hp += 2;
        pl->hp = pl->max_hp;
        audio_play_sfx(&g->wav_pickup);
        show_msg(g, "CORACAO ANTIGO! +1 coracao maximo!", 300);
        save_checkpoint(g);
        printf("[jogo] Coracao Antigo! max_hp=%d\n", pl->max_hp);
    }

    /* --- Baus (interagir com CIMA perto do bau) --- */
    if (in->up_pressed) {
        for (int i = 0; i < MAX_CHESTS; i++) {
            Chest *ch = &g->chests[i];
            if (ch->opened) continue;
            if (fabsf((pl->x + pl->w / 2) - (ch->x + 12)) < 60 &&
                fabsf((pl->y + pl->h) - (ch->y + 24)) < 60) {
                ch->opened = true;
                audio_play_sfx(&g->wav_door);
                if (ch->id == 0) {
                    /* nook secreto: armadura + pocao + ferro-velho raro */
                    g->armors_owned |= (1 << A_SCRAP);
                    if (g->potions < POTION_MAX) g->potions++;
                    g->rare_scrap++;
                    show_msg(g, "BAU: Armadura de Sucata + Pocao + Ferro Raro!", 300);
                } else if (ch->id == 1) {
                    int add = POTION_MAX - g->potions;
                    if (add > 2) add = 2;
                    g->potions += add;
                    show_msg(g, "BAU: +2 Pocoes de Cura!", 240);
                } else {
                    int add = POTION_MAX - g->potions;
                    if (add > 2) add = 2;
                    g->potions += add;
                    g->rare_scrap++;
                    show_msg(g, "BAU: +2 Pocoes + Ferro-velho Raro!", 300);
                }
                save_checkpoint(g);
                printf("[jogo] bau %d aberto\n", ch->id);
                break;
            }
        }
    }

    /* --- NPCs (interagir com CIMA perto do NPC) --- */
    if (in->up_pressed) {
        for (int i = 0; i < MAX_NPCS; i++) {
            NPC *npc = &g->npcs[i];
            if (fabsf((pl->x + pl->w / 2) - (npc->x + 14)) < 60 &&
                fabsf((pl->y + pl->h) - (npc->y + 42)) < 70) {
                g->dialog_npc = i;
                g->dialog_line = 0;
                g->dialog_shop = 0;
                g->state = ST_DIALOG;
                audio_play_sfx(&g->wav_click);
                printf("[jogo] conversando com %s\n", npc->name);
                break;
            }
        }
    }

    /* --- objetivo: portão de saída --- */
    if (rects_overlap(pl->x, pl->y, pl->w, pl->h,
                      g->goal.x, g->goal.y, g->goal.w, g->goal.h)) {
        g->state = ST_WIN;
        printf("[jogo] capítulo 1 concluído! tempo=%d:%02d runas=%d/3 "
               "memoria=%d ferro=%d chefe=derrotado\n",
               g->frames / 3600, (g->frames / 60) % 60, g->rune_count,
               g->memory_taken ? 1 : 0, g->scrap_count);
    }

    /* --- partículas --- */
    for (int i = 0; i < MAX_PARTICLES; i++) {
        Particle *p = &g->particles[i];
        if (p->life <= 0) continue;
        p->life--;
        p->x += p->vx;
        p->y += p->vy;
        p->vy += 0.25f;
    }

    /* --- câmera --- */
    float target_cam = pl->x + pl->w / 2 - VIEW_W / 2;
    if (target_cam < 0) target_cam = 0;
    if (target_cam > WORLD_W - VIEW_W) target_cam = WORLD_W - VIEW_W;
    g->cam_x += (target_cam - g->cam_x) * 0.15f;
}

/* ------------------------------------------------------------------ */
/* Render                                                              */
/* ------------------------------------------------------------------ */
/* Desenha uma textura repetida (tile) dentro de um retangulo. */
static void draw_tiled(SDL_Renderer *r, SDL_Texture *tex, int tw, int th,
                       int x, int y, int w, int h)
{
    if (!tex || tw <= 0 || th <= 0) return;
    for (int ty = y; ty < y + h; ty += th) {
        int sh = th;
        if (ty + sh > y + h) sh = y + h - ty;
        for (int tx = x; tx < x + w; tx += tw) {
            int sw = tw;
            if (tx + sw > x + w) sw = x + w - tx;
            SDL_Rect src = { 0, 0, sw, sh };
            SDL_Rect dst = { tx, ty, sw, sh };
            SDL_RenderCopy(r, tex, &src, &dst);
        }
    }
}

static void render_background(Game *g)
{
    SDL_Renderer *r = g->renderer;
    /* céu escuro */
    SDL_SetRenderDrawColor(r, 10, 12, 26, 255);
    SDL_RenderClear(r);
    if (g->scenery_ok) {
        /* fundo em camadas (arte aprovada): cidade em ruinas longe
         * (parallax 0.12) + floresta perto (parallax 0.28, embaixo). */
        const SpriteFrame *far = sprites_find(&g->scenery, "bg_far");
        const SpriteFrame *near = sprites_find(&g->scenery, "bg_near");
        if (far) {
            int off = (int)(g->cam_x * 0.12f);
            SDL_Rect dst = { -off, 0, far->w, far->h };
            SDL_RenderCopy(r, far->tex, NULL, &dst);
        }
        if (near) {
            int off = (int)(g->cam_x * 0.28f);
            SDL_Rect dst = { -off, VIEW_H - near->h, near->w, near->h };
            SDL_RenderCopy(r, near->tex, NULL, &dst);
        }
        return;
    }
    /* fallback (sem arte): estrelas + lua */
    SDL_SetRenderDrawColor(r, 120, 180, 220, 255);
    int n_stars = (g->settings.quality == 1) ? 20 : 40;
    for (int i = 0; i < n_stars; i++) {
        int sx = (i * 173 + 41) % VIEW_W;
        int sy = (i * 97 + 13) % 200;
        SDL_RenderDrawPoint(r, sx, sy);
    }
    /* lua/planeta quebrado */
    SDL_SetRenderDrawColor(r, 90, 110, 150, 255);
    for (int i = 0; i < 5; i++) {
        SDL_Rect moon = { 760 - i * 3, 40 + i * 8, 70 - i * 8, 14 };
        SDL_RenderFillRect(r, &moon);
    }
}

/* Dica de tutorial conforme a posição do jogador (seção A e puzzle). */
static const char *hint_for_x(Game *g)
{
    float x = g->player.x;
    if (g->boss_active && !g->boss.dead)
        return "GUARDIAO: pulo duplo passa por cima dele! Ataque so atordoado.";
    if (g->player.has_hook && x > 6800)
        return "Gancho de Plasma! Aperte E / ZL perto do anel ciano";
    if (x >= 4800 && x < 5800 && !g->puzzle_solved)
        return "As runas na parede mostram a ordem. Pise nas placas na ordem certa.";
    if (x < 300)   return "Mover: setas / A,D  —  analogico no Switch";
    if (x < 700)   return "Pular: Espaco / B  —  segure para pular mais alto";
    if (x < 1150)  return "Atacar: X / Y  —  a espada corta robos e projeteis";
    if (x < 1500)  return "Dash: Shift / L-R  —  atravessa o perigo sem levar dano";
    if (x < 2400)  return "Buracos matam. Corra e pule.";
    if (x >= 2600 && x < 2950 && !(g->weapons_owned & (1 << W_LASER)))
        return "Algo brilha na plataforma acima... (Arma Laser)";
    if (x >= 4400 && x < 4700)
        return "Uma parede rachada... parece oca. (CIMA perto de NPCs e baus)";
    if (x < 3100)  return "Ruinas: ha runas e ferro-velho nas plataformas";
    return NULL;
}

/* Circulo (anel) e disco translucido, por segmentos de reta. */
static void draw_circle_outline(SDL_Renderer *r, int cx, int cy, int rad,
                                SDL_Color c)
{
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
    const int SEG = 40;
    int px = cx + rad, py = cy;
    for (int i = 1; i <= SEG; i++) {
        float a = (float)i / SEG * 2.0f * (float)M_PI;
        int x = cx + (int)(cosf(a) * rad);
        int y = cy + (int)(sinf(a) * rad * 0.85f);
        SDL_RenderDrawLine(r, px, py, x, y);
        px = x; py = y;
    }
}

static void draw_circle_fill(SDL_Renderer *r, int cx, int cy, int rad,
                             SDL_Color c)
{
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
    for (int dy = -rad; dy <= rad; dy += 4) {
        float t = 1.0f - (float)(dy * dy) / (float)(rad * rad);
        if (t < 0) continue;
        int hw = (int)(sqrtf(t) * rad);
        SDL_RenderDrawLine(r, cx - hw, cy + (int)(dy * 0.85f),
                           cx + hw, cy + (int)(dy * 0.85f));
    }
}

static void render_world(Game *g)
{
    SDL_Renderer *r = g->renderer;
    const SpriteFrame *tile_top = g->scenery_ok
        ? sprites_find(&g->scenery, "tile_top") : NULL;
    const SpriteFrame *tile_fill = g->scenery_ok
        ? sprites_find(&g->scenery, "tile_fill") : NULL;
    /* plataformas: tiles reais (pedra com musgo e runas ciano) */
    for (int i = 0; i < g->n_platforms; i++) {
        Platform *p = &g->platforms[i];
        if (!p->active) continue;
        int px = (int)(p->x - g->cam_x);
        SDL_Rect body = { px, (int)p->y, (int)p->w, (int)p->h };
        if (i == g->door_idx) {
            /* porta do Núcleo: metal com runas */
            SDL_SetRenderDrawColor(r, 80, 90, 110, 255);
            SDL_RenderFillRect(r, &body);
            SDL_SetRenderDrawColor(r, 0, 229, 255, 255);
            SDL_Rect l1 = { body.x + 4, body.y + 20, 4, body.h - 40 };
            SDL_RenderFillRect(r, &l1);
            SDL_Rect l2 = { body.x + body.w - 8, body.y + 20, 4, body.h - 40 };
            SDL_RenderFillRect(r, &l2);
            continue;
        }
        if (tile_top && tile_fill) {
            /* topo com musgo/runas (faixa de 26px) + corpo de pedra */
            SDL_Rect top_src = { 0, 0, tile_top->w, 26 };
            SDL_Rect top_dst = { px, (int)p->y, (int)p->w, 26 };
            /* repete a faixa na horizontal (a textura tem 552px) */
            for (int tx = px; tx < px + (int)p->w; tx += tile_top->w) {
                int sw = tile_top->w;
                if (tx + sw > px + (int)p->w) sw = px + (int)p->w - tx;
                SDL_Rect s = { 0, 0, sw, 26 };
                SDL_Rect d = { tx, (int)p->y, sw, 26 };
                SDL_RenderCopy(r, tile_top->tex, &s, &d);
            }
            (void)top_src; (void)top_dst;
            if (p->h > 26)
                draw_tiled(r, tile_fill->tex, 64, 64, px, (int)p->y + 26,
                           (int)p->w, (int)p->h - 26);
        } else {
            SDL_SetRenderDrawColor(r, 52, 48, 66, 255);
            SDL_RenderFillRect(r, &body);
            SDL_Rect top = { px, (int)p->y, (int)p->w, 5 };
            SDL_SetRenderDrawColor(r, 90, 140, 90, 255);
            SDL_RenderFillRect(r, &top);
            SDL_Rect rune_line = { px + 6, (int)p->y + 10,
                                   (int)p->w - 12, 3 };
            SDL_SetRenderDrawColor(r, 0, 229, 255, 255);
            SDL_RenderFillRect(r, &rune_line);
        }
    }

    /* --- decoracao do cenario (arte aprovada) --- */
    if (g->scenery_ok) {
        const SpriteFrame *rocks = sprites_find(&g->scenery, "rocks");
        const SpriteFrame *crystals = sprites_find(&g->scenery, "crystals");
        const SpriteFrame *gate = sprites_find(&g->scenery, "gate_metal");
        const SpriteFrame *door = sprites_find(&g->scenery, "door_wood");
        /* pilha de pedras no chao da secao A */
        if (rocks) {
            SDL_Rect dst = { (int)(1200 - g->cam_x), 500 - 90, 120, 90 };
            if (dst.x + dst.w > 0 && dst.x < VIEW_W)
                SDL_RenderCopy(r, rocks->tex, NULL, &dst);
        }
        /* cristais perto do nucleo de memoria */
        if (crystals) {
            SDL_Rect dst = { (int)(3900 - g->cam_x), 500 - 70, 90, 70 };
            if (dst.x + dst.w > 0 && dst.x < VIEW_W)
                SDL_RenderCopy(r, crystals->tex, NULL, &dst);
        }
        /* portao de metal ao fundo da arena (decorativo) */
        if (gate) {
            SDL_Rect dst = { (int)(6300 - g->cam_x), 200, 300, 300 };
            if (dst.x + dst.w > 0 && dst.x < VIEW_W)
                SDL_RenderCopy(r, gate->tex, NULL, &dst);
        }
        /* porta de madeira no portao de saida */
        if (door) {
            SDL_Rect dst = { (int)(g->goal.x - g->cam_x) - 38,
                             (int)g->goal.y - 10, 120, 130 };
            SDL_RenderCopy(r, door->tex, NULL, &dst);
        }
        /* parede falsa (passagem secreta, x 4450): pedra rachada com
         * uma runa fraca — nao tem colisao, da para atravessar. */
        if (tile_fill) {
            SDL_Rect wall = { (int)(4450 - g->cam_x), 420, 70, 80 };
            if (wall.x + wall.w > 0 && wall.x < VIEW_W) {
                draw_tiled(r, tile_fill->tex, 64, 64, wall.x, wall.y,
                           wall.w, wall.h);
                SDL_SetRenderDrawColor(r, 20, 20, 26, 255);
                SDL_RenderDrawLine(r, wall.x + 10, wall.y + 8,
                                   wall.x + 30, wall.y + 40);
                SDL_RenderDrawLine(r, wall.x + 30, wall.y + 40,
                                   wall.x + 18, wall.y + 72);
                SDL_SetRenderDrawColor(r, 0, 229, 255, 120);
                SDL_Rect rune = { wall.x + 28, wall.y + 30, 14, 14 };
                SDL_RenderDrawRect(r, &rune);
            }
        }
    }

    /* parede com a dica do puzzle (3 losangos na ordem certa) */
    if (g->cam_x < 5800 && g->cam_x + VIEW_W > 4900) {
        SDL_Rect panel = { (int)(5000 - g->cam_x), 330, 560, 90 };
        SDL_SetRenderDrawColor(r, 20, 24, 44, 255);
        SDL_RenderFillRect(r, &panel);
        SDL_SetRenderDrawColor(r, 0, 229, 255, 255);
        SDL_RenderDrawRect(r, &panel);
        /* ordem: ciano -> ouro -> vermelha */
        SDL_Color order_cols[3] = {
            { 0, 229, 255, 255 }, { 255, 215, 94, 255 }, { 192, 32, 32, 255 }
        };
        for (int i = 0; i < 3; i++) {
            int cx = (int)(5120 + i * 140 - g->cam_x);
            int cy = 375;
            SDL_SetRenderDrawColor(r, order_cols[i].r, order_cols[i].g,
                                   order_cols[i].b, 255);
            /* losango */
            for (int d = 0; d < 14; d++) {
                SDL_RenderDrawLine(r, cx - d, cy, cx, cy - d);
                SDL_RenderDrawLine(r, cx, cy - d, cx + d, cy);
                SDL_RenderDrawLine(r, cx + d, cy, cx, cy + d);
                SDL_RenderDrawLine(r, cx, cy + d, cx - d, cy);
            }
            if (i < 2) {
                SDL_SetRenderDrawColor(r, 200, 200, 200, 255);
                SDL_RenderDrawLine(r, cx + 24, cy, cx + 116, cy);
            }
        }
    }

    /* placas do puzzle */
    for (int i = 0; i < 3; i++) {
        Plate *pt = &g->plates[i];
        int sink = pt->pressed ? 6 : 0;
        SDL_Rect pad = { (int)(pt->x - g->cam_x), (int)pt->y + sink,
                         (int)pt->w, (int)pt->h - sink };
        SDL_SetRenderDrawColor(r, pt->color.r, pt->color.g, pt->color.b, 255);
        SDL_RenderFillRect(r, &pad);
        SDL_Rect rim = pad;
        SDL_SetRenderDrawColor(r, 220, 220, 220, 255);
        SDL_RenderDrawRect(r, &rim);
        if (pt->pressed) {
            SDL_Rect glow = { pad.x + 4, pad.y + 4, pad.w - 8, pad.h - 8 };
            SDL_SetRenderDrawColor(r, 255, 255, 255, 255);
            SDL_RenderFillRect(r, &glow);
        }
    }

    /* fragmentos de runa (sprite real v1; fallback: placeholder) */
    const SpriteFrame *rune_fr = g->items_ok
        ? sprites_find(&g->items_set, "rune") : NULL;
    for (int i = 0; i < MAX_RUNES; i++) {
        if (g->rune_taken[i]) continue;
        float bob = sinf(g->frames * 0.06f) * 5.0f;
        if (rune_fr) {
            SDL_Rect dst = { (int)(g->runes[i].x - g->cam_x - 5),
                             (int)(g->runes[i].y + bob - 4), 30, 27 };
            SDL_RenderCopy(r, rune_fr->tex, NULL, &dst);
        } else {
            SDL_Rect dst = { (int)(g->runes[i].x - g->cam_x - 5),
                             (int)(g->runes[i].y + bob - 4), 30, 27 };
            SDL_RenderCopy(r, g->tex_rune, NULL, &dst);
        }
    }

    /* ferro-velho (sprite real v1; fallback: quadrado dourado) */
    const SpriteFrame *scrap_fr = g->items_ok
        ? sprites_find(&g->items_set, "scrap") : NULL;
    for (int i = 0; i < MAX_SCRAP; i++) {
        if (g->scrap_taken[i]) continue;
        float bob = sinf(g->frames * 0.08f + i) * 3.0f;
        if (scrap_fr) {
            SDL_Rect s = { (int)(g->scrap[i].x - g->cam_x - 4),
                           (int)(g->scrap[i].y + bob - 2), 22, 16 };
            SDL_RenderCopy(r, scrap_fr->tex, NULL, &s);
        } else {
            SDL_Rect s = { (int)(g->scrap[i].x - g->cam_x),
                           (int)(g->scrap[i].y + bob), 14, 14 };
            SDL_SetRenderDrawColor(r, 255, 215, 94, 255);
            SDL_RenderFillRect(r, &s);
            SDL_SetRenderDrawColor(r, 160, 120, 20, 255);
            SDL_RenderDrawRect(r, &s);
        }
    }

    /* núcleo de memória */
    if (!g->memory_taken) {
        float bob = sinf(g->frames * 0.05f) * 5.0f;
        SDL_Rect dst = { (int)(g->memory.x - g->cam_x - 4),
                         (int)(g->memory.y + bob - 4), 33, 27 };
        SDL_RenderCopy(r, g->tex_memory, NULL, &dst);
    }

    /* Gancho de Plasma (drop do chefe) */
    if (g->hook_pickup_active) {
        float bob = sinf(g->frames * 0.06f) * 5.0f;
        SDL_Rect dst = { (int)(g->hook_pickup.x - g->cam_x),
                         (int)(g->hook_pickup.y + bob - 6), 24, 24 };
        SDL_RenderCopy(r, g->tex_hook, NULL, &dst);
    }

    /* anel do gancho (ponto de ancoragem sobre o buraco final) */
    {
        int ax = (int)(g->anchor_x - g->cam_x);
        int ay = (int)g->anchor_y;
        int rad = 16 + (int)(sinf(g->frames * 0.08f) * 3.0f);
        SDL_SetRenderDrawColor(r, 0, 229, 255, 255);
        for (int a = 0; a < 360; a += 15) {
            double r1 = a * M_PI / 180.0, r2 = (a + 15) * M_PI / 180.0;
            SDL_RenderDrawLine(r, ax + (int)(cos(r1) * rad), ay + (int)(sin(r1) * rad),
                               ax + (int)(cos(r2) * rad), ay + (int)(sin(r2) * rad));
        }
        SDL_Rect dot = { ax - 3, ay - 3, 6, 6 };
        SDL_SetRenderDrawColor(r, 255, 255, 255, 255);
        SDL_RenderFillRect(r, &dot);
    }

    /* inimigos (sprites reais v1; fallback: placeholder em codigo) */
    for (int i = 0; i < g->n_enemies; i++) {
        Enemy *e = &g->enemies[i];
        if (!e->alive) continue;
        float ex = e->x - g->cam_x, ey = e->y;
        bool flip = e->vx < 0;
        const SpriteFrame *fr = NULL;
        if (g->sprites_ok) {
            if (e->type == EN_SHOOTER)
                fr = sprites_find(&g->sprites, "robot_walk_1");
            else
                fr = sprites_find(&g->sprites,
                    ((int)(e->x / 60) % 2 == 0) ? "robot_walk_0" : "robot_idle");
        }
        if (fr) {
            if (e->flash > 0 && (g->frames % 4) < 2)
                SDL_SetTextureColorMod((SDL_Texture *)fr->tex, 255, 60, 60);
            else
                SDL_SetTextureColorMod((SDL_Texture *)fr->tex, 255, 255, 255);
            draw_frame(r, fr, ex + 16, ey + 28, 44, flip);
            SDL_SetTextureColorMod((SDL_Texture *)fr->tex, 255, 255, 255);
        } else {
            SDL_Rect dst = { (int)ex, (int)ey, 32, 28 };
            if (e->type == EN_SHOOTER) {
                /* atirador: olho maior + canhão */
                SDL_SetRenderDrawColor(r, 255, 42, 42, 255);
                SDL_Rect eye = { dst.x + 12, dst.y + 6, 8, 8 };
                SDL_RenderFillRect(r, &eye);
            }
            if (e->flash > 0 && (g->frames % 4) < 2)
                SDL_SetTextureColorMod(g->tex_robot, 255, 60, 60);
            else
                SDL_SetTextureColorMod(g->tex_robot, 255, 255, 255);
            SDL_RenderCopyEx(r, g->tex_robot, NULL, &dst, 0, NULL,
                             e->vx > 0 ? SDL_FLIP_NONE : SDL_FLIP_HORIZONTAL);
        }
        /* barra de HP do inimigo (só quando ferido) */
        if (e->hp < 3) {
            SDL_Rect bg = { (int)ex, (int)ey - 8, 32, 4 };
            SDL_SetRenderDrawColor(r, 40, 40, 40, 255);
            SDL_RenderFillRect(r, &bg);
            SDL_Rect fg = { (int)ex, (int)ey - 8, 32 * e->hp / 3, 4 };
            SDL_SetRenderDrawColor(r, 255, 42, 42, 255);
            SDL_RenderFillRect(r, &fg);
        }
    }

    /* projéteis */
    for (int i = 0; i < MAX_BULLETS; i++) {
        Bullet *b = &g->bullets[i];
        if (!b->alive) continue;
        SDL_Rect br = { (int)(b->x - g->cam_x - 4), (int)(b->y - 4), 8, 8 };
        SDL_SetRenderDrawColor(r, 255, 42, 42, 255);
        SDL_RenderFillRect(r, &br);
    }

    /* chefe: Guardião Enferrujado (sprites reais v1 por estado) */
    if (g->boss_active && !g->boss.dead) {
        Boss *b = &g->boss;
        /* AURA CORROMPIDA: anel vermelho escuro pulsante. No telegraph /
         * windup ela pulsa mais forte e fica laranja — o aviso do golpe. */
        if (b->state != B_STUNNED) {
            bool telegraph = (b->state == B_TELEGRAPH || b->state == B_WINDUP);
            float pulse = telegraph ? sinf(g->frames * 0.20f) * 10.0f
                                    : sinf(g->frames * 0.08f) * 5.0f;
            int bcx = (int)(b->x - g->cam_x + b->w / 2);
            int bcy = (int)(b->y + b->h / 2);
            int rad = AURA_R + (int)pulse;
            SDL_Color fill = telegraph ? (SDL_Color){ 255, 60, 20, 26 }
                                       : (SDL_Color){ 139, 0, 0, 20 };
            SDL_Color ring = telegraph ? (SDL_Color){ 255, 80, 30, 200 }
                                       : (SDL_Color){ 160, 16, 16, 140 };
            draw_circle_fill(r, bcx, bcy, rad, fill);
            draw_circle_outline(r, bcx, bcy, rad, ring);
            draw_circle_outline(r, bcx, bcy, rad - 8,
                                (SDL_Color){ ring.r, ring.g, ring.b, 90 });
        }
        const SpriteFrame *fr = NULL;
        if (g->sprites_ok) {
            switch (b->state) {
                case B_WINDUP: fr = sprites_find(&g->sprites, "boss_windup"); break;
                case B_SLAM:   fr = sprites_find(&g->sprites, "boss_slam"); break;
                case B_STUNNED: fr = sprites_find(&g->sprites, "boss_stunned"); break;
                default:       fr = sprites_find(&g->sprites, "boss_idle"); break;
            }
        }
        if (fr) {
            if (b->flash > 0 && (g->frames % 4) < 2)
                SDL_SetTextureColorMod(fr->tex, 255, 60, 60);
            else if (b->state == B_STUNNED)
                SDL_SetTextureColorMod(fr->tex, 255, 255, 120);
            else if (b->state == B_TELEGRAPH && (g->frames % 6) < 3)
                SDL_SetTextureColorMod(fr->tex, 255, 120, 120);
            else
                SDL_SetTextureColorMod(fr->tex, 255, 255, 255);
            draw_frame(r, fr, b->x - g->cam_x + b->w / 2, b->y + b->h, 130,
                       b->dir < 0);
            SDL_SetTextureColorMod(fr->tex, 255, 255, 255);
        } else {
            SDL_Rect dst = { (int)(b->x - g->cam_x), (int)b->y, b->w, b->h };
            if (b->flash > 0 && (g->frames % 4) < 2)
                SDL_SetTextureColorMod(g->tex_robot, 255, 60, 60);
            else if (b->state == B_STUNNED)
                SDL_SetTextureColorMod(g->tex_robot, 255, 255, 120);
            else if (b->state == B_TELEGRAPH && (g->frames % 6) < 3)
                SDL_SetTextureColorMod(g->tex_robot, 255, 120, 120);
            else
                SDL_SetTextureColorMod(g->tex_robot, 255, 255, 255);
            SDL_RenderCopyEx(r, g->tex_robot, NULL, &dst, 0, NULL,
                             b->dir > 0 ? SDL_FLIP_NONE : SDL_FLIP_HORIZONTAL);
        }
        if (b->state == B_STUNNED)
            draw_text(g, g->font_small, "ATORDOADO!",
                      (int)(b->x - g->cam_x) + b->w / 2,
                      (int)b->y - 26, (SDL_Color){ 255, 215, 94, 255 }, true);
    }

    /* jogador (sprites reais v1 com animacao por estado) */
    {
        Player *pl = &g->player;
        if (!(pl->invuln > 0 && (g->frames % 6) < 3)) {  /* pisca ao levar dano */
            const SpriteFrame *fr = NULL;
            char fname[48];
            if (g->sprites_ok) {
                if (pl->attack_timer > 0) {
                    fr = sprites_find(&g->sprites, "player_attack_0");
                } else if (pl->dash_timer > 0) {
                    int di = 2 - (pl->dash_timer * 3) / DASH_FRAMES;
                    if (di < 0) di = 0;
                    if (di > 2) di = 2;
                    snprintf(fname, sizeof(fname), "player_dash_%d", di);
                    fr = sprites_find(&g->sprites, fname);
                } else if (!pl->on_ground) {
                    fr = sprites_find(&g->sprites,
                        pl->vy < -4 ? "player_jump_0" :
                        (pl->vy > 4 ? "player_jump_2" : "player_jump_1"));
                } else if (pl->vx != 0) {
                    snprintf(fname, sizeof(fname), "player_walk_%d",
                             (g->frames / 6) % 9);
                    fr = sprites_find(&g->sprites, fname);
                } else {
                    fr = sprites_find(&g->sprites,
                        (g->frames / 30) % 2 == 0 ? "player_idle_0"
                                                  : "player_idle_1");
                }
            }
            if (fr) {
                draw_frame(r, fr, pl->x - g->cam_x + pl->w / 2,
                           pl->y + pl->h, 56, pl->facing < 0);
                /* Arma Laser equipada: a pistola na mao do jogador */
                if (g->weapon == W_LASER && g->laser_ok) {
                    const SpriteFrame *gun = sprites_find(&g->laser_set, "laser_gun");
                    if (gun) {
                        int gw = 34, gh = 28;
                        int gx = (int)(pl->x - g->cam_x + pl->w / 2) +
                                 (pl->facing > 0 ? 2 : -2 - gw);
                        int gy = (int)pl->y + 18;
                        SDL_Rect gdst = { gx, gy, gw, gh };
                        SDL_RenderCopyEx(r, gun->tex, NULL, &gdst, 0, NULL,
                                         pl->facing > 0 ? SDL_FLIP_NONE
                                                        : SDL_FLIP_HORIZONTAL);
                    }
                }
            } else {
                SDL_Rect dst = { (int)(pl->x - g->cam_x - 2), (int)pl->y - 2, 32, 40 };
                SDL_RenderCopyEx(r, g->tex_player, NULL, &dst, 0, NULL,
                                 pl->facing > 0 ? SDL_FLIP_NONE : SDL_FLIP_HORIZONTAL);
                /* golpe da espada (so no placeholder: o frame de ataque
                 * real ja tem a explosao da espada desenhada) */
                if (pl->attack_timer > 0) {
                    SDL_Rect slash = { (int)(pl->x - g->cam_x) + (pl->facing > 0 ? 10 : -46),
                                       (int)pl->y - 12, 64, 64 };
                    SDL_RenderCopyEx(r, g->tex_slash, NULL, &slash, 0, NULL,
                                     pl->facing > 0 ? SDL_FLIP_NONE : SDL_FLIP_HORIZONTAL);
                }
            }
            /* linha do gancho */
            if (pl->grappling) {
                SDL_SetRenderDrawColor(r, 46, 230, 200, 255);
                SDL_RenderDrawLine(r, (int)(pl->x - g->cam_x + pl->w / 2),
                                   (int)(pl->y + pl->h / 2),
                                   (int)(g->anchor_x - g->cam_x),
                                   (int)g->anchor_y);
            }
        }
    }

    /* --- coletaveis opcionais (flutuando, com brilho) --- */
    {
        float bob = sinf(g->frames * 0.06f) * 4.0f;
        const SpriteFrame *gun = g->laser_ok
            ? sprites_find(&g->laser_set, "laser_gun") : NULL;
        if (g->laser_pickup_active) {
            if (gun) {
                SDL_Rect dst = { (int)(g->laser_pickup.x - g->cam_x - 8),
                                 (int)(g->laser_pickup.y + bob - 8), 44, 36 };
                SDL_RenderCopy(r, gun->tex, NULL, &dst);
            } else {
                SDL_SetRenderDrawColor(r, 0, 229, 255, 255);
                SDL_Rect dst = { (int)(g->laser_pickup.x - g->cam_x),
                                 (int)(g->laser_pickup.y + bob), 28, 14 };
                SDL_RenderFillRect(r, &dst);
            }
        }
        if (g->sword_pickup_active) {
            /* Espada Runica (sprite real v1; fallback: lamina dourada) */
            const SpriteFrame *sword_fr = g->items_ok
                ? sprites_find(&g->items_set, "sword") : NULL;
            int sx = (int)(g->sword_pickup.x - g->cam_x);
            int sy = (int)(g->sword_pickup.y + bob);
            if (sword_fr) {
                SDL_Rect dst = { sx + 2, sy - 8, 22, 48 };
                SDL_RenderCopy(r, sword_fr->tex, NULL, &dst);
            } else {
                SDL_SetRenderDrawColor(r, 255, 215, 94, 255);
                SDL_Rect blade = { sx + 12, sy, 5, 26 };
                SDL_RenderFillRect(r, &blade);
                SDL_SetRenderDrawColor(r, 120, 90, 40, 255);
                SDL_Rect hilt = { sx + 8, sy + 26, 13, 5 };
                SDL_RenderFillRect(r, &hilt);
            }
        }
        if (g->relic_pickup_active) {
            /* Reliquia Antiga: losango dourado antigo */
            int rx = (int)(g->relic_pickup.x - g->cam_x) + 12;
            int ry = (int)(g->relic_pickup.y + bob) + 12;
            SDL_SetRenderDrawColor(r, 255, 215, 94, 255);
            for (int d = 0; d < 12; d++) {
                SDL_RenderDrawLine(r, rx - d, ry, rx, ry - d);
                SDL_RenderDrawLine(r, rx, ry - d, rx + d, ry);
                SDL_RenderDrawLine(r, rx + d, ry, rx, ry + d);
                SDL_RenderDrawLine(r, rx, ry + d, rx - d, ry);
            }
        }
    }

    /* --- puzzle secreto: runas escondidas + Coracao Antigo --- */
    for (int i = 0; i < 3; i++) {
        if (g->secret_lit[i]) {
            int sx = (int)(g->secret_stones[i].x - g->cam_x) + 9;
            int sy = (int)g->secret_stones[i].y + 9;
            SDL_SetRenderDrawColor(r, 255, 215, 94, 255);
            for (int d = 0; d < 9; d++) {
                SDL_RenderDrawLine(r, sx - d, sy, sx, sy - d);
                SDL_RenderDrawLine(r, sx, sy - d, sx + d, sy);
                SDL_RenderDrawLine(r, sx + d, sy, sx, sy + d);
                SDL_RenderDrawLine(r, sx, sy + d, sx - d, sy);
            }
        } else {
            /* runa secreta apagada: sprite real v1 (e uma runa) */
            int sx = (int)(g->secret_stones[i].x - g->cam_x);
            int sy = (int)g->secret_stones[i].y;
            if (rune_fr) {
                SDL_Rect st = { sx - 3, sy - 3, 24, 24 };
                SDL_SetTextureColorMod(rune_fr->tex, 120, 140, 160);
                SDL_RenderCopy(r, rune_fr->tex, NULL, &st);
                SDL_SetTextureColorMod(rune_fr->tex, 255, 255, 255);
            } else {
                SDL_SetRenderDrawColor(r, 0, 229, 255, 255);
                SDL_Rect st = { sx + 3, sy + 3, 12, 12 };
                SDL_RenderFillRect(r, &st);
                SDL_SetRenderDrawColor(r, 10, 40, 50, 255);
                SDL_RenderDrawRect(r, &st);
            }
        }
    }
    if (g->secret_reward && !g->secret_heart) {
        float bob = sinf(g->frames * 0.06f) * 4.0f;
        SDL_Rect dst = { (int)(g->secret_heart_pos.x - g->cam_x),
                         (int)(g->secret_heart_pos.y + bob), 24, 21 };
        SDL_SetRenderDrawColor(r, 255, 60, 90, 255);
        SDL_RenderFillRect(r, &dst);
        SDL_SetRenderDrawColor(r, 255, 215, 94, 255);
        SDL_RenderDrawRect(r, &dst);
    }

    /* --- baus (sprite real v1; fallback: caixa procedural) --- */
    const SpriteFrame *chest_fr = g->items_ok
        ? sprites_find(&g->items_set, "chest") : NULL;
    for (int i = 0; i < MAX_CHESTS; i++) {
        Chest *ch = &g->chests[i];
        int cx = (int)(ch->x - g->cam_x);
        int cy = (int)ch->y;
        if (cx + 30 < 0 || cx > VIEW_W) continue;
        if (chest_fr) {
            /* aberto: sprite escurecido (ja saqueado) */
            if (ch->opened)
                SDL_SetTextureColorMod(chest_fr->tex, 130, 130, 130);
            SDL_Rect dst = { cx - 6, cy - 8, 40, 30 };
            SDL_RenderCopy(r, chest_fr->tex, NULL, &dst);
            if (ch->opened)
                SDL_SetTextureColorMod(chest_fr->tex, 255, 255, 255);
            continue;
        }
        SDL_SetRenderDrawColor(r, 120, 80, 30, 255);
        SDL_Rect box = { cx, cy, 28, 22 };
        SDL_RenderFillRect(r, &box);
        SDL_SetRenderDrawColor(r, 255, 215, 94, 255);
        SDL_Rect trim = { cx, cy + 9, 28, 3 };
        SDL_RenderFillRect(r, &trim);
        if (ch->opened) {
            /* tampa aberta */
            SDL_SetRenderDrawColor(r, 80, 55, 20, 255);
            SDL_Rect lid = { cx + 2, cy - 8, 24, 8 };
            SDL_RenderFillRect(r, &lid);
        } else {
            SDL_SetRenderDrawColor(r, 60, 40, 15, 255);
            SDL_Rect lid = { cx, cy - 4, 28, 6 };
            SDL_RenderFillRect(r, &lid);
        }
    }

    /* --- NPCs (placeholder em codigo; arte final passa pelo Lucas) --- */
    for (int i = 0; i < MAX_NPCS; i++) {
        NPC *npc = &g->npcs[i];
        int nx = (int)(npc->x - g->cam_x);
        int ny = (int)npc->y;
        if (nx + 40 < 0 || nx > VIEW_W) continue;
        /* manto + cabeca + cinto (cores diferentes por NPC) */
        SDL_Color robe = (npc->kind == 0) ? (SDL_Color){ 90, 110, 60, 255 }
                                          : (SDL_Color){ 90, 60, 130, 255 };
        SDL_SetRenderDrawColor(r, robe.r, robe.g, robe.b, 255);
        SDL_Rect body = { nx, ny, 28, 42 };
        SDL_RenderFillRect(r, &body);
        SDL_SetRenderDrawColor(r, 220, 190, 150, 255);
        SDL_Rect head = { nx + 7, ny - 10, 14, 12 };
        SDL_RenderFillRect(r, &head);
        SDL_SetRenderDrawColor(r, robe.r / 2, robe.g / 2, robe.b / 2, 255);
        SDL_Rect hood = { nx + 4, ny - 12, 20, 6 };
        SDL_RenderFillRect(r, &hood);
        /* "!" quando o jogador esta perto (da para conversar) */
        float pdx = (g->player.x + g->player.w / 2) - (npc->x + 14);
        if (fabsf(pdx) < 60 && fabsf(g->player.y - npc->y) < 70) {
            draw_text(g, g->font_small, "!", nx + 14, ny - 34,
                      (SDL_Color){ 255, 215, 94, 255 }, true);
            draw_text(g, g->font_small, npc->name, nx + 14, ny - 52,
                      (SDL_Color){ 220, 230, 255, 255 }, true);
        }
    }

    /* --- tiros do laser --- */
    {
        const SpriteFrame *bolt = g->laser_ok
            ? sprites_find(&g->laser_set, "laser_bolt") : NULL;
        for (int i = 0; i < MAX_LASER_BOLTS; i++) {
            LaserBolt *lb = &g->laser_bolts[i];
            if (!lb->alive) continue;
            if (bolt) {
                SDL_Rect dst = { (int)(lb->x - g->cam_x) - 22,
                                 (int)lb->y - 6, 44, 12 };
                SDL_RenderCopyEx(r, bolt->tex, NULL, &dst, 0, NULL,
                                 lb->vx > 0 ? SDL_FLIP_NONE
                                            : SDL_FLIP_HORIZONTAL);
            } else {
                SDL_SetRenderDrawColor(r, 0, 229, 255, 255);
                SDL_Rect dst = { (int)(lb->x - g->cam_x) - 16,
                                 (int)lb->y - 3, 32, 6 };
                SDL_RenderFillRect(r, &dst);
            }
        }
    }

    /* portão de saída (objetivo) */
    {
        SDL_Rect gate = { (int)(g->goal.x - g->cam_x), (int)g->goal.y,
                          (int)g->goal.w, (int)g->goal.h };
        SDL_SetRenderDrawColor(r, 0, 180, 200, 255);
        SDL_RenderFillRect(r, &gate);
        SDL_Rect inner = { gate.x + 6, gate.y + 8, gate.w - 12, gate.h - 16 };
        SDL_SetRenderDrawColor(r, 0, 229, 255, 255);
        SDL_RenderFillRect(r, &inner);
    }

    /* partículas */
    for (int i = 0; i < MAX_PARTICLES; i++) {
        Particle *p = &g->particles[i];
        if (p->life <= 0) continue;
        SDL_SetRenderDrawColor(r, p->color.r, p->color.g, p->color.b, 255);
        SDL_Rect pr = { (int)(p->x - g->cam_x), (int)p->y, p->size, p->size };
        SDL_RenderFillRect(r, &pr);
    }
}

static void render_hud(Game *g)
{
    /* corações (HP em MEIAS-vidas: cheio / meio / vazio) */
    int hearts = (g->player.max_hp + 1) / 2;
    for (int i = 0; i < hearts; i++) {
        SDL_Rect dst = { 16 + i * 30, 14, 21, 18 };
        int halves = g->player.hp - i * 2;
        if (halves >= 2) {
            SDL_RenderCopy(g->renderer, g->tex_heart, NULL, &dst);
        } else if (halves == 1) {
            /* meio coracao: metade esquerda da textura */
            SDL_Rect src = { 0, 0, SPR_HEART_W / 2, SPR_HEART_H };
            SDL_Rect half = { dst.x, dst.y, dst.w / 2, dst.h };
            SDL_RenderCopy(g->renderer, g->tex_heart, &src, &half);
            SDL_SetTextureColorMod(g->tex_heart, 60, 60, 60);
            SDL_Rect rest = { dst.x + dst.w / 2, dst.y,
                              dst.w - dst.w / 2, dst.h };
            SDL_Rect src2 = { SPR_HEART_W / 2, 0,
                              SPR_HEART_W - SPR_HEART_W / 2, SPR_HEART_H };
            SDL_RenderCopy(g->renderer, g->tex_heart, &src2, &rest);
            SDL_SetTextureColorMod(g->tex_heart, 255, 255, 255);
        } else {
            SDL_SetTextureColorMod(g->tex_heart, 60, 60, 60);
            SDL_RenderCopy(g->renderer, g->tex_heart, NULL, &dst);
            SDL_SetTextureColorMod(g->tex_heart, 255, 255, 255);
        }
    }
    /* arma equipada + energia do laser (só depois de obter o laser) */
    char buf[96];
    int tw, th;
    snprintf(buf, sizeof(buf), "%s", WEAPONS[g->weapon].name);
    if (g->font_small && TTF_SizeUTF8(g->font_small, buf, &tw, &th) == 0)
        draw_text(g, g->font_small, buf, 16, 40,
                  (SDL_Color){ 0, 229, 255, 255 }, false);
    if (g->weapons_owned & (1 << W_LASER)) {
        int ew = 110, ex = 16, ey = 58;
        SDL_Rect bg = { ex, ey, ew, 7 };
        SDL_SetRenderDrawColor(g->renderer, 40, 40, 40, 255);
        SDL_RenderFillRect(g->renderer, &bg);
        int fw = (int)(ew * g->laser_energy / g->laser_energy_max);
        if (fw > 0) {
            SDL_Rect fg = { ex, ey, fw, 7 };
            SDL_SetRenderDrawColor(g->renderer, 0, 229, 255, 255);
            SDL_RenderFillRect(g->renderer, &fg);
        }
        snprintf(buf, sizeof(buf), "LASER [Q/ZR]");
        if (g->font_small && TTF_SizeUTF8(g->font_small, buf, &tw, &th) == 0)
            draw_text(g, g->font_small, buf, ex + ew + 8, ey - 2,
                      (SDL_Color){ 0, 229, 255, 255 }, false);
    }
    if (g->player.has_hook) {
        snprintf(buf, sizeof(buf), "GANCHO [E/ZL]");
        if (g->font_small && TTF_SizeUTF8(g->font_small, buf, &tw, &th) == 0)
            draw_text(g, g->font_small, buf, 16, 76,
                      (SDL_Color){ 46, 230, 200, 255 }, false);
    }
    /* relogio do mundo (dia/noite) */
    {
        int hh = g->time_min / 60, mm = g->time_min % 60;
        bool is_day = (g->time_min >= 360 && g->time_min < 1080);
        snprintf(buf, sizeof(buf), "%02d:%02d %s", hh, mm,
                 is_day ? "DIA" : "NOITE");
        if (g->font_small && TTF_SizeUTF8(g->font_small, buf, &tw, &th) == 0)
            draw_text(g, g->font_small, buf, VIEW_W - 16 - tw, 88,
                      (SDL_Color){ 200, 200, 200, 255 }, false);
    }
    snprintf(buf, sizeof(buf), "Runas: %d / 3", g->rune_count);
    if (g->font_small && TTF_SizeUTF8(g->font_small, buf, &tw, &th) == 0)
        draw_text(g, g->font_small, buf, VIEW_W - 16 - tw, 16,
                  (SDL_Color){ 0, 229, 255, 255 }, false);
    snprintf(buf, sizeof(buf), "Memoria: %d / 1   Ferro: %d",
             g->memory_taken ? 1 : 0, g->scrap_count);
    if (g->font_small && TTF_SizeUTF8(g->font_small, buf, &tw, &th) == 0)
        draw_text(g, g->font_small, buf, VIEW_W - 16 - tw, 40,
                  (SDL_Color){ 200, 200, 200, 255 }, false);
    snprintf(buf, sizeof(buf), "%d:%02d", g->frames / 3600, (g->frames / 60) % 60);
    if (g->font_small && TTF_SizeUTF8(g->font_small, buf, &tw, &th) == 0)
        draw_text(g, g->font_small, buf, VIEW_W - 16 - tw, 64,
                  (SDL_Color){ 200, 200, 200, 255 }, false);

    /* barra de HP do chefe (por dificuldade, nao /6 fixo) */
    if (g->boss_active && !g->boss.dead) {
        int bw = 300, bx = VIEW_W / 2 - bw / 2, by = 16;
        draw_text(g, g->font_small, "GUARDIAO ENFERRUJADO",
                  VIEW_W / 2, by + 22, (SDL_Color){ 255, 120, 120, 255 }, true);
        SDL_Rect bg = { bx, by, bw, 10 };
        SDL_SetRenderDrawColor(g->renderer, 40, 40, 40, 255);
        SDL_RenderFillRect(g->renderer, &bg);
        int maxhp = g->boss_max_hp > 0 ? g->boss_max_hp : 6;
        SDL_Rect fg = { bx, by, bw * g->boss.hp / maxhp, 10 };
        SDL_SetRenderDrawColor(g->renderer, 255, 42, 42, 255);
        SDL_RenderFillRect(g->renderer, &fg);
    }

    /* mensagem de evento */
    if (g->msg_timer > 0) {
        int alpha = g->msg_timer < 60 ? g->msg_timer * 4 : 255;
        SDL_Color c = { 220, 230, 255, (Uint8)alpha };
        draw_text(g, g->font_med, g->message, VIEW_W / 2, 90, c, true);
    }

    /* banner do capítulo */
    if (g->intro_timer > 0) {
        int alpha = g->intro_timer < 60 ? g->intro_timer * 4 : 255;
        SDL_Color c = { 220, 230, 255, (Uint8)alpha };
        draw_text(g, g->font_med, "CAPÍTULO 1 — DESPERTAR NAS RUÍNAS",
                  VIEW_W / 2, 130, c, true);
        draw_text(g, g->font_small,
                  "Tu acordas sem memória. A espada ainda brilha.",
                  VIEW_W / 2, 170, c, true);
    }

    /* dica de tutorial (embaixo) */
    const char *hint = hint_for_x(g);
    if (hint && g->state == ST_PLAY)
        draw_text(g, g->font_small, hint, VIEW_W / 2, VIEW_H - 28,
                  (SDL_Color){ 180, 200, 220, 255 }, true);
}

/* ------------------------------------------------------------------ */
/* Telas de menu (v0.3)                                                */
/* ------------------------------------------------------------------ */
static void menu_item(Game *g, const char *text, int y, bool sel,
                      bool disabled)
{
    SDL_Color c = disabled ? (SDL_Color){ 90, 90, 100, 255 }
                : sel     ? (SDL_Color){ 0, 229, 255, 255 }
                          : (SDL_Color){ 200, 210, 225, 255 };
    if (sel && !disabled) {
        /* barra de runa ao lado do item selecionado */
        SDL_SetRenderDrawColor(g->renderer, 0, 229, 255, 255);
        SDL_Rect bar = { VIEW_W / 2 - 170, y + 4, 6, 18 };
        SDL_RenderFillRect(g->renderer, &bar);
    }
    draw_text(g, g->font_med, text, VIEW_W / 2, y, c, true);
}

static void render_menu(Game *g)
{
    render_background(g);
    /* logo aprovado (letras de pedra + espada de energia) */
    const SpriteFrame *logo = g->logo_ok
        ? sprites_find(&g->logo_set, "logo") : NULL;
    if (logo) {
        SDL_Rect dst = { 96, 8, 768, 240 };
        SDL_RenderCopy(g->renderer, logo->tex, NULL, &dst);
    } else {
        draw_text(g, g->font_big, "VOIDFALL", VIEW_W / 2, 40,
                  (SDL_Color){ 0, 229, 255, 255 }, true);
    }
    draw_text(g, g->font_med, "Capítulo 1 — Despertar nas Ruínas",
              VIEW_W / 2, 258, (SDL_Color){ 220, 230, 255, 255 }, true);
    /* protagonista em destaque (sprite real v1), a direita */
    const SpriteFrame *hero = sprites_find(&g->sprites, "player_idle_0");
    if (hero) {
        draw_frame(g->renderer, hero, 830, 460, 80, false);
    } else {
        SDL_Rect dst = { 800, 360, 60, 90 };
        SDL_RenderCopy(g->renderer, g->tex_player, NULL, &dst);
    }
    static const char *items[MENU_ITEMS] = {
        "NOVO JOGO", "CONTINUAR", "OPCOES", "CREDITOS",
        "APOIAR O DESENVOLVEDOR", "SAIR"
    };
    for (int i = 0; i < MENU_ITEMS; i++) {
        bool disabled = (i == 1 && !g->has_save);
        menu_item(g, items[i], 292 + i * 30, g->menu_sel == i, disabled);
    }
    draw_text(g, g->font_small, "v0.3 — setas / direcional + ENTER / A",
              VIEW_W / 2, VIEW_H - 20, (SDL_Color){ 150, 150, 170, 255 }, true);
}

static void render_difficulty(Game *g)
{
    render_background(g);
    draw_text(g, g->font_big, "DIFICULDADE", VIEW_W / 2, 50,
              (SDL_Color){ 0, 229, 255, 255 }, true);
    draw_text(g, g->font_med, "Escolha como quer jogar. Da para trocar",
              VIEW_W / 2, 120, (SDL_Color){ 200, 210, 225, 255 }, true);
    draw_text(g, g->font_med, "depois: cada slot tem a sua dificuldade.",
              VIEW_W / 2, 148, (SDL_Color){ 200, 210, 225, 255 }, true);
    static const char *names[3] = { "ANDARILHO", "SOBREVIVENTE", "PESADELO" };
    for (int i = 0; i < 3; i++) {
        int y = 210 + i * 70;
        bool sel = (g->diff_sel == i);
        SDL_Color c = sel ? (SDL_Color){ 0, 229, 255, 255 }
                          : (SDL_Color){ 200, 210, 225, 255 };
        if (sel) {
            SDL_SetRenderDrawColor(g->renderer, 0, 229, 255, 255);
            SDL_Rect bar = { 150, y + 4, 6, 18 };
            SDL_RenderFillRect(g->renderer, &bar);
        }
        draw_text(g, g->font_med, names[i], 170, y, c, false);
        draw_text(g, g->font_small, DIFF_DESCS[i], 170, y + 28,
                  (SDL_Color){ 150, 150, 170, 255 }, false);
        /* coracoes / HP do nivel */
        char hp[32];
        snprintf(hp, sizeof(hp), "%d coracoes",
                 DIFF_MAX_HP[i] / 2);
        draw_text(g, g->font_small, hp, VIEW_W - 170, y, c, true);
    }
    menu_item(g, "VOLTAR", 430, g->diff_sel == 3, false);
    draw_text(g, g->font_small, "A morte nunca tira coletaveis — so volta ao checkpoint",
              VIEW_W / 2, 490, (SDL_Color){ 150, 150, 170, 255 }, true);
}

static void render_slots(Game *g)
{
    render_background(g);
    draw_text(g, g->font_big,
              g->slots_mode == 0 ? "ESCOLHA O SLOT" : "CONTINUAR",
              VIEW_W / 2, 50, (SDL_Color){ 0, 229, 255, 255 }, true);
    for (int i = 0; i < 3; i++) {
        int y = 160 + i * 90;
        bool sel = (g->slots_sel == i);
        bool occ = g->slot_occupied[i];
        bool disabled = (g->slots_mode == 1 && !occ);
        SDL_Color c = disabled ? (SDL_Color){ 90, 90, 100, 255 }
                     : sel     ? (SDL_Color){ 0, 229, 255, 255 }
                               : (SDL_Color){ 200, 210, 225, 255 };
        if (sel && !disabled) {
            SDL_SetRenderDrawColor(g->renderer, 0, 229, 255, 255);
            SDL_Rect bar = { 150, y + 4, 6, 18 };
            SDL_RenderFillRect(g->renderer, &bar);
        }
        char title[64];
        snprintf(title, sizeof(title), "SLOT %d", i + 1);
        draw_text(g, g->font_med, title, 170, y, c, false);
        char info[160];
        if (occ) {
            int mm = g->slot_time[i] / 3600;
            int ss = (g->slot_time[i] / 60) % 60;
            snprintf(info, sizeof(info), "%s — %s — Runas %d/3 — %d:%02d",
                     DIFF_NAMES[g->slot_diff[i]], section_name(g->slot_x[i]),
                     g->slot_runes[i], mm, ss);
        } else {
            snprintf(info, sizeof(info), "VAZIO");
        }
        draw_text(g, g->font_small, info, 170, y + 30,
                  (SDL_Color){ 150, 150, 170, 255 }, false);
        if (g->slots_mode == 0 && occ && sel)
            draw_text(g, g->font_small, "(vai apagar este save)",
                      VIEW_W - 170, y, (SDL_Color){ 255, 120, 120, 255 }, true);
    }
    draw_text(g, g->font_small, "ENTER / A confirma — ESC / B volta",
              VIEW_W / 2, 490, (SDL_Color){ 150, 150, 170, 255 }, true);
}

/* Icone 20x20 de item no inventario (a partir de uma textura). */
static void draw_inv_icon(Game *g, SDL_Texture *tex, int x, int y)
{
    if (!tex) return;
    SDL_Rect dst = { x, y - 2, 20, 20 };
    SDL_RenderCopy(g->renderer, tex, NULL, &dst);
}

static void render_inventory(Game *g)
{
    render_world(g);
    render_hud(g);
    /* frames dos itens (sprites reais v1) p/ os icones das linhas */
    const SpriteFrame *it_potion = g->items_ok
        ? sprites_find(&g->items_set, "potion") : NULL;
    const SpriteFrame *it_armor = g->items_ok
        ? sprites_find(&g->items_set, "armor") : NULL;
    const SpriteFrame *it_sword = g->items_ok
        ? sprites_find(&g->items_set, "sword") : NULL;
    const SpriteFrame *it_rune = g->items_ok
        ? sprites_find(&g->items_set, "rune") : NULL;
    const SpriteFrame *it_scrap = g->items_ok
        ? sprites_find(&g->items_set, "scrap") : NULL;
    const SpriteFrame *it_gun = g->laser_ok
        ? sprites_find(&g->laser_set, "laser_gun") : NULL;
    SDL_SetRenderDrawBlendMode(g->renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(g->renderer, 0, 0, 0, 180);
    SDL_Rect dim = { 0, 0, VIEW_W, VIEW_H };
    SDL_RenderFillRect(g->renderer, &dim);
    /* painel */
    SDL_SetRenderDrawColor(g->renderer, 16, 20, 36, 255);
    SDL_Rect panel = { 130, 30, 700, 480 };
    SDL_RenderFillRect(g->renderer, &panel);
    SDL_SetRenderDrawColor(g->renderer, 0, 229, 255, 255);
    SDL_RenderDrawRect(g->renderer, &panel);
    draw_text(g, g->font_big, "INVENTARIO", VIEW_W / 2, 48,
              (SDL_Color){ 0, 229, 255, 255 }, true);
    int y = 120;
    int sel = 0;
    char buf[160];
    /* armas */
    draw_text(g, g->font_med, "— ARMAS —", 160, y, (SDL_Color){ 255, 215, 94, 255 }, false);
    y += 26;
    for (int w = 0; w < MAX_WEAPONS; w++) {
        if (!WEAPONS[w].name || !(g->weapons_owned & (1 << w))) continue;
        bool is_sel = (g->inv_sel == sel);
        SDL_Color c = is_sel ? (SDL_Color){ 0, 229, 255, 255 }
                             : (SDL_Color){ 200, 210, 225, 255 };
        snprintf(buf, sizeof(buf), "%s%s  (dano %d)%s",
                 WEAPONS[w].name, WEAPONS[w].ranged ? " [laser]" : "",
                 WEAPONS[w].dmg, (g->weapon == w) ? "  [EQUIPADA]" : "");
        if (WEAPONS[w].ranged)
            draw_inv_icon(g, it_gun ? it_gun->tex : NULL, 156, y);
        else
            draw_inv_icon(g, it_sword ? it_sword->tex : NULL, 156, y);
        draw_text(g, g->font_small, buf, 190, y, c, false);
        if (is_sel) {
            SDL_SetRenderDrawColor(g->renderer, 0, 229, 255, 255);
            SDL_Rect bar = { 140, y + 2, 5, 14 };
            SDL_RenderFillRect(g->renderer, &bar);
        }
        y += 22; sel++;
    }
    /* armaduras */
    draw_text(g, g->font_med, "— ARMADURAS —", 160, y, (SDL_Color){ 255, 215, 94, 255 }, false);
    y += 26;
    for (int a = 0; a < MAX_ARMORS; a++) {
        if (!ARMORS[a].name || !(g->armors_owned & (1 << a))) continue;
        bool is_sel = (g->inv_sel == sel);
        SDL_Color c = is_sel ? (SDL_Color){ 0, 229, 255, 255 }
                             : (SDL_Color){ 200, 210, 225, 255 };
        if (ARMORS[a].value > 0)
            snprintf(buf, sizeof(buf), "%s  (defesa %d — venda %d)%s",
                     ARMORS[a].name, ARMORS[a].def, ARMORS[a].value,
                     (g->armor == a) ? "  [EQUIPADA]" : "");
        else
            snprintf(buf, sizeof(buf), "%s%s",
                     ARMORS[a].name, (g->armor == a) ? "  [EQUIPADA]" : "");
        if (a != A_NONE)
            draw_inv_icon(g, it_armor ? it_armor->tex : NULL, 156, y);
        draw_text(g, g->font_small, buf, 190, y, c, false);
        if (is_sel) {
            SDL_SetRenderDrawColor(g->renderer, 0, 229, 255, 255);
            SDL_Rect bar = { 140, y + 2, 5, 14 };
            SDL_RenderFillRect(g->renderer, &bar);
        }
        y += 22; sel++;
    }
    /* itens (5 linhas, so a pocao tem acao) */
    bool is_sel = (g->inv_sel == sel);
    snprintf(buf, sizeof(buf), "Pocao de Cura  x%d  (cura 2 coracoes — F / Y usa)",
             g->potions);
    draw_inv_icon(g, it_potion ? it_potion->tex : NULL, 156, y);
    draw_text(g, g->font_small, buf, 190, y,
              is_sel ? (SDL_Color){ 0, 229, 255, 255 }
                     : (SDL_Color){ 200, 210, 225, 255 }, false);
    if (is_sel) {
        SDL_SetRenderDrawColor(g->renderer, 0, 229, 255, 255);
        SDL_Rect bar = { 140, y + 2, 5, 14 };
        SDL_RenderFillRect(g->renderer, &bar);
    }
    y += 22; sel++;
    is_sel = (g->inv_sel == sel);
    snprintf(buf, sizeof(buf), "Fragmento de Runa  %d / 3", g->rune_count);
    draw_inv_icon(g, it_rune ? it_rune->tex : NULL, 156, y);
    draw_text(g, g->font_small, buf, 190, y,
              is_sel ? (SDL_Color){ 0, 229, 255, 255 }
                     : (SDL_Color){ 200, 210, 225, 255 }, false);
    y += 22; sel++;
    is_sel = (g->inv_sel == sel);
    snprintf(buf, sizeof(buf), "Nucleo de Memoria  %d / 1  (historia — nao vendavel)",
             g->memory_taken ? 1 : 0);
    draw_inv_icon(g, g->tex_memory, 156, y);
    draw_text(g, g->font_small, buf, 190, y,
              is_sel ? (SDL_Color){ 0, 229, 255, 255 }
                     : (SDL_Color){ 200, 210, 225, 255 }, false);
    y += 22; sel++;
    is_sel = (g->inv_sel == sel);
    snprintf(buf, sizeof(buf), "Reliquia Antiga  x%d  (colecao — nao vendavel)",
             g->relic_count);
    draw_text(g, g->font_small, buf, 190, y,
              is_sel ? (SDL_Color){ 0, 229, 255, 255 }
                     : (SDL_Color){ 200, 210, 225, 255 }, false);
    y += 22; sel++;
    is_sel = (g->inv_sel == sel);
    snprintf(buf, sizeof(buf),
             "Ferro-velho  x%d  (5 moedas cada)  +  Ferro Raro x%d (15)",
             g->scrap_count, g->rare_scrap);
    draw_inv_icon(g, it_scrap ? it_scrap->tex : NULL, 156, y);
    draw_text(g, g->font_small, buf, 190, y,
              is_sel ? (SDL_Color){ 0, 229, 255, 255 }
                     : (SDL_Color){ 200, 210, 225, 255 }, false);
    draw_text(g, g->font_small,
              "ENTER / A equipa ou usa — ESC / B fecha (o jogo pausa aqui)",
              VIEW_W / 2, 490, (SDL_Color){ 150, 150, 170, 255 }, true);
}

/* Desenha texto quebrado em linhas de no maximo max_w px (por palavra).
 * Retorna o numero de linhas desenhadas. */
static int draw_wrapped(Game *g, TTF_Font *font, const char *text,
                        int x, int y, int max_w, SDL_Color c, int max_lines)
{
    int lines = 0;
    int lh = TTF_FontLineSkip(font);
    if (lh <= 0) lh = 20;
    char line[512] = "";
    const char *p = text;
    while (*p && lines < max_lines) {
        while (*p == ' ') p++;
        if (!*p) break;
        const char *w0 = p;
        while (*p && *p != ' ') p++;
        int wlen = (int)(p - w0);
        if (wlen > 100) wlen = 100;
        char trial[512];
        if (line[0]) snprintf(trial, sizeof(trial), "%s %.*s", line, wlen, w0);
        else snprintf(trial, sizeof(trial), "%.*s", wlen, w0);
        int tw, th;
        if (TTF_SizeUTF8(font, trial, &tw, &th) == 0 && tw <= max_w) {
            snprintf(line, sizeof(line), "%s", trial);
        } else {
            if (line[0]) {
                draw_text(g, font, line, x, y + lines * lh, c, false);
                lines++;
                if (lines >= max_lines) break;
            }
            snprintf(line, sizeof(line), "%.*s", wlen, w0);
        }
    }
    if (line[0] && lines < max_lines) {
        draw_text(g, font, line, x, y + lines * lh, c, false);
        lines++;
    }
    return lines;
}

static void render_dialog(Game *g)
{
    render_world(g);
    render_hud(g);
    NPC *npc = &g->npcs[g->dialog_npc];
    /* caixa de dialogo */
    SDL_SetRenderDrawBlendMode(g->renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(g->renderer, 0, 0, 0, 190);
    SDL_Rect dim = { 0, 0, VIEW_W, VIEW_H };
    SDL_RenderFillRect(g->renderer, &dim);
    SDL_SetRenderDrawColor(g->renderer, 16, 20, 36, 255);
    SDL_Rect box = { 80, 340, 800, 160 };
    SDL_RenderFillRect(g->renderer, &box);
    SDL_SetRenderDrawColor(g->renderer, 0, 229, 255, 255);
    SDL_RenderDrawRect(g->renderer, &box);
    draw_text(g, g->font_med, npc->name, 110, 356,
              (SDL_Color){ 255, 215, 94, 255 }, false);
    const char **lines = NULL;
    int n = dialog_lines(g, &lines);
    (void)n;
    if (npc->kind == 1 && g->dialog_shop == 1) {
        /* icone da pocao (sprite real v1) no canto da caixa */
        if (g->items_ok) {
            const SpriteFrame *pot = sprites_find(&g->items_set, "potion");
            if (pot) {
                SDL_Rect dst = { 800, 356, 52, 52 };
                SDL_RenderCopy(g->renderer, pot->tex, NULL, &dst);
            }
        }
        draw_text(g, g->font_med, "Comprar 1 Pocao de Cura por 3 ferro-velho?",
                  110, 400, (SDL_Color){ 220, 230, 255, 255 }, false);
        char buf[96];
        snprintf(buf, sizeof(buf), "Voce tem %d ferro-velho e %d pocoes (max. 5).",
                 g->scrap_count, g->potions);
        draw_text(g, g->font_small, buf, 110, 436,
                  (SDL_Color){ 150, 150, 170, 255 }, false);
        draw_text(g, g->font_small, "ENTER / A compra — ESC / B sai",
                  110, 468, (SDL_Color){ 150, 150, 170, 255 }, false);
    } else if (npc->kind == 1 && g->dialog_shop == 2) {
        draw_text(g, g->font_med, "Vess: 'Fechado! Aqui esta a sua pocao.'",
                  110, 400, (SDL_Color){ 220, 230, 255, 255 }, false);
        draw_text(g, g->font_small, "ENTER / A continua",
                  110, 468, (SDL_Color){ 150, 150, 170, 255 }, false);
    } else if (npc->kind == 1 && g->dialog_shop == 3) {
        draw_text(g, g->font_med, "Vess: 'Sua mochila ja ta cheia de pocoes!'",
                  110, 400, (SDL_Color){ 220, 230, 255, 255 }, false);
        draw_text(g, g->font_small, "ENTER / A continua",
                  110, 468, (SDL_Color){ 150, 150, 170, 255 }, false);
    } else if (npc->kind == 1 && g->dialog_shop == 4) {
        draw_text(g, g->font_med, "Vess: 'Ferro-velho insuficiente. Cata mais por ai.'",
                  110, 400, (SDL_Color){ 220, 230, 255, 255 }, false);
        draw_text(g, g->font_small, "ENTER / A continua",
                  110, 468, (SDL_Color){ 150, 150, 170, 255 }, false);
    } else {
        /* fala quebrada em ate 3 linhas dentro da caixa (680px) */
        draw_wrapped(g, g->font_med, lines[g->dialog_line], 110, 400, 680,
                     (SDL_Color){ 220, 230, 255, 255 }, 3);
        draw_text(g, g->font_small, "ENTER / A continua — ESC / B sai",
                  110, 468, (SDL_Color){ 150, 150, 170, 255 }, false);
    }
}

static void render_options(Game *g)
{
    render_background(g);
    draw_text(g, g->font_big, "OPCOES", VIEW_W / 2, 50,
              (SDL_Color){ 0, 229, 255, 255 }, true);
    Settings *s = &g->settings;
    char buf[96];
    static const char *labels[OPT_ITEMS] = {
        "MUSICA", "EFEITOS (SFX)", "BRILHO", "GRAFICOS", "ILUMINACAO", "VOLTAR"
    };
    for (int i = 0; i < OPT_ITEMS; i++) {
        int y = 140 + i * 52;
        bool sel = (g->opt_sel == i);
        SDL_Color c = sel ? (SDL_Color){ 0, 229, 255, 255 }
                          : (SDL_Color){ 200, 210, 225, 255 };
        if (sel) {
            SDL_SetRenderDrawColor(g->renderer, 0, 229, 255, 255);
            SDL_Rect bar = { 150, y + 4, 6, 18 };
            SDL_RenderFillRect(g->renderer, &bar);
        }
        draw_text(g, g->font_med, labels[i], 170, y, c, false);
        switch (i) {
            case 0:
                snprintf(buf, sizeof(buf), "< %d >", s->music_vol);
                break;
            case 1:
                snprintf(buf, sizeof(buf), "< %d >", s->sfx_vol);
                break;
            case 2:
                snprintf(buf, sizeof(buf), "< %d%% >", s->brightness);
                break;
            case 3:
                snprintf(buf, sizeof(buf), "< %s >",
                         s->quality == 0 ? "Alta" : "Baixa");
                break;
            case 4:
                snprintf(buf, sizeof(buf), "< %s >",
                         s->lighting ? "Ligada" : "Desligada");
                break;
            default:
                buf[0] = '\0';
                break;
        }
        if (buf[0])
            draw_text(g, g->font_med, buf, VIEW_W - 170, y, c, true);
    }
    draw_text(g, g->font_small,
              "Esquerda/direita ajusta — as mudancas valem na hora",
              VIEW_W / 2, 470, (SDL_Color){ 150, 150, 170, 255 }, true);
    draw_text(g, g->font_small, "ENTER / A confirma — ESC / B volta",
              VIEW_W / 2, 500, (SDL_Color){ 150, 150, 170, 255 }, true);
}

static void render_credits(Game *g)
{
    render_background(g);
    draw_text(g, g->font_big, "CREDITOS", VIEW_W / 2, 60,
              (SDL_Color){ 0, 229, 255, 255 }, true);
    draw_text(g, g->font_med, "VOIDFALL — Capitulo 1: Despertar nas Ruinas",
              VIEW_W / 2, 160, (SDL_Color){ 220, 230, 255, 255 }, true);
    draw_text(g, g->font_med, "Direcao, game design e arte: Lucas Bohrer",
              VIEW_W / 2, 220, (SDL_Color){ 200, 210, 225, 255 }, true);
    draw_text(g, g->font_med, "Codigo e trilha sonora original: Muse (Theo)",
              VIEW_W / 2, 260, (SDL_Color){ 200, 210, 225, 255 }, true);
    draw_text(g, g->font_med, "Engine: C + SDL2 — PC (Steam) e Nintendo Switch",
              VIEW_W / 2, 300, (SDL_Color){ 200, 210, 225, 255 }, true);
    draw_text(g, g->font_med, "Sprites e audio: arte original, aprovada pelo Lucas",
              VIEW_W / 2, 340, (SDL_Color){ 200, 210, 225, 255 }, true);
    draw_text(g, g->font_med, "Obrigado por jogar!",
              VIEW_W / 2, 400, (SDL_Color){ 0, 229, 255, 255 }, true);
    draw_text(g, g->font_small, "ENTER / A para voltar",
              VIEW_W / 2, 480, (SDL_Color){ 150, 150, 170, 255 }, true);
}

static void render_support(Game *g)
{
    render_background(g);
    draw_text(g, g->font_big, "APOIAR", VIEW_W / 2, 60,
              (SDL_Color){ 0, 229, 255, 255 }, true);
    draw_text(g, g->font_med, "O DESENVOLVEDOR", VIEW_W / 2, 130,
              (SDL_Color){ 0, 229, 255, 255 }, true);
    draw_text(g, g->font_med, "VOIDFALL e um jogo independente, feito por",
              VIEW_W / 2, 170, (SDL_Color){ 220, 230, 255, 255 }, true);
    draw_text(g, g->font_med, "Lucas Bohrer — estudante, maker e jogador.",
              VIEW_W / 2, 205, (SDL_Color){ 220, 230, 255, 255 }, true);
    draw_text(g, g->font_med, "Apoie compartilhando o jogo, mandando feedback",
              VIEW_W / 2, 270, (SDL_Color){ 200, 210, 225, 255 }, true);
    draw_text(g, g->font_med, "e acompanhando os proximos capitulos.",
              VIEW_W / 2, 305, (SDL_Color){ 200, 210, 225, 255 }, true);
    draw_text(g, g->font_med, "Cada capitulo novo nasce do apoio de quem joga.",
              VIEW_W / 2, 370, (SDL_Color){ 0, 229, 255, 255 }, true);
    draw_text(g, g->font_small, "ENTER / A para voltar",
              VIEW_W / 2, 480, (SDL_Color){ 150, 150, 170, 255 }, true);
}

static const char *INTRO_PAGES[3][4] = {
    { "VEYRA — HA 100 ANOS",
      "O Colapso apagou a rede que ligava as cidades.",
      "As maquinas enlouqueceram.",
      "As runas antigas despertaram." },
    { "O DESPERTAR",
      "Tu acordas nas Ruinas de Aeth sem lembrar",
      "como chegou aqui. O braco cibernetico zumbe.",
      "A espada enferrujada ainda brilha." },
    { "OS QUATRO NUCLEOS",
      "Quatro Nucleos sustentam o que resta do mundo.",
      "Reative-os. Descubra quem causou o Colapso —",
      "e o que o teu braco tem a ver com isso." },
};

static void render_intro(Game *g)
{
    render_background(g);
    int p = g->intro_page;
    draw_text(g, g->font_big, INTRO_PAGES[p][0], VIEW_W / 2, 110,
              (SDL_Color){ 0, 229, 255, 255 }, true);
    for (int i = 1; i < 4; i++)
        draw_text(g, g->font_med, INTRO_PAGES[p][i], VIEW_W / 2,
                  210 + (i - 1) * 44, (SDL_Color){ 220, 230, 255, 255 }, true);
    draw_text(g, g->font_small,
              p < 2 ? "ENTER / A para continuar" : "ENTER / A para comecar",
              VIEW_W / 2, 460, (SDL_Color){ 150, 150, 170, 255 }, true);
    char pg[16];
    snprintf(pg, sizeof(pg), "%d / 3", p + 1);
    draw_text(g, g->font_small, pg, VIEW_W / 2, 495,
              (SDL_Color){ 150, 150, 170, 255 }, true);
}

static void render_lore(Game *g)
{
    render_world(g);
    SDL_SetRenderDrawBlendMode(g->renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(g->renderer, 0, 0, 0, 190);
    SDL_Rect dim = { 0, 0, VIEW_W, VIEW_H };
    SDL_RenderFillRect(g->renderer, &dim);
    draw_text(g, g->font_big, "NUCLEO DE MEMORIA", VIEW_W / 2, 90,
              (SDL_Color){ 255, 215, 94, 255 }, true);
    draw_text(g, g->font_med, "MEMORIA 001 — O COMECO DO COLAPSO",
              VIEW_W / 2, 180, (SDL_Color){ 220, 230, 255, 255 }, true);
    draw_text(g, g->font_med, "\"O Colapso comecou com um sinal.",
              VIEW_W / 2, 240, (SDL_Color){ 200, 210, 225, 255 }, true);
    draw_text(g, g->font_med, "Nao um ataque: um chamado.",
              VIEW_W / 2, 275, (SDL_Color){ 200, 210, 225, 255 }, true);
    draw_text(g, g->font_med, "A rede respondeu... e nunca mais calou.\"",
              VIEW_W / 2, 310, (SDL_Color){ 200, 210, 225, 255 }, true);
    draw_text(g, g->font_small, "ENTER / A para continuar",
              VIEW_W / 2, 450, (SDL_Color){ 150, 150, 170, 255 }, true);
}

static void render_dead(Game *g)
{
    render_world(g);
    SDL_SetRenderDrawBlendMode(g->renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(g->renderer, 0, 0, 0, 160);
    SDL_Rect dim = { 0, 0, VIEW_W, VIEW_H };
    SDL_RenderFillRect(g->renderer, &dim);
    draw_text(g, g->font_big, "VOCÊ CAIU", VIEW_W / 2, 180,
              (SDL_Color){ 255, 60, 60, 255 }, true);
    draw_text(g, g->font_med, "As ruínas não perdoam.",
              VIEW_W / 2, 280, (SDL_Color){ 220, 220, 220, 255 }, true);
    draw_text(g, g->font_small, "Pressione ENTER / START para voltar ao checkpoint",
              VIEW_W / 2, 340, (SDL_Color){ 200, 200, 200, 255 }, true);
}

static void render_win(Game *g)
{
    render_background(g);
    draw_text(g, g->font_big, "NÚCLEO ALCANÇADO", VIEW_W / 2, 120,
              (SDL_Color){ 0, 229, 255, 255 }, true);
    char buf[128];
    snprintf(buf, sizeof(buf), "Tempo: %d:%02d    Runas: %d / 3",
             g->frames / 3600, (g->frames / 60) % 60, g->rune_count);
    draw_text(g, g->font_med, buf, VIEW_W / 2, 230,
              (SDL_Color){ 220, 230, 255, 255 }, true);
    snprintf(buf, sizeof(buf), "Memoria: %d / 1    Ferro-velho: %d    Guardiao: derrotado",
             g->memory_taken ? 1 : 0, g->scrap_count);
    draw_text(g, g->font_med, buf, VIEW_W / 2, 270,
              (SDL_Color){ 220, 230, 255, 255 }, true);
    draw_text(g, g->font_small, "Fim do capítulo 1 (v0.3). O Gancho de Plasma é teu.",
              VIEW_W / 2, 320, (SDL_Color){ 200, 200, 200, 255 }, true);
    draw_text(g, g->font_small, "Pressione ENTER / START para voltar ao menu",
              VIEW_W / 2, 360, (SDL_Color){ 200, 200, 200, 255 }, true);
}

static void render(Game *g)
{
    switch (g->state) {
        case ST_MENU:    render_menu(g); break;
        case ST_OPTIONS: render_options(g); break;
        case ST_CREDITS: render_credits(g); break;
        case ST_SUPPORT: render_support(g); break;
        case ST_INTRO:   render_intro(g); break;
        case ST_LORE:    render_lore(g); break;
        case ST_DIFFICULTY: render_difficulty(g); break;
        case ST_SLOTS:   render_slots(g); break;
        case ST_INVENTORY: render_inventory(g); break;
        case ST_DIALOG:  render_dialog(g); break;
        case ST_PLAY:
            render_background(g);
            render_world(g);
            render_hud(g);
            break;
        case ST_DEAD:  render_dead(g); break;
        case ST_WIN:   render_win(g); break;
    }
    /* noite (18:00-06:00): veu azul escuro sobre o mundo em jogo */
    if ((g->state == ST_PLAY || g->state == ST_INVENTORY ||
         g->state == ST_DIALOG) &&
        (g->time_min < 360 || g->time_min >= 1080)) {
        SDL_SetRenderDrawBlendMode(g->renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(g->renderer, 10, 16, 48, 60);
        SDL_Rect full = { 0, 0, VIEW_W, VIEW_H };
        SDL_RenderFillRect(g->renderer, &full);
    }
    /* iluminacao: vinheta escura nas bordas (só na qualidade alta) */
    if (g->settings.lighting && g->settings.quality == 0 && g->tex_vignette)
        SDL_RenderCopy(g->renderer, g->tex_vignette, NULL, NULL);
    /* brilho: véu preto (<100%) ou branco (>100%) por cima de tudo */
    if (g->settings.brightness != 100) {
        SDL_SetRenderDrawBlendMode(g->renderer, SDL_BLENDMODE_BLEND);
        if (g->settings.brightness < 100) {
            int a = (100 - g->settings.brightness) * 255 / 100;
            SDL_SetRenderDrawColor(g->renderer, 0, 0, 0, (Uint8)a);
        } else {
            int a = (g->settings.brightness - 100) * 255 / 100;
            if (a > 110) a = 110;
            SDL_SetRenderDrawColor(g->renderer, 255, 255, 255, (Uint8)a);
        }
        SDL_Rect full = { 0, 0, VIEW_W, VIEW_H };
        SDL_RenderFillRect(g->renderer, &full);
    }
    SDL_RenderPresent(g->renderer);
}

/* ------------------------------------------------------------------ */
/* Setup / teardown                                                    */
/* ------------------------------------------------------------------ */
static TTF_Font *load_font(const char *path, int size)
{
    TTF_Font *f = TTF_OpenFont(path, size);
    if (!f) fprintf(stderr, "[aviso] fonte não encontrada: %s (%s)\n",
                    path, TTF_GetError());
    return f;
}

/* Vinheta de iluminacao: escurece as bordas da tela (pre-renderizada). */
static SDL_Texture *make_vignette(SDL_Renderer *r)
{
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, VIEW_W, VIEW_H, 32,
                                                    SDL_PIXELFORMAT_RGBA32);
    if (!s) return NULL;
    Uint32 *px = (Uint32 *)s->pixels;
    float cx = VIEW_W / 2.0f, cy = VIEW_H / 2.0f;
    for (int y = 0; y < VIEW_H; y++) {
        for (int x = 0; x < VIEW_W; x++) {
            float dx = (x - cx) / cx, dy = (y - cy) / cy;
            float d = sqrtf(dx * dx + dy * dy);
            float a = 0;
            if (d > 0.55f) a = (d - 0.55f) / 0.85f * 120.0f;
            if (a > 120) a = 120;
            px[y * VIEW_W + x] = SDL_MapRGBA(s->format, 0, 0, 0, (Uint8)a);
        }
    }
    SDL_Texture *t = SDL_CreateTextureFromSurface(r, s);
    SDL_FreeSurface(s);
    if (t) SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    return t;
}

static bool game_init(Game *g)
{
#ifdef __SWITCH__
    romfsInit();
#endif
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_AUDIO) != 0) {
        fprintf(stderr, "SDL_Init falhou: %s\n", SDL_GetError());
        return false;
    }
    audio_init();   /* falha sem travar o jogo: segue sem som */
    if (TTF_Init() != 0)
        fprintf(stderr, "[aviso] TTF_Init falhou: %s\n", TTF_GetError());

    Uint32 win_flags = SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE;
#ifdef __SWITCH__
    win_flags = SDL_WINDOW_FULLSCREEN;
#endif
    g->window = SDL_CreateWindow("VOIDFALL", SDL_WINDOWPOS_CENTERED,
                                 SDL_WINDOWPOS_CENTERED, 1280, 720, win_flags);
    if (!g->window) {
        fprintf(stderr, "SDL_CreateWindow falhou: %s\n", SDL_GetError());
        return false;
    }
    g->renderer = SDL_CreateRenderer(g->window, -1,
                                     SDL_RENDERER_ACCELERATED |
                                     SDL_RENDERER_PRESENTVSYNC);
    if (!g->renderer) {
        g->renderer = SDL_CreateRenderer(g->window, -1, SDL_RENDERER_SOFTWARE);
    }
    if (!g->renderer) {
        fprintf(stderr, "SDL_CreateRenderer falhou: %s\n", SDL_GetError());
        return false;
    }
    SDL_RenderSetLogicalSize(g->renderer, VIEW_W, VIEW_H);

    /* fonte: romfs no Switch, assets/ no PC (fallback p/ fonte do sistema) */
    const char *font_path =
#ifdef __SWITCH__
        "romfs:/font.ttf";
#else
        "assets/font.ttf";
#endif
    /* Press Start 2P e larga (1em por caractere): tamanhos menores
     * que o normal — 48/16/12 */
    g->font_big = load_font(font_path, 48);
    g->font_med = load_font(font_path, 16);
    g->font_small = load_font(font_path, 12);
#ifndef __SWITCH__
    if (!g->font_big) {
        font_path = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf";
        g->font_big = load_font(font_path, 48);
        g->font_med = load_font(font_path, 16);
        g->font_small = load_font(font_path, 12);
    }
#endif

    g->tex_player = texture_from_map(g->renderer, SPR_PLAYER,
                                     SPR_PLAYER_W, SPR_PLAYER_H);
    g->tex_robot = texture_from_map(g->renderer, SPR_ROBOT,
                                    SPR_ROBOT_W, SPR_ROBOT_H);
    g->tex_rune = texture_from_map(g->renderer, SPR_RUNE2,
                                   SPR_RUNE_W, SPR_RUNE_H);
    g->tex_heart = texture_from_map(g->renderer, SPR_HEART,
                                    SPR_HEART_W, SPR_HEART_H);
    g->tex_hook = texture_from_map(g->renderer, SPR_HOOK,
                                   SPR_HOOK_W, SPR_HOOK_H);
    g->tex_memory = texture_from_map(g->renderer, SPR_MEMORY,
                                     SPR_MEMORY_W, SPR_MEMORY_H);
    g->tex_slash = make_slash_texture(g->renderer);
    if (!g->tex_player || !g->tex_robot || !g->tex_rune || !g->tex_heart ||
        !g->tex_hook || !g->tex_memory) {
        fprintf(stderr, "falha ao criar texturas dos sprites\n");
        return false;
    }
    g->tex_vignette = make_vignette(g->renderer);

    /* sprites reais v1 (APROVADAS pelo Lucas) — fallback: placeholders */
    const char *spr_dir =
#ifdef __SWITCH__
        "romfs:/sprites";
#else
        "assets/sprites";
#endif
    g->sprites = sprites_load(g->renderer, spr_dir);
    g->sprites_ok = g->sprites.count > 0;
    if (g->sprites_ok)
        printf("[jogo] sprites reais ativas (%d frames)\n", g->sprites.count);
    else
        printf("[jogo] sprites reais ausentes — usando placeholders\n");

    /* audio autoral (trilha + SFX pendentes de aprovacao do Lucas) */
    const char *aud_dir =
#ifdef __SWITCH__
        "romfs:/audio";
#else
        "audio";
#endif
    char ap[512];
#define LOAD_WAV(field, file) \
    do { snprintf(ap, sizeof(ap), "%s/%s", aud_dir, file); \
         wav_load(ap, &g->field); } while (0)
    LOAD_WAV(wav_music, "music_aeth.wav");
    LOAD_WAV(wav_sword, "sfx_sword.wav");
    LOAD_WAV(wav_jump, "sfx_jump.wav");
    LOAD_WAV(wav_hurt, "sfx_hurt.wav");
    LOAD_WAV(wav_pickup, "sfx_pickup.wav");
    LOAD_WAV(wav_die, "sfx_die.wav");
    LOAD_WAV(wav_grapple, "sfx_grapple.wav");
    LOAD_WAV(wav_boss_hit, "sfx_boss_hit.wav");
    LOAD_WAV(wav_boss_die, "sfx_boss_die.wav");
    LOAD_WAV(wav_click, "sfx_click.wav");
    LOAD_WAV(wav_door, "sfx_door.wav");
    LOAD_WAV(wav_laser, "sfx_laser.wav");
#undef LOAD_WAV

    /* cenario real (tileset + fundo em parallax, APROVADOS) */
    const char *scn_dir =
#ifdef __SWITCH__
        "romfs:/scenery";
#else
        "assets/scenery";
#endif
    g->scenery = sprites_load(g->renderer, scn_dir);
    g->scenery_ok = g->scenery.count > 0;
    printf("[jogo] cenario: %s (%d frames)\n",
           g->scenery_ok ? "ativo" : "ausente — procedural",
           g->scenery.count);
    /* arma laser (APROVADA) */
    const char *las_dir =
#ifdef __SWITCH__
        "romfs:/laser";
#else
        "assets/laser";
#endif
    g->laser_set = sprites_load(g->renderer, las_dir);
    g->laser_ok = g->laser_set.count > 0;
    printf("[jogo] laser: %s (%d frames)\n",
           g->laser_ok ? "ativo" : "ausente — placeholder",
           g->laser_set.count);
    /* logo aprovado (tela inicial) */
    const char *logo_dir =
#ifdef __SWITCH__
        "romfs:/logo";
#else
        "assets/logo";
#endif
    g->logo_set = sprites_load(g->renderer, logo_dir);
    g->logo_ok = g->logo_set.count > 0;
    printf("[jogo] logo: %s\n", g->logo_ok ? "ativo" : "ausente — texto");
    /* itens v1 (APROVADOS pelo Lucas 07/12) */
    const char *items_dir =
#ifdef __SWITCH__
        "romfs:/items";
#else
        "assets/items";
#endif
    g->items_set = sprites_load(g->renderer, items_dir);
    g->items_ok = g->items_set.count > 0;
    printf("[jogo] itens: %s (%d frames)\n",
           g->items_ok ? "ativos" : "ausentes — procedural",
           g->items_set.count);

    /* configuracoes + slots (padroes, depois os arquivos se existirem) */
    g->settings.music_vol = 7;
    g->settings.sfx_vol = 8;
    g->settings.brightness = 100;
    g->settings.quality = 0;
    g->settings.lighting = 1;
    load_settings(g);
    scan_slots(g);
    g->has_save = g->slot_occupied[0] || g->slot_occupied[1] ||
                  g->slot_occupied[2];
    settings_apply_audio(g);
    if (g->wav_music.pcm) audio_play_music(&g->wav_music);

    if (SDL_NumJoysticks() > 0 && SDL_IsGameController(0)) {
        g->pad = SDL_GameControllerOpen(0);
        if (g->pad)
            printf("[input] controle detectado: %s\n",
                   SDL_GameControllerName(g->pad));
    }

    g->state = ST_MENU;
    g->menu_sel = 0;
    /* dificuldade padrao ate o jogador escolher no NOVO JOGO */
    g->difficulty = DIFF_NORMAL;
    apply_difficulty(g);
    g->slot = 0;   /* nenhum slot ativo ate comecar/continuar */
    g->weapons_owned = (1 << W_SWORD);
    g->armors_owned = (1 << A_NONE);
    g->weapon = W_SWORD;
    g->armor = A_NONE;
    g->potions = 0;
    g->relic_count = 0;
    g->rare_scrap = 0;
    g->laser_energy_max = LASER_MAX_ENERGY;
    g->laser_energy = (float)LASER_MAX_ENERGY;
    g->time_min = 540;
    g->playtime = 0;
    level_build(g);
    /* sem autosave aqui: o save nasce quando o jogador comeca um jogo */
    return true;
}

static void game_quit(Game *g)
{
    save_game(g);
    save_settings(g);
    audio_stop_music();
    audio_quit();
    sprites_free(&g->sprites);
    sprites_free(&g->scenery);
    sprites_free(&g->laser_set);
    sprites_free(&g->logo_set);
    sprites_free(&g->items_set);
    wav_free(&g->wav_music);
    wav_free(&g->wav_sword);
    wav_free(&g->wav_jump);
    wav_free(&g->wav_hurt);
    wav_free(&g->wav_pickup);
    wav_free(&g->wav_die);
    wav_free(&g->wav_grapple);
    wav_free(&g->wav_boss_hit);
    wav_free(&g->wav_boss_die);
    wav_free(&g->wav_click);
    wav_free(&g->wav_door);
    wav_free(&g->wav_laser);
    if (g->pad) SDL_GameControllerClose(g->pad);
    if (g->tex_player) SDL_DestroyTexture(g->tex_player);
    if (g->tex_robot) SDL_DestroyTexture(g->tex_robot);
    if (g->tex_rune) SDL_DestroyTexture(g->tex_rune);
    if (g->tex_heart) SDL_DestroyTexture(g->tex_heart);
    if (g->tex_hook) SDL_DestroyTexture(g->tex_hook);
    if (g->tex_memory) SDL_DestroyTexture(g->tex_memory);
    if (g->tex_slash) SDL_DestroyTexture(g->tex_slash);
    if (g->tex_vignette) SDL_DestroyTexture(g->tex_vignette);
    if (g->font_big) TTF_CloseFont(g->font_big);
    if (g->font_med) TTF_CloseFont(g->font_med);
    if (g->font_small) TTF_CloseFont(g->font_small);
    if (g->renderer) SDL_DestroyRenderer(g->renderer);
    if (g->window) SDL_DestroyWindow(g->window);
    TTF_Quit();
    SDL_Quit();
#ifdef __SWITCH__
    romfsExit();
#endif
}

static void save_screenshot(Game *g, const char *file)
{
    /* O renderer escreve a saída inteira (tamanho da janela); alocar a
     * surface no tamanho lógico (960x540) estourava o buffer e corrompia
     * o heap — crash na saída. Perguntar o tamanho real ao renderer. */
    int ow, oh;
    SDL_GetRendererOutputSize(g->renderer, &ow, &oh);
    SDL_Surface *shot = SDL_CreateRGBSurfaceWithFormat(0, ow, oh, 32,
                                                       SDL_PIXELFORMAT_RGBA32);
    if (!shot) { fprintf(stderr, "[shot] falha ao criar surface\n"); return; }
    if (SDL_RenderReadPixels(g->renderer, NULL, SDL_PIXELFORMAT_RGBA32,
                             shot->pixels, shot->pitch) != 0) {
        fprintf(stderr, "[shot] RenderReadPixels falhou: %s\n", SDL_GetError());
        SDL_FreeSurface(shot);
        return;
    }
    if (SDL_SaveBMP(shot, file) == 0)
        printf("[shot] screenshot salvo em %s\n", file);
    else
        fprintf(stderr, "[shot] SaveBMP falhou: %s\n", SDL_GetError());
    SDL_FreeSurface(shot);
}

/* ------------------------------------------------------------------ */
/* main                                                                */
/* ------------------------------------------------------------------ */
/* Kit de debug (so CLI): laser, espada runica, armadura, pocoes, ferro. */
static void debug_kit(Game *g)
{
    g->weapons_owned |= (1 << W_LASER) | (1 << W_RUNIC);
    g->armors_owned |= (1 << A_SCRAP);
    g->potions = 3;
    g->scrap_count = 8;
    g->rare_scrap = 1;
    g->relic_count = 1;
    g->laser_energy = (float)g->laser_energy_max;
    /* kit de teste = jogador que explorou: equipa a melhor arma e a
     * armadura (o piloto do smoke nao abre o inventario). */
    g->weapon = W_RUNIC;
    g->armor = A_SCRAP;
    printf("[debug] kit concedido (laser, espada runica, armadura, 3 pocoes)\n");
}

/* Teste do buraco final (350px, 7100-7450) SEM o gancho: o pulo duplo
 * (mode 0) e o dash no ar (mode 1) nao podem cruzar sozinhos.
 * Retorna 1 se o jogador CAIU (PASS — o gancho continua obrigatorio). */
static int test_gap(Game *g, int mode)
{
    g->state = ST_PLAY;
    g->slot = 0;   /* sem save */
    level_build(g);
    Player *pl = &g->player;
    pl->x = 7000; pl->y = 458; pl->has_hook = false;
    pl->vx = 0; pl->vy = 0; pl->on_ground = true;
    pl->jumps_used = 0; pl->air_action_used = false;
    float max_cx = pl->x + pl->w / 2;
    int jumped = 0;
    int frames = 0;
    for (frames = 0; frames < 1200; frames++) {
        Input in;
        memset(&in, 0, sizeof(in));
        in.right = true;
        in.jump_held = true;   /* altura maxima do pulo */
        float cx = pl->x + pl->w / 2;
        if (cx > max_cx) max_cx = cx;
        if (!jumped && cx >= 7080 && pl->on_ground) {
            in.jump_pressed = true;
            jumped = 1;
        } else if (jumped && !pl->air_action_used && pl->vy > -2.0f &&
                   !pl->on_ground) {
            /* no apice: acao aerea (pulo duplo OU dash no ar) */
            if (mode == 0) in.jump_pressed = true;
            else in.dash_pressed = true;
        }
        update_play(g, &in);
        if (g->state == ST_DEAD || pl->y > 560) break;   /* caiu no buraco */
        if (pl->x > 7480) break;                          /* cruzou */
    }
    bool fell = (pl->x + pl->w / 2 < 7450);
    printf("[test-gap] %s: frames=%d max_cx=%.0f x=%.0f y=%.0f -> %s\n",
           mode == 0 ? "pulo-duplo" : "dash-no-ar", frames, max_cx,
           pl->x, pl->y, fell ? "CAIU (PASS)" : "CRUZOU (FAIL)");
    return fell ? 1 : 0;
}

int main(int argc, char **argv)
{
    Game g;
    memset(&g, 0, sizeof(g));
    srand(1337);
    int cli_diff = -1;
    int cli_debug_kit = 0;
    int cli_test_gap = -1;   /* 0 = pulo duplo, 1 = dash no ar */

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--smoke") == 0 && i + 1 < argc) {
            g.smoke = true;
            g.smoke_frames = atoi(argv[++i]);
            if (g.smoke_frames <= 0) g.smoke_frames = 12000;
        } else if (strcmp(argv[i], "--shot") == 0 && i + 2 < argc) {
            g.shot_file = argv[++i];
            g.smoke = true;
            g.smoke_frames = atoi(argv[++i]);
            if (g.smoke_frames <= 0) g.smoke_frames = 400;
        } else if (strcmp(argv[i], "--shot-menu") == 0 && i + 1 < argc) {
            g.shot_file = argv[++i];
            g.shot_mode = 1;
        } else if (strcmp(argv[i], "--shot-intro") == 0 && i + 1 < argc) {
            g.shot_file = argv[++i];
            g.shot_mode = 2;
        } else if (strcmp(argv[i], "--shot-inventory") == 0 && i + 1 < argc) {
            g.shot_file = argv[++i];
            g.shot_mode = 3;
            cli_debug_kit = 1;
        } else if (strcmp(argv[i], "--shot-dialog") == 0 && i + 1 < argc) {
            g.shot_file = argv[++i];
            g.shot_mode = 4;
            cli_debug_kit = 1;
        } else if (strcmp(argv[i], "--test-gap") == 0 && i + 1 < argc) {
            const char *m = argv[++i];
            cli_test_gap = (strcmp(m, "ad") == 0) ? 1 : 0;
            g.shot_mode = 5;
        } else if (strcmp(argv[i], "--difficulty") == 0 && i + 1 < argc) {
            cli_diff = atoi(argv[++i]);
            if (cli_diff < 0) cli_diff = 0;
            if (cli_diff > 2) cli_diff = 2;
        } else if (strcmp(argv[i], "--debug-kit") == 0) {
            cli_debug_kit = 1;
        }
    }

    if (!game_init(&g)) {
        fprintf(stderr, "falha na inicialização\n");
        return 1;
    }
    if (g.shot_mode == 2) g.state = ST_INTRO;
    if (g.shot_mode == 5) {
        /* teste do buraco final: roda direto, sem loop de render */
        int ok = test_gap(&g, cli_test_gap);
        printf("TEST-GAP %s\n", ok ? "PASS" : "FAIL");
        game_quit(&g);
        return ok ? 0 : 1;
    }
    if (cli_debug_kit) debug_kit(&g);
    if (g.shot_mode == 3) {
        /* screenshot do inventario: nas Ruinas, com o kit */
        g.player.x = 3000; g.player.y = 458;
        g.cam_x = 2600;
        g.intro_timer = 0;   /* sem o banner do capitulo na foto */
        g.state = ST_INVENTORY;
        g.inv_sel = 0;
    }
    if (g.shot_mode == 4) {
        /* screenshot do dialogo: perto do Doru, de dia (09:00) */
        g.player.x = 2580; g.player.y = 458;
        g.cam_x = 2200;
        g.intro_timer = 0;   /* sem o banner do capitulo na foto */
        g.time_min = 540;
        g.dialog_npc = 0;
        g.dialog_line = 0;
        g.dialog_shop = 0;
        g.state = ST_DIALOG;
    }
    if (g.smoke) {
        /* smoke joga no slot 1 (autosave gera save1.dat) */
        g.slot = 1;
        if (cli_diff >= 0) {
            g.difficulty = cli_diff;
            apply_difficulty(&g);
            level_build(&g);
        }
        save_checkpoint(&g);   /* checkpoint inicial (o despertar) */
    }
    printf("[voidfall] v0.3 capítulo 1 — sprites reais, menus e audio — %s\n",
#ifdef __SWITCH__
           "Nintendo Switch (homebrew)"
#else
           "PC"
#endif
    );

    if (g.smoke) printf("[smoke] rodando %d frames com piloto automático\n",
                        g.smoke_frames);

    Uint32 last = SDL_GetTicks();
    int smoke_done = 0;
    while (!g_quit) {
        Uint32 now = SDL_GetTicks();
        Uint32 elapsed = now - last;
        if (elapsed < 1000 / FPS) SDL_Delay((1000 / FPS) - elapsed);
        last = SDL_GetTicks();

        Input in;
        if (g.smoke) input_smoke(&g, &in);
        else input_poll(&g, &in);

        switch (g.state) {
            case ST_MENU:
                /* smoke pula menu e intro direto para o jogo */
                if (g.smoke) g.state = ST_PLAY;
                else update_menu(&g, &in);
                break;
            case ST_OPTIONS:
                update_options(&g, &in);
                break;
            case ST_CREDITS:
            case ST_SUPPORT:
                update_text_screen(&g, &in);
                break;
            case ST_INTRO:
                if (g.smoke) g.state = ST_PLAY;
                else update_intro(&g, &in);
                break;
            case ST_LORE:
                if (g.smoke) g.state = ST_PLAY;
                else update_lore(&g, &in);
                break;
            case ST_DIFFICULTY:
                update_difficulty(&g, &in);
                break;
            case ST_SLOTS:
                update_slots(&g, &in);
                break;
            case ST_INVENTORY:
                update_inventory(&g, &in);
                break;
            case ST_DIALOG:
                update_dialog(&g, &in);
                break;
            case ST_PLAY:
                /* ESC (PC) / START (Switch) abre o inventario (pausa) */
                if (!g.smoke && (in.back_pressed || in.start_pressed)) {
                    g.inv_sel = 0;
                    g.state = ST_INVENTORY;
                } else {
                    update_play(&g, &in);
                }
                break;
            case ST_DEAD:
                if (in.start_pressed || g.smoke) {
                    /* volta ao checkpoint com o progresso mantido */
                    level_build(&g);
                    restore_checkpoint(&g);
                    g.state = ST_PLAY;
                }
                break;
            case ST_WIN:
                if (g.smoke) {
                    printf("[smoke] VENCEU o capítulo 1 em %d frames "
                           "(%d:%02d) runas=%d/3 memoria=%d ferro=%d\n",
                           g.frames, g.frames / 3600, (g.frames / 60) % 60,
                           g.rune_count, g.memory_taken ? 1 : 0, g.scrap_count);
                    printf("SMOKE WIN\n");
                    if (g.shot_file) save_screenshot(&g, g.shot_file);
                    game_quit(&g);
                    return 0;
                }
                if (in.start_pressed) g.state = ST_MENU;
                break;
        }
        render(&g);

        /* modos de screenshot de tela estatica (--shot-menu/intro/
         * inventory/dialog) */
        if (g.shot_mode >= 1 && g.shot_mode <= 4) {
            if (++g.shot_frames >= 5) {
                if (g.shot_file) save_screenshot(&g, g.shot_file);
                game_quit(&g);
                return 0;
            }
        }

        if (g.smoke) {
            smoke_done++;
            if (smoke_done % 600 == 0)
                printf("[smoke] frame=%d x=%.0f y=%.0f hp=%d runas=%d/%d "
                       "puzzle=%d chefe=%s gancho=%d estado=%d\n",
                       smoke_done, g.player.x, g.player.y, g.player.hp,
                       g.rune_count, MAX_RUNES, g.puzzle_step,
                       g.boss.dead ? "morto" : (g.boss_active ? "ativo" : "-"),
                       g.player.has_hook ? 1 : 0, g.state);
            if (smoke_done >= g.smoke_frames) {
                printf("[smoke] FIM: frames=%d x=%.0f y=%.0f hp=%d runas=%d/3 "
                       "puzzle=%d chefe=%s gancho=%d estado=%d\n",
                       smoke_done, g.player.x, g.player.y, g.player.hp,
                       g.rune_count, g.puzzle_step,
                       g.boss.dead ? "morto" : (g.boss_active ? "ativo" : "-"),
                       g.player.has_hook ? 1 : 0, g.state);
                printf("SMOKE OK\n");
                if (g.shot_file) save_screenshot(&g, g.shot_file);
                break;
            }
        }
    }

    game_quit(&g);
    return 0;
}
