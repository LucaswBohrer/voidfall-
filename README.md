# VOIDFALL

Plataforma 2D pixel art — sci-fi dark + fantasia, inspiração em Zelda.
Mundo: **Veyra**. Protagonista: andarilho de capuz escuro, braço cibernético,
espada de energia teal. ~5h em 5 capítulos, mapa semiaberto, colecionáveis,
puzzles, gore leve.

**Estado atual: v0.3 — capítulo 1 "vestido"** ("Despertar nas Ruínas",
~15–30 min). Tudo da v0.2 + sprites reais aprovados, cenário real,
menus, história, áudio autoral, novas mecânicas e sistemas:

- **Sprites reais (APROVADOS pelo Lucas):** protagonista e inimigos/
  chefe das sheets v1, carregados de arquivos (`.rgba` + `manifest.txt`
  em `assets/sprites/`), nunca embutidos no código.
- **Cenário real (APROVADO):** tiles de pedra com musgo/runas nas
  plataformas + fundo em parallax (cidade em ruínas + floresta),
  também na tela inicial.
- **Tela inicial estilizada:** logo aprovado, fonte Press Start 2P,
  menu NOVO JOGO / CONTINUAR / OPÇÕES / CRÉDITOS / APOIAR / SAIR.
  Opções funcionam (volume música/SFX, brilho, qualidade, iluminação).
- **História:** intro do cap. 1 em 3 páginas + texto do núcleo de
  memória ao coletar.
- **Áudio autoral (PENDENTE de aprovação do Lucas):** trilha chiptune
  dark "Tema das Ruínas de Aeth" (loop 68,6 s) + 11 SFX sintetizados
  em código, em `audio/` (fáceis de trocar).
- **Mecânicas:** aura do chefe (anel vermelho pulsante, dano por
  contato, telegraph no golpe pesado), perseguição dos inimigos,
  filhotes do chefe (máx. 4), pulo duplo, dash no ar (1 ação aérea
  por salto — o buraco final continua exigindo o Gancho).
- **Dificuldade:** Andarilho / Sobrevivente / Pesadelo (HP e dano
  reais). **O jogo NÃO é soulslike:** morte não tira nada, volta ao
  checkpoint com tudo; checkpoints generosos.
- **Saves:** 3 slots, autosave nos checkpoints e ao derrotar o chefe.
- **Arma Laser (APROVADA):** coletável nas Ruínas, tiros teal,
  energia que recarrega (Q / ZR troca com a espada).
- **Inventário (ESC / START):** armas, armaduras, poções, runas,
  memória, relíquias, ferro-velho (+ valores de venda p/ o cap. 2).
- **Exploração (mundo aberto estilo Elden Ring 2D):** Espada Rúnica
  e Armadura de Sucata escondidas, parede falsa com baú, puzzle
  secreto de 3 runas (Coração Antigo: +1 coração máx.), 3 baús
  com poções, 2 NPCs com diálogo e rotina dia/noite (Doru, o
  Catador; Vess, o Mercador — vende poção por 3 ferro-velho).
- **Sprites dos itens (APROVADOS pelo Lucas):** poção, armadura,
  espada melhorada, ferro-velho, baú e fragmento de runa — usados nos
  coletáveis do mundo, nos baús e como ícones do inventário (e a poção
  no diálogo do mercador).

**Builds verificados em 07/12/2026 (v0.3):**
- PC Linux: `voidfall-pc` compila sem warnings e **roda** — smoke test
  automático nas 3 dificuldades (ver relatório da v0.3). O piloto é um
  speedrun: ignora o núcleo de memória e quase todo o ferro-velho, que
  são opcionais; um humano leva bem mais tempo.
- Switch: `voidfall.nro` (~48 MB, cresceu com os assets) **compilado
  com sucesso** — magic `NRO0` confirmado, nacp VOIDFALL / Lucas
  Bohrer, ícone da capa v2 embutido, romfs com sprites/cenário/laser/
  logo/áudio/fonte. **Não testado em hardware/emulador** — a validação
  final é no OLED do Lucas, via hbmenu.

## Engine escolhida — por quê

**C (C11) + SDL2 + SDL2_ttf, com devkitPro para o Switch.** O mesmo código
compila para PC e para Switch: o SDL2 é o padrão mantido da cena homebrew
(libnx 4.12.0, pacotes `switch-sdl2`/`switch-sdl2_ttf` no devkitPro) e o
mesmo código vira o jogo de PC — que é o alvo de longo prazo (Steam) e o
ambiente de teste rápido (o Lucas itera no Windows em segundos e só valida
o `.nro` no Switch). Alternativas descartadas estão documentadas em
`../ENGINE_CHOICE.md` (LovePotion/Lua era o mais rápido para começar, mas
não serve o alvo PC/Steam com o mesmo código; Godot não tem caminho
homebrew usável).

## Plataformas (alvos de build)

| Alvo | Saída | Como |
|---|---|---|
| **PC (Linux)** | `voidfall-pc` | `make -f Makefile.pc` |
| **PC (Windows)** | `voidfall-pc.exe` | MSYS2 MINGW64, mesmo `Makefile.pc` (ver abaixo) |
| **Switch desbloqueado** | `voidfall.nro` | `make` com devkitPro instalado (ou via Docker) |

Nada é publicado na Steam agora — só garantimos que o código é
multiplataforma desde o dia 1.

## Estrutura do projeto

```
voidfall/
├── src/main.c          # o jogo inteiro (v0.1 — será dividido em módulos)
├── assets/             # dados do jogo (fonte DejaVu Sans Bold, livre)
│   └── font.ttf
├── romfs/              # cópia da fonte p/ o romfs do Switch (gerada no build)
├── icon.jpg            # ícone do .nro (256x256)
├── Makefile            # build Switch (.nro) — template oficial devkitPro
├── Makefile.pc         # build PC (Linux / Windows)
└── README.md           # este arquivo
```

## Build PC (Linux)

```bash
sudo apt install libsdl2-dev libsdl2-ttf-dev
make -f Makefile.pc
./voidfall-pc
```

## Build PC (Windows — máquina do Lucas)

1. Instale o **MSYS2** (https://www.msys2.org) e abra o shell **MINGW64**.
2. `pacman -S mingw-w64-x86_64-gcc mingw-w64-x86_64-SDL2 mingw-w64-x86_64-SDL2_ttf`
3. Na pasta do projeto: `mingw32-make -f Makefile.pc`
4. Copie `SDL2.dll` e `SDL2_ttf.dll` (de `C:\msys64\mingw64\bin`) para a
   pasta do jogo e rode `voidfall-pc.exe`.

## Build Switch (.nro)

### Opção A — devkitPro instalado (Windows do Lucas, caminho oficial)

1. Baixe o instalador gráfico do devkitPro (https://devkitpro.org/wiki/Getting_Started)
   e instale marcando **Switch**.
2. No shell MSYS do devkitPro, na pasta do projeto: `make`
3. Sai o `voidfall.nro`. Copie para `sdmc:/switch/voidfall.nro` no cartão
   SD e abra pelo hbmenu (Atmosphere).

### Opção B — Docker (Linux, sem instalar o devkitPro no host)

```bash
docker run --rm -v "$PWD:/work" -w /work devkitpro/devkita64 make
```

> **Na VM do Muse o `docker run` é bloqueado** (o sandbox não permite
> criar o namespace do container: `setns: operation not permitted`). O
> caminho usado aqui foi extrair o toolchain da imagem para
> `~/workspace/devkitpro` (devkitA64 + libnx + portlibs + tools, ~723 MB)
> e compilar nativamente com `DEVKITPRO=$HOME/workspace/devkitpro make`.
> Como fica dentro de `~/workspace`, **sobrevive a trocas de VM**.
> No Windows do Lucas o instalador oficial (Opção A) resolve isso de uma vez.

## Teste

```bash
# Teste automático headless (piloto automático: anda, pula buracos,
# resolve o puzzle, mata o chefe, usa o gancho e vence o capítulo):
make -f Makefile.pc smoke
# Saída esperada no fim: "SMOKE WIN" + "VENCEU o capítulo 1 em 2781
# frames (0:46) runas=3/3 memoria=0 ferro=1" (v0.2, 07/12/2026).

# Teste visual no PC:
./voidfall-pc
```

O `.nro` **não foi testado em hardware/emulador** nesta VM — só compilado
e verificado estruturalmente (magic `NRO0`, nacp, romfs, ícone, ELF
AArch64). A validação final é no OLED do Lucas, via hbmenu.

## Controles (aprovados no OLED — não mudar)

| Ação | PC (teclado) | Switch (Joy-Con) |
|---|---|---|
| Mover | Setas / A,D | Analógico / direcional |
| Pular / pulo duplo | Espaço / Z / K | B (botão de baixo) |
| Atacar (espada) / atirar (laser) | X / J | Y (botão da esquerda) |
| Dash (i-frames, no chão e no ar) | Shift / L | L / R |
| Gancho de Plasma | E / C | ZL |
| Trocar de arma | Q | ZR |
| Usar poção | F | X (botão de cima) |
| Falar com NPC / abrir baú | Seta p/ cima / W | D-pad p/ cima |
| Inventário (pause) | Esc | Start (+) |
| Confirmar / começar | Enter | A / Start (+) |
| Voltar | Esc | B |
| Sair do jogo | — | Home (volta ao hbmenu) |

Pulo duplo e dash no ar compartilham **1 ação aérea por salto** (ou um
ou outro). O buraco final (350 px) não pode ser cruzado com pulo duplo
nem com dash no ar — só com o Gancho (testado: `--test-gap dj|ad`).

## Placeholders honestos (v0.3)

- **Sprites dos NPCs desenhadas em código** (placeholder até a arte
  final passar pela aprovação do Lucas). Sprites dos itens são reais
  (v1 aprovada); relíquia antiga e núcleo de memória seguem
  procedurais (não há arte deles na sheet de itens).
- **Áudio autoral integrado mas PENDENTE de aprovação** (trilha +
  11 SFX em `audio/`; fáceis de trocar — basta substituir o WAV).
- **Sem tilemap** (o level é uma lista de plataformas em código; Tiled
  entra quando o mapa crescer).
- **Venda de itens** só no cap. 2 (vendedor do Refúgio de Ferro); no
  cap. 1 o inventário só mostra os valores.

## Próximos passos

1. Validar o `.nro` v0.3 no OLED do Lucas (hbmenu) — teste que vale.
2. Aprovação do Lucas: trilha + SFX (ele vai ouvir) e sprites dos itens.
3. Dividir `src/main.c` em módulos (`player.c`, `level.c`, `render.c`…).
4. Criar o repositório no GitHub (com o Lucas, quando ele logar).
5. Cap. 2: hub Refúgio de Ferro (vendedor, NPCs de missão).
