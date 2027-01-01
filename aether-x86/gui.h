/*
 * Aether-x86 OS v3.0 - True-Color Windows-Style Graphical Desktop Environment
 * 100% Pure Freestanding C (VESA LFB + PS/2 & USB Mouse + Overlapping Windows + 43 Apps).
 */
#ifndef AETHER_GUI_H
#define AETHER_GUI_H

#include "types.h"

typedef enum {
    WIN_NONE = 0,
    /* Programas Principais (7) */
    WIN_BROWSER,       /* Internet Explorer 6 / AetherWeb */
    WIN_OUTLOOK,       /* Outlook Express */
    WIN_WMP,           /* Windows Media Player */
    WIN_MSN,           /* Windows Messenger */
    WIN_MOVIEMAKER,    /* Windows Movie Maker */
    WIN_REMOTE_ASSIST, /* Assistência Remota */
    WIN_TOUR,          /* Tour pelo Windows XP */

    /* Acessórios Gerais (8) */
    WIN_NOTEPAD,       /* Bloco de Notas */
    WIN_WORDPAD,       /* WordPad */
    WIN_PAINT,         /* Paint 32-bit */
    WIN_CALC,          /* Calculadora */
    WIN_ADDRESSBOOK,   /* Catálogo de Endereços */
    WIN_CMD,           /* Prompt de Comando cmd.exe */
    WIN_FILES,         /* Windows Explorer */
    WIN_SYNC,          /* Sincronizar */

    /* Entretenimento (2) */
    WIN_VOLUME,        /* Controle de Volume */
    WIN_SOUNDREC,      /* Gravador de Som */

    /* Acessibilidade (5) */
    WIN_MAGNIFIER,     /* Ampliador (Lupa) */
    WIN_ACC_WIZARD,    /* Assistente de Acessibilidade */
    WIN_UTIL_MGR,      /* Gerenciador de Utilitários */
    WIN_NARRATOR,      /* Narrador */
    WIN_OSK,           /* Teclado Virtual */

    /* Comunicações (5) */
    WIN_NET_WIZARD,    /* Assistente para Configuração de Rede */
    WIN_CONN_WIZARD,   /* Assistente para Nova Conexão */
    WIN_RDP,           /* Conexão de Área de Trabalho Remota */
    WIN_HYPERTERM,     /* HyperTerminal */
    WIN_NETMEETING,    /* NetMeeting */

    /* Ferramentas do Sistema (9) */
    WIN_FAST,          /* Assistente para Transferência de Arquivos e Configurações */
    WIN_BACKUP,        /* Backup */
    WIN_SECURITY,      /* Central de Segurança */
    WIN_DEFRAG,        /* Desfragmentador de Disco */
    WIN_MONITOR,       /* Informações do Sistema (msinfo32) */
    WIN_CLEANMGR,      /* Limpeza de Disco */
    WIN_CHARMAP,       /* Mapa de Caracteres */
    WIN_SYSRESTORE,    /* Restauração do Sistema */
    WIN_TASKS,         /* Tarefas Agendadas */

    /* Jogos (7) */
    WIN_MINES,         /* Campo Minado */
    WIN_HEARTS,        /* Copas */
    WIN_FREECELL,      /* FreeCell */
    WIN_SOLITAIRE,     /* Paciência */
    WIN_SPIDER,        /* Paciência Spider */
    WIN_PINBALL,       /* 3D Pinball - Space Cadet */
    WIN_MSNZONE,       /* Jogos Online (MSN Gaming Zone) */

    /* Conectividade & Extras */
    WIN_NET_OTA,       /* USB Tethering & Update Manager */
    WIN_VELHA,         /* Jogo da Velha */
    WIN_MINICRAFT,     /* Minicraft Pro 8.2 (3D Voxel) */
    WIN_TETRIS,        /* Tetris Pro */
    WIN_FLAPPY,        /* Flappy Aether */
    WIN_PIANO,         /* AetherPiano (Intel HDA / PC Speaker) */
    WIN_STOPWATCH,     /* Cronometro & Relogio */
    WIN_CONVERTER,     /* Conversor Universal & IMC */
    WIN_CONTROL,       /* Painel de Controle do Sistema */

    /* Novos Jogos & Programas Portados (v3.11) */
    WIN_SNAKE,         /* Snake Pro */
    WIN_2048,          /* 2048 Puzzle */
    WIN_BREAKOUT,      /* Breakout Arcade */
    WIN_PONG,          /* Pong Classic */
    WIN_HEXVIEW,       /* Inspetor Hexadecimal */
    WIN_CALENDAR,      /* Calendario RTC */
    WIN_FRACTAL,       /* Fractais 32-bit (Mandelbrot/Julia) */
    WIN_BENCH,         /* Benchmark CPU/RAM/GFX */
    WIN_DEVMGR,        /* Gerenciador de Dispositivos (Presario C700) */
    WIN_WIFI,          /* Central Wi-Fi & Sem Fio (Presario C700) */
    WIN_VIDA,          /* Jogo da Vida - Conway (Win32 C .AEX) */
    WIN_PORT2,         /* Ports GitHub (15 Jogos MIT/Unlicense .AEX) */
    WIN_WINRAR,        /* AetherRAR (WinRAR-Style Archiver .AEX) */
    WIN_MPGAME,        /* Jogos Online P2P (8 GitHub C Ports .AEX) */
    WIN_TOOLS,         /* Ferramentas GitHub (15/15 Tools .AEX) */
    WIN_ARCADE,        /* Emulador SNES-Lite + atalho DOOM Real (.AEX) */
    WIN_STORE,         /* Central de Downloads / Loja Aether (.AEX) */
    WIN_DOOM,          /* DOOM Real (id Software / PureDOOM + DOOM1.WAD) */
    WIN_CENTENA,       /* 100 Apps+ Suite (APPS100.AEX) */
    WIN_CS,            /* CS 1.6 Clone - Demo IA (CS.AEX, nao e Valve GoldSrc) */
    WIN_EXEPORTR,      /* AetherEXE Portador & Analisador .EXE (EXEPORTR.AEX) */
    WIN_FOTOS,         /* Visualizador de Fotos & Camera UVC (FOTOS.AEX) */
} win_app_t;

typedef struct {
    int  idx;
    bool active;
    bool minimized;
    char title[44];
} gui_task_win_t;

/* Enters graphical desktop; returns true if user requested Terminal shell, false otherwise. */
bool gui_run(void);
void gui_open_app(win_app_t app);
int  gui_list_open_wins(gui_task_win_t *out, int max_out);
void gui_focus_win_idx(int idx);
void gui_close_win_idx(int idx);
int  gui_get_wallpaper_theme(void);
void gui_set_wallpaper_theme(int theme);

#endif
