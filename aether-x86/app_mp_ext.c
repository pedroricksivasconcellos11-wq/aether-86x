/*
 * Aether-x86 OS v3.16 - P2P & Online Multiplayer Ports (apps_aex/MPGAME.AEX)
 *
 * TRUE SERVERLESS LAN PEER-TO-PEER (UDP :45678, Aether <-> Aether direct!)
 * Zero central server required — one PC clicks "Host P2P", the other finds it
 * automatically via LAN UDP broadcast (or enters the Host IP directly).
 * Optional "Modo Web" keeps HTTP/TXT compatibility with ota_server.py (OS <-> Browser).
 *
 * 8 Authentic C ports from real MIT-licensed GitHub repositories:
 *   1. Batalha Naval    -> gabrielbiasi/batalha-naval-em-c (MIT)
 *   2. Jogo da Velha    -> VPariz/jogo-da-velha-sockets-tcp (MIT)
 *   3. Snake Arena      -> manhminno/Multiplayer-Snake-Game (MIT)
 *   4. Connect Four     -> Sakib62/Connect-Four (MIT)
 *   5. Reversi PvP      -> dimat/flipperzero-reversi (MIT)
 *   6. Peg Solitaire    -> mevdschee/peg-solitaire.c (MIT)
 *   7. Forca Duelo      -> CedArctic/hangman (MIT)
 *   8. cwordle Duelo    -> velorek1/cwordle (MIT)
 */
#include "aex_abi.h"
#include "keyboard.h"

#define RGB(r, g, b) ((uint32_t)(((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b)))

#define MP_WIN_W      644
#define MP_WIN_H      472
#define MP_RESP_CAP   4096
#define P2P_UDP_PORT  45678U
#define NUM_MP_GAMES  8

#define CLOUD_URL_DEFAULT "https://ais-pre-5qspqelfiowdqglx5pop62-569600990338.us-east5.run.app"

enum {
    MODE_P2P    = 0,
    MODE_SERVER = 1,
};

enum {
    GAME_BATTLESHIP = 0,
    GAME_TICTACTOE  = 1,
    GAME_SNAKE      = 2,
    GAME_CONNECT4   = 3,
    GAME_REVERSI    = 4,
    GAME_PEG        = 5,
    GAME_HANGMAN    = 6,
    GAME_WORDLE     = 7,
};

enum {
    EDIT_NONE = 0,
    EDIT_ADDR = 1, /* Host IP (P2P) or Server URL (Web) */
    EDIT_NAME = 2,
    EDIT_ROOM = 3,
    EDIT_CHAT = 4,
};

typedef struct {
    char     code[8];
    char     game[16];
    char     cap[8];
    char     p1[18];
    char     p2[18];
    uint32_t ip;
    uint32_t last_ms;
    int      game_idx;
} lobby_item_t;

typedef struct {
    int mode_p2p_x, mode_srv_x;
    int addr_x, addr_w, btn1_x, btn2_x, btn3_x;
    int nick_x, nick_w, room_lbl_x, room_x, room_w;
    int conn_x, conn_w, wifi_x, wifi_w, ota_x, ota_w;
    int card_w, list_y, list_h, max_rows;
} mp_layout_t;

static const aex_api_t *g_api = NULL;
static bool g_init = false;
static uint32_t g_rng = 0x9E3779B9U;

static int  g_net_mode        = MODE_P2P;
static bool g_p2p_bound       = false;
static bool g_p2p_active      = false;
static bool g_p2p_is_host     = false;
static bool g_p2p_peer_ok     = false;
static uint32_t g_p2p_peer_ip = 0;
static uint32_t g_p2p_bcast_ms = 0;
static uint32_t g_p2p_snake_ms = 0;
static uint32_t g_p2p_sync_ms  = 0;

/* Connection & Identity */
static char g_peer_ip_in[24]  = "192.168.1.10";
static char g_server_url[144] = "http://10.0.2.2:3000";
static char g_nick[20]        = "AetherPC";
static char g_room_in[10]     = "";
static char g_chat_in[64]     = "";
static int  g_edit_field      = EDIT_NONE;

static int  g_sel_game        = GAME_BATTLESHIP;
static bool g_in_room         = false;
static char g_room_code[10]   = "P2P";
static char g_pid[24]         = "";
static int  g_seat            = 0;
static int  g_turn            = 0;
static int  g_winner          = 0;
static int  g_seq             = 0;
static char g_status_str[16]  = "waiting";
static char g_p1_name[20]     = "---";
static char g_p2_name[20]     = "---";
static int  g_s1              = 0;
static int  g_s2              = 0;
static char g_note[92]        = "P2P sem servidor! Clique 'Host P2P' em 1 PC e entre pelo outro.";
static char g_chat_log[4][68];
static int  g_chat_cnt        = 0;

/* Lobby / Discovered Peers */
static lobby_item_t g_lobby[8];
static int  g_lobby_cnt       = 0;

/* Game-specific State */
static uint8_t g_bs_p1[100], g_bs_p2[100]; /* Full host copies */
static uint8_t g_bs_my[100], g_bs_en[100]; /* Local view */
static int     g_bs_left1 = 17, g_bs_left2 = 17;

static uint8_t g_ttt[9];
static int     g_ttt_win[3] = { -1, -1, -1 };

static uint8_t g_c4[42];
static int     g_c4_win[4] = { -1, -1, -1, -1 };

static uint8_t g_rev[64];

/* Peg Solitaire (mevdschee/peg-solitaire.c MIT) 7x7 English board */
static uint8_t g_peg[49];
static int     g_peg_sel = -1;

/* Hangman Duel (CedArctic/hangman MIT) */
static const char *const HM_WORDS[16] = {
    "KERNEL", "REDE", "AETHER", "LINUX", "PORTAL", "PACOTE", "SOCKET", "PIXEL",
    "VETOR", "CACHE", "BUFFER", "DRIVER", "MEMORIA", "CLIQUE", "DISCO", "SISTEMA"
};
static char    g_hm_word[16] = "AETHER";
static uint32_t g_hm_used_mask = 0;
static int     g_hm_err1 = 0, g_hm_err2 = 0;

/* cwordle Duel (velorek1/cwordle MIT) */
static const char *const WL_WORDS[16] = {
    "MOTOR", "NUVEM", "RADIO", "CABOS", "PORTA", "TERMO", "NAVIO", "JOGOS",
    "LIVRO", "PEDRA", "CHAVE", "PLANO", "TEMPO", "MUNDO", "FONTE", "VERDE"
};
static char    g_wl_target[6] = "MOTOR";
static char    g_wl_guess[6]  = "";
static char    g_wl_hist[4][6];
static uint8_t g_wl_eval[4][5];
static int     g_wl_rows = 0;

typedef struct { int x, y; } pt_t;
static pt_t g_sn1[64], g_sn2[64];
static int  g_sn1_len = 0, g_sn2_len = 0;
static int  g_sn1_dir = 3, g_sn2_dir = 2;
static pt_t g_sn_food = { 15, 5 };

/* Network Buffers */
static uint8_t  g_resp_buf[MP_RESP_CAP];
static uint32_t g_next_poll_ms = 0;
static bool     g_busy         = false;

static const char *const G_TITLES[NUM_MP_GAMES] = {
    "Batalha Naval", "Jogo da Velha", "Snake Arena", "Connect Four",
    "Reversi PvP",   "Peg Solitaire", "Forca Duelo", "cwordle Duelo"
};
static const char *const G_REPOS[NUM_MP_GAMES] = {
    "gabrielbiasi/batalha-naval",
    "VPariz/jogo-da-velha-tcp",
    "manhminno/Multiplayer-Snake",
    "Sakib62/Connect-Four",
    "dimat/flipperzero-reversi",
    "mevdschee/peg-solitaire.c",
    "CedArctic/hangman",
    "velorek1/cwordle"
};
static const char *const G_IDS[NUM_MP_GAMES] = {
    "battleship", "tictactoe", "snake", "connect4",
    "reversi", "peg", "hangman", "wordle"
};
static const uint32_t G_BGS[NUM_MP_GAMES] = {
    RGB(224,242,254), RGB(237,233,254), RGB(220,252,231), RGB(255,237,213),
    RGB(209,250,229), RGB(254,243,199), RGB(252,231,243), RGB(224,231,255)
};
static const uint32_t G_COLS[NUM_MP_GAMES] = {
    RGB(14,116,144), RGB(124,58,237), RGB(22,163,74), RGB(194,65,12),
    RGB(5,150,105),  RGB(217,119,6),  RGB(219,39,119), RGB(67,56,202)
};
static const uint32_t G_FGS[NUM_MP_GAMES] = {
    RGB(12,74,110), RGB(91,33,182), RGB(21,128,61), RGB(154,52,18),
    RGB(6,95,70),   RGB(146,64,14), RGB(157,23,77), RGB(49,46,129)
};

int aex_main(const aex_api_t *api, int op, int a, int b, int c, int d, const void *ptr);

__attribute__((section(".aex_hdr"), used))
const aex_hdr_t g_aex_hdr = {
    .magic       = AEX_MAGIC,
    .abi_ver     = AEX_ABI_VER,
    .flags       = 0,
    .load_vaddr  = AEX_LOAD_VADDR,
    .entry_vaddr = (uint32_t)(uintptr_t)aex_main,
    .file_size   = 0,
    .bss_size    = AEX_BSS_PAD,
    .win_w       = MP_WIN_W,
    .win_h       = MP_WIN_H,
    .title       = "Jogos Online P2P",
    .reserved    = { 0, 0 },
};

/* ---------------- Freestanding Helpers ---------------- */
static void mp_zero(void *dst, size_t n) {
    uint8_t *p = (uint8_t *)dst;
    for (size_t i = 0; i < n; i++) p[i] = 0;
}

static uint32_t mp_rand(void) {
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 17;
    g_rng ^= g_rng << 5;
    return g_rng;
}

static void mp_copy(char *dst, const char *src, int cap) {
    int i = 0;
    while (src && src[i] && i + 1 < cap) { dst[i] = src[i]; i++; }
    if (cap > 0) dst[i] = '\0';
}

static void mp_cat(char *dst, const char *src, int cap) {
    int l = (int)g_api->k_strlen(dst);
    int i = 0;
    while (src && src[i] && l + 1 < cap) dst[l++] = src[i++];
    if (cap > 0) dst[l] = '\0';
}

static void mp_cat_int(char *dst, int val, int cap) {
    char nb[16];
    g_api->k_itoa(val, nb);
    mp_cat(dst, nb, cap);
}

static void mp_push_chat(const char *line) {
    if (g_chat_cnt < 4) {
        mp_copy(g_chat_log[g_chat_cnt++], line, 68);
    } else {
        for (int i = 0; i < 3; i++) mp_copy(g_chat_log[i], g_chat_log[i + 1], 68);
        mp_copy(g_chat_log[3], line, 68);
    }
}

static void mp_url_enc(const char *src, char *dst, int cap) {
    static const char hx[] = "0123456789ABCDEF";
    int j = 0;
    for (int i = 0; src && src[i] && j + 4 < cap; i++) {
        uint8_t c = (uint8_t)src[i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.') {
            dst[j++] = (char)c;
        } else {
            dst[j++] = '%';
            dst[j++] = hx[(c >> 4) & 0x0F];
            dst[j++] = hx[c & 0x0F];
        }
    }
    dst[j] = '\0';
}

static int game_idx_from_str(const char *s) {
    for (int i = 0; i < NUM_MP_GAMES; i++) {
        if (g_api->k_strcmp(s, G_IDS[i]) == 0) return i;
    }
    return 0;
}

/* Network byte order IPv4 matching string.c:k_format_ip() and net.c */
static void parse_ip4_literal(const char *s, uint32_t *out_ip, bool *is_lit) {
    uint32_t oct[4] = {0};
    int idx = 0;
    uint32_t cur = 0;
    bool has_d = false;
    for (int i = 0; s[i]; i++) {
        char ch = s[i];
        if (ch >= '0' && ch <= '9') {
            cur = cur * 10U + (uint32_t)(ch - '0');
            if (cur > 255U) { *is_lit = false; return; }
            has_d = true;
        } else if (ch == '.') {
            if (!has_d || idx >= 3) { *is_lit = false; return; }
            oct[idx++] = cur; cur = 0; has_d = false;
        } else {
            *is_lit = false; return;
        }
    }
    if (!has_d || idx != 3) { *is_lit = false; return; }
    oct[3] = cur;
    *out_ip = oct[0] | (oct[1] << 8) | (oct[2] << 16) | (oct[3] << 24);
    *is_lit = true;
}

static bool net_ready(void) {
    return g_api->net_link_up() && g_api->net_get_config()->ip != 0;
}

static void ensure_p2p_socket(void) {
    if (!g_p2p_bound && net_ready()) {
        g_p2p_bound = g_api->net_udp_bind(P2P_UDP_PORT);
    }
}

/* ---------------- Local Host Game Logic (Authoritative P2P) ---------------- */
static void bs_place_fleet(uint8_t board[100]) {
    static const int fleet[5] = { 5, 4, 3, 3, 2 };
    mp_zero(board, 100);
    for (int fi = 0; fi < 5; fi++) {
        int len = fleet[fi];
        for (int tries = 0; tries < 200; tries++) {
            bool horiz = (mp_rand() & 1U) != 0;
            int r = (int)(mp_rand() % (uint32_t)(horiz ? 10 : (11 - len)));
            int c = (int)(mp_rand() % (uint32_t)(horiz ? (11 - len) : 10));
            bool ok = true;
            for (int k = 0; k < len; k++) {
                int idx = horiz ? (r * 10 + c + k) : ((r + k) * 10 + c);
                if (board[idx] != 0) { ok = false; break; }
            }
            if (ok) {
                for (int k = 0; k < len; k++) {
                    int idx = horiz ? (r * 10 + c + k) : ((r + k) * 10 + c);
                    board[idx] = 1;
                }
                break;
            }
        }
    }
}

static void init_peg_board(void) {
    for (int r = 0; r < 7; r++) {
        for (int c = 0; c < 7; c++) {
            bool corner = ((r < 2 || r > 4) && (c < 2 || c > 4));
            g_peg[r * 7 + c] = corner ? 2 : 1;
        }
    }
    g_peg[3 * 7 + 3] = 0;
    g_peg_sel = -1;
}

static void init_reversi_board(void) {
    mp_zero(g_rev, sizeof(g_rev));
    g_rev[3 * 8 + 3] = 2; g_rev[3 * 8 + 4] = 1;
    g_rev[4 * 8 + 3] = 1; g_rev[4 * 8 + 4] = 2;
}

static int rev_flip_check(int r, int c, uint8_t who, bool apply) {
    if (r < 0 || r >= 8 || c < 0 || c >= 8 || g_rev[r * 8 + c] != 0) return 0;
    uint8_t opp = (who == 1) ? 2 : 1;
    int tot = 0;
    for (int dr = -1; dr <= 1; dr++) {
        for (int dc = -1; dc <= 1; dc++) {
            if (!dr && !dc) continue;
            int nr = r + dr, nc = c + dc, cnt = 0;
            while (nr >= 0 && nr < 8 && nc >= 0 && nc < 8 && g_rev[nr * 8 + nc] == opp) {
                nr += dr; nc += dc; cnt++;
            }
            if (cnt > 0 && nr >= 0 && nr < 8 && nc >= 0 && nc < 8 && g_rev[nr * 8 + nc] == who) {
                tot += cnt;
                if (apply) {
                    int br = r + dr, bc = c + dc;
                    for (int k = 0; k < cnt; k++) { g_rev[br * 8 + bc] = who; br += dr; bc += dc; }
                }
            }
        }
    }
    if (apply && tot > 0) g_rev[r * 8 + c] = who;
    return tot;
}

static bool rev_has_move(uint8_t who) {
    for (int r = 0; r < 8; r++)
        for (int c = 0; c < 8; c++)
            if (rev_flip_check(r, c, who, false) > 0) return true;
    return false;
}

static void host_reset_game(int game_idx) {
    g_rng ^= g_api->timer_get_ms() + (uint32_t)g_seq * 7919U;
    g_sel_game = game_idx;
    g_winner = 0;
    g_turn = 1;
    g_seq++;
    mp_copy(g_status_str, g_p2p_peer_ok ? "playing" : "waiting", sizeof(g_status_str));

    if (game_idx == GAME_BATTLESHIP) {
        bs_place_fleet(g_bs_p1);
        bs_place_fleet(g_bs_p2);
        g_bs_left1 = 17; g_bs_left2 = 17;
        for (int i = 0; i < 100; i++) {
            g_bs_my[i] = g_bs_p1[i];
            g_bs_en[i] = 0;
        }
    } else if (game_idx == GAME_TICTACTOE) {
        mp_zero(g_ttt, sizeof(g_ttt));
        g_ttt_win[0] = g_ttt_win[1] = g_ttt_win[2] = -1;
    } else if (game_idx == GAME_CONNECT4) {
        mp_zero(g_c4, sizeof(g_c4));
        g_c4_win[0] = g_c4_win[1] = g_c4_win[2] = g_c4_win[3] = -1;
    } else if (game_idx == GAME_SNAKE) {
        g_sn1[0] = (pt_t){ 5, 8 }; g_sn1[1] = (pt_t){ 4, 8 }; g_sn1[2] = (pt_t){ 3, 8 }; g_sn1_len = 3; g_sn1_dir = 3;
        g_sn2[0] = (pt_t){ 24, 9 }; g_sn2[1] = (pt_t){ 25, 9 }; g_sn2[2] = (pt_t){ 26, 9 }; g_sn2_len = 3; g_sn2_dir = 2;
        g_sn_food = (pt_t){ 15, 5 };
    } else if (game_idx == GAME_REVERSI) {
        init_reversi_board();
    } else if (game_idx == GAME_PEG) {
        init_peg_board();
    } else if (game_idx == GAME_HANGMAN) {
        mp_copy(g_hm_word, HM_WORDS[mp_rand() & 15U], sizeof(g_hm_word));
        g_hm_used_mask = 0; g_hm_err1 = 0; g_hm_err2 = 0;
    } else if (game_idx == GAME_WORDLE) {
        mp_copy(g_wl_target, WL_WORDS[mp_rand() & 15U], sizeof(g_wl_target));
        g_wl_rows = 0; g_wl_guess[0] = '\0';
        mp_zero(g_wl_hist, sizeof(g_wl_hist));
        mp_zero(g_wl_eval, sizeof(g_wl_eval));
    }

    if (g_p2p_peer_ok) {
        mp_copy(g_note, "Partida P2P iniciada! Vez de P1.", sizeof(g_note));
    } else {
        mp_copy(g_note, "Host P2P ativo (:45678). Aguardando amigo na LAN...", sizeof(g_note));
    }
}

static bool ttt_check_win(uint8_t who) {
    static const int L[8][3] = {
        {0,1,2},{3,4,5},{6,7,8},{0,3,6},{1,4,7},{2,5,8},{0,4,8},{2,4,6}
    };
    for (int i = 0; i < 8; i++) {
        if (g_ttt[L[i][0]] == who && g_ttt[L[i][1]] == who && g_ttt[L[i][2]] == who) {
            g_ttt_win[0] = L[i][0]; g_ttt_win[1] = L[i][1]; g_ttt_win[2] = L[i][2];
            return true;
        }
    }
    return false;
}

static bool c4_check_win(uint8_t who) {
    static const int D[4][2] = { {0,1},{1,0},{1,1},{1,-1} };
    for (int r = 0; r < 6; r++) {
        for (int c = 0; c < 7; c++) {
            if (g_c4[r * 7 + c] != who) continue;
            for (int d = 0; d < 4; d++) {
                int k = 1;
                while (k < 4) {
                    int nr = r + D[d][0] * k, nc = c + D[d][1] * k;
                    if (nr < 0 || nr >= 6 || nc < 0 || nc >= 7 || g_c4[nr * 7 + nc] != who) break;
                    k++;
                }
                if (k == 4) {
                    for (int m = 0; m < 4; m++) g_c4_win[m] = (r + D[d][0] * m) * 7 + (c + D[d][1] * m);
                    return true;
                }
            }
        }
    }
    return false;
}

static void eval_wordle_row(int row, const char *guess) {
    bool used[5] = {0};
    for (int i = 0; i < 5; i++) {
        g_wl_hist[row][i] = guess[i];
        if (guess[i] == g_wl_target[i]) { g_wl_eval[row][i] = 2; used[i] = true; }
        else g_wl_eval[row][i] = 0;
    }
    for (int i = 0; i < 5; i++) {
        if (g_wl_eval[row][i] == 2) continue;
        for (int j = 0; j < 5; j++) {
            if (!used[j] && guess[i] == g_wl_target[j]) {
                g_wl_eval[row][i] = 1; used[j] = true; break;
            }
        }
    }
    g_wl_hist[row][5] = '\0';
}

static void host_apply_action(int seat, const char *op, int a, int b) {
    if (g_api->k_strcmp(op, "rematch") == 0) {
        host_reset_game(g_sel_game);
        return;
    }
    if (g_winner != 0 || !g_p2p_peer_ok) return;

    if (g_sel_game == GAME_BATTLESHIP && g_api->k_strcmp(op, "shoot") == 0) {
        if (seat != g_turn || a < 0 || a >= 10 || b < 0 || b >= 10) return;
        uint8_t *tgt = (seat == 1) ? g_bs_p2 : g_bs_p1;
        int idx = b * 10 + a;
        if (tgt[idx] >= 2) return;
        if (tgt[idx] == 1) {
            tgt[idx] = 3;
            if (seat == 1) g_bs_left2--; else g_bs_left1--;
            mp_copy(g_note, seat == 1 ? "P1 ACERTOU um navio!" : "P2 ACERTOU um navio!", sizeof(g_note));
        } else {
            tgt[idx] = 2;
            mp_copy(g_note, seat == 1 ? "P1 agua. Vez de P2." : "P2 agua. Vez de P1.", sizeof(g_note));
            g_turn = (seat == 1) ? 2 : 1;
        }
        if (g_bs_left2 == 0) { g_winner = 1; g_s1++; g_api->k_strcpy(g_status_str, "finished"); mp_copy(g_note, "P1 VENCEU Batalha Naval!", sizeof(g_note)); }
        if (g_bs_left1 == 0) { g_winner = 2; g_s2++; g_api->k_strcpy(g_status_str, "finished"); mp_copy(g_note, "P2 VENCEU Batalha Naval!", sizeof(g_note)); }
        g_seq++;
    } else if (g_sel_game == GAME_TICTACTOE && g_api->k_strcmp(op, "move") == 0) {
        if (seat != g_turn || a < 0 || a >= 9 || g_ttt[a] != 0) return;
        g_ttt[a] = (uint8_t)seat;
        if (ttt_check_win((uint8_t)seat)) {
            g_winner = seat; if (seat == 1) g_s1++; else g_s2++;
            mp_copy(g_status_str, "finished", sizeof(g_status_str));
            mp_copy(g_note, seat == 1 ? "P1 (X) VENCEU!" : "P2 (O) VENCEU!", sizeof(g_note));
        } else {
            bool full = true;
            for (int i = 0; i < 9; i++) if (!g_ttt[i]) full = false;
            if (full) { g_winner = 3; mp_copy(g_status_str, "finished", sizeof(g_status_str)); mp_copy(g_note, "EMPATE (Velha)!", sizeof(g_note)); }
            else { g_turn = (seat == 1) ? 2 : 1; mp_copy(g_note, g_turn == 1 ? "Vez de P1 (X)." : "Vez de P2 (O).", sizeof(g_note)); }
        }
        g_seq++;
    } else if (g_sel_game == GAME_CONNECT4 && g_api->k_strcmp(op, "drop") == 0) {
        if (seat != g_turn || a < 0 || a >= 7) return;
        int row = -1;
        for (int r = 5; r >= 0; r--) if (g_c4[r * 7 + a] == 0) { row = r; break; }
        if (row < 0) return;
        g_c4[row * 7 + a] = (uint8_t)seat;
        if (c4_check_win((uint8_t)seat)) {
            g_winner = seat; if (seat == 1) g_s1++; else g_s2++;
            mp_copy(g_status_str, "finished", sizeof(g_status_str));
            mp_copy(g_note, seat == 1 ? "P1 (Verm) VENCEU!" : "P2 (Amar) VENCEU!", sizeof(g_note));
        } else {
            g_turn = (seat == 1) ? 2 : 1;
            mp_copy(g_note, g_turn == 1 ? "Vez de P1 (Verm)." : "Vez de P2 (Amar).", sizeof(g_note));
        }
        g_seq++;
    } else if (g_sel_game == GAME_SNAKE && g_api->k_strcmp(op, "dir") == 0) {
        int nd = a & 3;
        int *cur = (seat == 1) ? &g_sn1_dir : &g_sn2_dir;
        if (!((nd == 0 && *cur == 1) || (nd == 1 && *cur == 0) ||
              (nd == 2 && *cur == 3) || (nd == 3 && *cur == 2))) {
            *cur = nd;
        }
    } else if (g_sel_game == GAME_REVERSI && g_api->k_strcmp(op, "rev") == 0) {
        if (seat != g_turn) return;
        if (rev_flip_check(b, a, (uint8_t)seat, true) <= 0) return;
        int next = (seat == 1) ? 2 : 1;
        if (rev_has_move((uint8_t)next)) g_turn = next;
        else if (!rev_has_move((uint8_t)seat)) {
            int c1 = 0, c2 = 0;
            for (int i = 0; i < 64; i++) { if (g_rev[i] == 1) c1++; else if (g_rev[i] == 2) c2++; }
            g_winner = (c1 > c2) ? 1 : (c2 > c1) ? 2 : 3;
            if (g_winner == 1) g_s1++; else if (g_winner == 2) g_s2++;
            mp_copy(g_status_str, "finished", sizeof(g_status_str));
            mp_copy(g_note, g_winner == 1 ? "P1 VENCEU Reversi!" : g_winner == 2 ? "P2 VENCEU Reversi!" : "EMPATE!", sizeof(g_note));
        }
        g_seq++;
    } else if (g_sel_game == GAME_PEG && g_api->k_strcmp(op, "peg") == 0) {
        if (seat != g_turn || a < 0 || a >= 49 || b < 0 || b >= 49) return;
        int r1 = a / 7, c1 = a % 7, r2 = b / 7, c2 = b % 7;
        if (g_peg[a] != 1 || g_peg[b] != 0) return;
        int dr = r2 - r1, dc = c2 - c1;
        if (!((dr == 0 && (dc == 2 || dc == -2)) || (dc == 0 && (dr == 2 || dr == -2)))) return;
        int mid = ((r1 + r2) / 2) * 7 + (c1 + c2) / 2;
        if (g_peg[mid] != 1) return;
        g_peg[a] = 0; g_peg[mid] = 0; g_peg[b] = 1;
        if (seat == 1) g_s1++; else g_s2++;
        int rem = 0;
        for (int i = 0; i < 49; i++) if (g_peg[i] == 1) rem++;
        if (rem <= 1) { g_winner = seat; mp_copy(g_status_str, "finished", sizeof(g_status_str)); mp_copy(g_note, "Resta Um COMPLETO!", sizeof(g_note)); }
        else { g_turn = (seat == 1) ? 2 : 1; mp_copy(g_note, "Salto OK! Proximo turno.", sizeof(g_note)); }
        g_seq++;
    } else if (g_sel_game == GAME_HANGMAN && g_api->k_strcmp(op, "ltr") == 0) {
        if (seat != g_turn || a < 'A' || a > 'Z') return;
        uint32_t bit = 1U << (uint32_t)(a - 'A');
        if (g_hm_used_mask & bit) return;
        g_hm_used_mask |= bit;
        bool hit = false;
        for (int i = 0; g_hm_word[i]; i++) if (g_hm_word[i] == (char)a) hit = true;
        if (!hit) { if (seat == 1) g_hm_err1++; else g_hm_err2++; g_turn = (seat == 1) ? 2 : 1; }
        bool done = true;
        for (int i = 0; g_hm_word[i]; i++) if (!(g_hm_used_mask & (1U << (uint32_t)(g_hm_word[i] - 'A')))) done = false;
        if (done) { g_winner = seat; if (seat == 1) g_s1++; else g_s2++; mp_copy(g_status_str, "finished", sizeof(g_status_str)); mp_copy(g_note, "Palavra descoberta!", sizeof(g_note)); }
        else if (g_hm_err1 >= 6 || g_hm_err2 >= 6) {
            g_winner = (g_hm_err1 >= 6) ? 2 : 1;
            if (g_winner == 1) g_s1++; else g_s2++;
            mp_copy(g_status_str, "finished", sizeof(g_status_str));
            mp_copy(g_note, "Fim de jogo! Palavra: ", sizeof(g_note));
            mp_cat(g_note, g_hm_word, sizeof(g_note));
        }
        g_seq++;
    } else if (g_sel_game == GAME_WORDLE && g_api->k_strcmp(op, "wl") == 0) {
        if (seat != g_turn || g_wl_rows >= 4) return;
        char w[6];
        for (int i = 0; i < 5; i++) w[i] = g_wl_guess[i];
        w[5] = '\0';
        eval_wordle_row(g_wl_rows, w);
        g_wl_rows++;
        g_wl_guess[0] = '\0';
        if (g_api->k_strcmp(w, g_wl_target) == 0) {
            g_winner = seat; if (seat == 1) g_s1++; else g_s2++;
            mp_copy(g_status_str, "finished", sizeof(g_status_str));
            mp_copy(g_note, seat == 1 ? "P1 acertou a palavra!" : "P2 acertou a palavra!", sizeof(g_note));
        } else if (g_wl_rows >= 4) {
            g_winner = 3; mp_copy(g_status_str, "finished", sizeof(g_status_str));
            mp_copy(g_note, "Fim! Era: ", sizeof(g_note));
            mp_cat(g_note, g_wl_target, sizeof(g_note));
        } else {
            g_turn = (seat == 1) ? 2 : 1;
        }
        g_seq++;
    }
}

static void host_tick_snake(void) {
    if (g_sel_game != GAME_SNAKE || g_winner != 0 || !g_p2p_peer_ok) return;
    static const int DX[4] = { 0, 0, -1, 1 };
    static const int DY[4] = { -1, 1, 0, 0 };
    pt_t h1 = { g_sn1[0].x + DX[g_sn1_dir], g_sn1[0].y + DY[g_sn1_dir] };
    pt_t h2 = { g_sn2[0].x + DX[g_sn2_dir], g_sn2[0].y + DY[g_sn2_dir] };
    bool d1 = (h1.x < 0 || h1.x >= 30 || h1.y < 0 || h1.y >= 18);
    bool d2 = (h2.x < 0 || h2.x >= 30 || h2.y < 0 || h2.y >= 18);
    for (int i = 0; i < g_sn1_len; i++) {
        if (g_sn1[i].x == h1.x && g_sn1[i].y == h1.y) d1 = true;
        if (g_sn1[i].x == h2.x && g_sn1[i].y == h2.y) d2 = true;
    }
    for (int i = 0; i < g_sn2_len; i++) {
        if (g_sn2[i].x == h1.x && g_sn2[i].y == h1.y) d1 = true;
        if (g_sn2[i].x == h2.x && g_sn2[i].y == h2.y) d2 = true;
    }
    if (d1 && d2) { g_winner = 3; mp_copy(g_status_str, "finished", sizeof(g_status_str)); mp_copy(g_note, "Colisao dupla! Empate.", sizeof(g_note)); g_seq++; return; }
    if (d1) { g_winner = 2; g_s2++; mp_copy(g_status_str, "finished", sizeof(g_status_str)); mp_copy(g_note, "P2 VENCEU Snake Arena!", sizeof(g_note)); g_seq++; return; }
    if (d2) { g_winner = 1; g_s1++; mp_copy(g_status_str, "finished", sizeof(g_status_str)); mp_copy(g_note, "P1 VENCEU Snake Arena!", sizeof(g_note)); g_seq++; return; }

    bool e1 = (h1.x == g_sn_food.x && h1.y == g_sn_food.y);
    bool e2 = (h2.x == g_sn_food.x && h2.y == g_sn_food.y);
    int n1 = e1 && g_sn1_len < 30 ? g_sn1_len + 1 : g_sn1_len;
    int n2 = e2 && g_sn2_len < 30 ? g_sn2_len + 1 : g_sn2_len;
    for (int i = n1 - 1; i > 0; i--) g_sn1[i] = g_sn1[i - 1];
    for (int i = n2 - 1; i > 0; i--) g_sn2[i] = g_sn2[i - 1];
    g_sn1[0] = h1; g_sn1_len = n1;
    g_sn2[0] = h2; g_sn2_len = n2;
    if (e1 || e2) {
        g_sn_food.x = (int)(mp_rand() % 30U);
        g_sn_food.y = (int)(mp_rand() % 18U);
    }
    g_seq++;
}

/* ---------------- Compact UDP P2P Wire Protocol (<= 480 bytes) ---------------- */
static void p2p_send_state_pkt(void) {
    if (!g_p2p_is_host || !g_p2p_peer_ok || !g_p2p_bound) return;
    char pkt[496];
    mp_copy(pkt, "P2P|S|", sizeof(pkt));
    mp_cat_int(pkt, g_sel_game, sizeof(pkt)); mp_cat(pkt, "|", sizeof(pkt));
    mp_cat_int(pkt, g_turn, sizeof(pkt));     mp_cat(pkt, "|", sizeof(pkt));
    mp_cat_int(pkt, g_winner, sizeof(pkt));   mp_cat(pkt, "|", sizeof(pkt));
    mp_cat_int(pkt, g_s1, sizeof(pkt));       mp_cat(pkt, "|", sizeof(pkt));
    mp_cat_int(pkt, g_s2, sizeof(pkt));       mp_cat(pkt, "|", sizeof(pkt));
    mp_cat_int(pkt, g_seq, sizeof(pkt));      mp_cat(pkt, "|", sizeof(pkt));
    mp_cat(pkt, g_p1_name, sizeof(pkt));      mp_cat(pkt, "|", sizeof(pkt));
    mp_cat(pkt, g_p2_name, sizeof(pkt));      mp_cat(pkt, "|", sizeof(pkt));

    int l = (int)g_api->k_strlen(pkt);
    if (g_sel_game == GAME_BATTLESHIP) {
        /* P2 sees g_bs_p2 as MYBOARD and fog-masked g_bs_p1 as ENEMY */
        for (int i = 0; i < 100 && l + 1 < 490; i++) pkt[l++] = (char)('0' + g_bs_p2[i]);
        pkt[l++] = ':';
        for (int i = 0; i < 100 && l + 1 < 490; i++) pkt[l++] = (char)('0' + (g_bs_p1[i] >= 2 ? g_bs_p1[i] : 0));
        pkt[l++] = ':';
        pkt[l] = '\0';
        mp_cat_int(pkt, g_bs_left1, sizeof(pkt)); mp_cat(pkt, ",", sizeof(pkt)); mp_cat_int(pkt, g_bs_left2, sizeof(pkt));
        /* Sync local host view too */
        for (int i = 0; i < 100; i++) {
            g_bs_my[i] = g_bs_p1[i];
            g_bs_en[i] = (g_bs_p2[i] >= 2) ? g_bs_p2[i] : 0;
        }
    } else if (g_sel_game == GAME_TICTACTOE) {
        for (int i = 0; i < 9; i++) pkt[l++] = (char)('0' + g_ttt[i]);
        pkt[l] = '\0';
    } else if (g_sel_game == GAME_CONNECT4) {
        for (int i = 0; i < 42; i++) pkt[l++] = (char)('0' + g_c4[i]);
        pkt[l] = '\0';
    } else if (g_sel_game == GAME_REVERSI) {
        for (int i = 0; i < 64; i++) pkt[l++] = (char)('0' + g_rev[i]);
        pkt[l] = '\0';
    } else if (g_sel_game == GAME_PEG) {
        for (int i = 0; i < 49; i++) pkt[l++] = (char)('0' + g_peg[i]);
        pkt[l] = '\0';
    } else if (g_sel_game == GAME_SNAKE) {
        pkt[l] = '\0';
        mp_cat_int(pkt, g_sn_food.x, sizeof(pkt)); mp_cat(pkt, ",", sizeof(pkt)); mp_cat_int(pkt, g_sn_food.y, sizeof(pkt));
        mp_cat(pkt, ";", sizeof(pkt));
        for (int i = 0; i < g_sn1_len; i++) {
            mp_cat_int(pkt, g_sn1[i].x, sizeof(pkt)); mp_cat(pkt, ",", sizeof(pkt)); mp_cat_int(pkt, g_sn1[i].y, sizeof(pkt));
            mp_cat(pkt, i + 1 < g_sn1_len ? "." : ";", sizeof(pkt));
        }
        for (int i = 0; i < g_sn2_len; i++) {
            mp_cat_int(pkt, g_sn2[i].x, sizeof(pkt)); mp_cat(pkt, ",", sizeof(pkt)); mp_cat_int(pkt, g_sn2[i].y, sizeof(pkt));
            if (i + 1 < g_sn2_len) mp_cat(pkt, ".", sizeof(pkt));
        }
    } else if (g_sel_game == GAME_HANGMAN) {
        pkt[l] = '\0';
        mp_cat(pkt, g_hm_word, sizeof(pkt)); mp_cat(pkt, ":", sizeof(pkt));
        char mb[16]; g_api->k_utoa(g_hm_used_mask, mb, 16); mp_cat(pkt, mb, sizeof(pkt));
        mp_cat(pkt, ":", sizeof(pkt)); mp_cat_int(pkt, g_hm_err1, sizeof(pkt));
        mp_cat(pkt, ":", sizeof(pkt)); mp_cat_int(pkt, g_hm_err2, sizeof(pkt));
    } else if (g_sel_game == GAME_WORDLE) {
        pkt[l] = '\0';
        mp_cat(pkt, g_wl_target, sizeof(pkt)); mp_cat(pkt, ":", sizeof(pkt));
        mp_cat_int(pkt, g_wl_rows, sizeof(pkt));
        for (int r = 0; r < g_wl_rows && r < 4; r++) {
            mp_cat(pkt, ":", sizeof(pkt));
            mp_cat(pkt, g_wl_hist[r], sizeof(pkt));
            mp_cat(pkt, ",", sizeof(pkt));
            char ev[6]; for (int j = 0; j < 5; j++) ev[j] = (char)('0' + g_wl_eval[r][j]); ev[5] = '\0';
            mp_cat(pkt, ev, sizeof(pkt));
        }
    }
    mp_cat(pkt, "|", sizeof(pkt));
    mp_cat(pkt, g_note, sizeof(pkt));

    uint16_t plen = (uint16_t)g_api->k_strlen(pkt);
    if (plen > 500U) plen = 500U;
    (void)g_api->net_udp_send(g_p2p_peer_ip, P2P_UDP_PORT, P2P_UDP_PORT, pkt, plen, false);
}

static void p2p_parse_snake_list(const char *s, pt_t *pts, int *out_len) {
    int cnt = 0, cur = 0, x = 0;
    bool gx = false, hd = false;
    for (int i = 0; s[i] && cnt < 32; i++) {
        char c = s[i];
        if (c >= '0' && c <= '9') { cur = cur * 10 + (c - '0'); hd = true; }
        else if (c == ',') { x = cur; cur = 0; gx = hd; hd = false; }
        else if (c == '.') { if (gx && hd) { pts[cnt++] = (pt_t){x, cur}; } cur = 0; gx = hd = false; }
    }
    if (gx && hd && cnt < 32) pts[cnt++] = (pt_t){x, cur};
    *out_len = cnt;
}

static void p2p_poll_udp(void) {
    if (!g_p2p_bound) return;
    uint32_t sip = 0;
    uint16_t sport = 0;
    uint8_t buf[516];
    int n;
    int budget = 6;
    while (budget-- > 0 && (n = g_api->net_udp_recv(&sip, &sport, buf, 510U)) > 0) {
        buf[n] = '\0';
        char *s = (char *)buf;
        if (g_api->k_strncmp(s, "P2P|", 4) != 0) continue;
        if (sip == g_api->net_get_config()->ip) continue;

        /* Split up to 12 fields on '|' */
        char *f[12] = {0};
        int fc = 0;
        f[fc++] = s;
        for (int i = 0; i < n && fc < 12; i++) {
            if (s[i] == '|') { s[i] = '\0'; f[fc++] = &s[i + 1]; }
        }
        if (fc < 2) continue;
        char typ = f[1][0];

        if (typ == 'B' && fc >= 4) {
            /* Discovery beacon: P2P|B|<game_idx>|<nick> */
            int g = g_api->k_atoi(f[2]);
            if (g < 0 || g >= NUM_MP_GAMES) g = 0;
            int found = -1;
            for (int i = 0; i < g_lobby_cnt; i++) if (g_lobby[i].ip == sip) { found = i; break; }
            if (found < 0 && g_lobby_cnt < 8) found = g_lobby_cnt++;
            if (found >= 0) {
                lobby_item_t *it = &g_lobby[found];
                it->ip = sip;
                it->game_idx = g;
                it->last_ms = g_api->timer_get_ms();
                g_api->k_format_ip(sip, it->code);
                mp_copy(it->game, G_IDS[g], sizeof(it->game));
                mp_copy(it->p1, f[3], sizeof(it->p1));
                mp_copy(it->p2, "Livre", sizeof(it->p2));
                mp_copy(it->cap, "1/2", sizeof(it->cap));
            }
        } else if (typ == 'J' && g_p2p_is_host && fc >= 3) {
            /* Client join: P2P|J|<nick> */
            g_p2p_peer_ip = sip;
            g_p2p_peer_ok = true;
            mp_copy(g_p2_name, f[2], sizeof(g_p2_name));
            mp_copy(g_status_str, "playing", sizeof(g_status_str));
            mp_copy(g_note, g_p2_name, sizeof(g_note));
            mp_cat(g_note, " conectou direto P2P! Vez de P1.", sizeof(g_note));
            mp_push_chat("Sistema: Amigo conectado P2P!");
            host_reset_game(g_sel_game);
            p2p_send_state_pkt();
            g_api->hda_play_sfx(920, 40);
        } else if (typ == 'A' && g_p2p_is_host && fc >= 5) {
            /* Client action: P2P|A|<op>|<a>|<b>|<opt_word> */
            if (fc >= 6 && g_sel_game == GAME_WORDLE) mp_copy(g_wl_guess, f[5], sizeof(g_wl_guess));
            host_apply_action(2, f[2], g_api->k_atoi(f[3]), g_api->k_atoi(f[4]));
            p2p_send_state_pkt();
            g_api->hda_play_sfx(740, 22);
        } else if (typ == 'C' && fc >= 3) {
            char line[68];
            mp_copy(line, g_p2p_is_host ? g_p2_name : g_p1_name, sizeof(line));
            mp_cat(line, ": ", sizeof(line));
            mp_cat(line, f[2], sizeof(line));
            mp_push_chat(line);
        } else if (typ == 'Q') {
            if (g_p2p_peer_ip == sip) {
                g_p2p_peer_ok = false;
                mp_copy(g_note, "Parceiro P2P saiu da sala.", sizeof(g_note));
                mp_copy(g_status_str, "waiting", sizeof(g_status_str));
            }
        } else if (typ == 'S' && !g_p2p_is_host && fc >= 11) {
            /* Host state snapshot */
            g_p2p_peer_ip = sip;
            g_p2p_peer_ok = true;
            g_in_room = true;
            g_seat = 2;
            g_sel_game = g_api->k_atoi(f[2]);
            g_turn     = g_api->k_atoi(f[3]);
            g_winner   = g_api->k_atoi(f[4]);
            g_s1       = g_api->k_atoi(f[5]);
            g_s2       = g_api->k_atoi(f[6]);
            g_seq      = g_api->k_atoi(f[7]);
            mp_copy(g_p1_name, f[8], sizeof(g_p1_name));
            mp_copy(g_p2_name, f[9], sizeof(g_p2_name));
            mp_copy(g_status_str, g_winner ? "finished" : "playing", sizeof(g_status_str));

            const char *pay = f[10];
            if (g_sel_game == GAME_BATTLESHIP) {
                const char *p1 = g_api->k_strchr(pay, ':');
                if (p1) {
                    for (int i = 0; i < 100 && pay[i] && pay[i] != ':'; i++) g_bs_my[i] = (uint8_t)(pay[i] - '0');
                    p1++;
                    for (int i = 0; i < 100 && p1[i] && p1[i] != ':'; i++) g_bs_en[i] = (uint8_t)(p1[i] - '0');
                    const char *p2 = g_api->k_strchr(p1, ':');
                    if (p2) {
                        p2++;
                        g_bs_left1 = g_api->k_atoi(p2);
                        const char *cm = g_api->k_strchr(p2, ',');
                        if (cm) g_bs_left2 = g_api->k_atoi(cm + 1);
                    }
                }
            } else if (g_sel_game == GAME_TICTACTOE) {
                for (int i = 0; i < 9 && pay[i]; i++) g_ttt[i] = (uint8_t)(pay[i] - '0');
                g_ttt_win[0] = g_ttt_win[1] = g_ttt_win[2] = -1;
                (void)ttt_check_win(1); (void)ttt_check_win(2);
            } else if (g_sel_game == GAME_CONNECT4) {
                for (int i = 0; i < 42 && pay[i]; i++) g_c4[i] = (uint8_t)(pay[i] - '0');
                g_c4_win[0] = g_c4_win[1] = g_c4_win[2] = g_c4_win[3] = -1;
                (void)c4_check_win(1); (void)c4_check_win(2);
            } else if (g_sel_game == GAME_REVERSI) {
                for (int i = 0; i < 64 && pay[i]; i++) g_rev[i] = (uint8_t)(pay[i] - '0');
            } else if (g_sel_game == GAME_PEG) {
                for (int i = 0; i < 49 && pay[i]; i++) g_peg[i] = (uint8_t)(pay[i] - '0');
            } else if (g_sel_game == GAME_SNAKE) {
                g_sn_food.x = g_api->k_atoi(pay);
                const char *cm = g_api->k_strchr(pay, ',');
                if (cm) g_sn_food.y = g_api->k_atoi(cm + 1);
                const char *s1 = g_api->k_strchr(pay, ';');
                if (s1) {
                    s1++;
                    p2p_parse_snake_list(s1, g_sn1, &g_sn1_len);
                    const char *s2 = g_api->k_strchr(s1, ';');
                    if (s2) p2p_parse_snake_list(s2 + 1, g_sn2, &g_sn2_len);
                }
            } else if (g_sel_game == GAME_HANGMAN) {
                const char *p1 = g_api->k_strchr(pay, ':');
                if (p1) {
                    int wl = (int)(p1 - pay); if (wl > 15) wl = 15;
                    for (int i = 0; i < wl; i++) g_hm_word[i] = pay[i];
                    g_hm_word[wl] = '\0';
                    p1++;
                    uint32_t m = 0;
                    for (; *p1 && *p1 != ':'; p1++) {
                        int d = (*p1 >= '0' && *p1 <= '9') ? (*p1 - '0') :
                                (*p1 >= 'a' && *p1 <= 'f') ? (*p1 - 'a' + 10) :
                                (*p1 >= 'A' && *p1 <= 'F') ? (*p1 - 'A' + 10) : -1;
                        if (d >= 0) m = (m << 4) | (uint32_t)d;
                    }
                    g_hm_used_mask = m;
                    if (*p1 == ':') {
                        g_hm_err1 = g_api->k_atoi(p1 + 1);
                        const char *p2 = g_api->k_strchr(p1 + 1, ':');
                        if (p2) g_hm_err2 = g_api->k_atoi(p2 + 1);
                    }
                }
            } else if (g_sel_game == GAME_WORDLE) {
                const char *p1 = g_api->k_strchr(pay, ':');
                if (p1) {
                    for (int i = 0; i < 5 && pay[i] && pay[i] != ':'; i++) g_wl_target[i] = pay[i];
                    g_wl_target[5] = '\0';
                    p1++;
                    g_wl_rows = g_api->k_atoi(p1);
                    if (g_wl_rows > 4) g_wl_rows = 4;
                    const char *rp = g_api->k_strchr(p1, ':');
                    for (int r = 0; r < g_wl_rows && rp; r++) {
                        rp++;
                        for (int j = 0; j < 5 && rp[j]; j++) g_wl_hist[r][j] = rp[j];
                        g_wl_hist[r][5] = '\0';
                        const char *ev = g_api->k_strchr(rp, ',');
                        if (ev) { ev++; for (int j = 0; j < 5 && ev[j]; j++) g_wl_eval[r][j] = (uint8_t)(ev[j] - '0'); }
                        rp = g_api->k_strchr(rp, ':');
                    }
                }
            }
            if (fc >= 12) mp_copy(g_note, f[11], sizeof(g_note));
        }
    }
}

static void p2p_start_host(int game_idx) {
    if (!net_ready()) {
        mp_copy(g_note, "Sem rede! Conecte no Wi-Fi ou Cabo para abrir Host P2P.", sizeof(g_note));
        return;
    }
    ensure_p2p_socket();
    if (!g_p2p_bound) { mp_copy(g_note, "Erro ao abrir porta UDP 45678.", sizeof(g_note)); return; }
    g_p2p_active = true;
    g_p2p_is_host = true;
    g_p2p_peer_ok = false;
    g_p2p_peer_ip = 0;
    g_in_room = true;
    g_seat = 1;
    g_s1 = 0; g_s2 = 0; g_chat_cnt = 0;
    mp_copy(g_p1_name, g_nick, sizeof(g_p1_name));
    mp_copy(g_p2_name, "---", sizeof(g_p2_name));
    g_api->k_format_ip(g_api->net_get_config()->ip, g_room_code);
    host_reset_game(game_idx);
    g_p2p_bcast_ms = 0;
    mp_push_chat("Sistema: Host P2P pronto (sem servidor!).");
}

static void p2p_join_ip(uint32_t host_ip) {
    if (!net_ready()) {
        mp_copy(g_note, "Sem rede! Conecte no Wi-Fi antes de entrar P2P.", sizeof(g_note));
        return;
    }
    ensure_p2p_socket();
    g_p2p_active = true;
    g_p2p_is_host = false;
    g_p2p_peer_ip = host_ip;
    g_p2p_peer_ok = true;
    g_in_room = true;
    g_seat = 2;
    g_chat_cnt = 0;
    g_api->k_format_ip(host_ip, g_room_code);
    mp_copy(g_note, "Conectando direto ao Host P2P ", sizeof(g_note));
    mp_cat(g_note, g_room_code, sizeof(g_note));
    mp_cat(g_note, "...", sizeof(g_note));
    char pkt[64];
    mp_copy(pkt, "P2P|J|", sizeof(pkt));
    mp_cat(pkt, g_nick, sizeof(pkt));
    (void)g_api->net_udp_send(host_ip, P2P_UDP_PORT, P2P_UDP_PORT, pkt, (uint16_t)g_api->k_strlen(pkt), false);
}

/* ---------------- Optional Web Server Fallback (OS <-> Browser) ---------------- */
static bool mp_http_get(const char *path_and_query, uint32_t *out_len) {
    *out_len = 0;
    if (!net_ready()) { mp_copy(g_note, "Sem IP de rede! Clique 'Wi-Fi' acima.", sizeof(g_note)); return false; }
    char full_url[320];
    mp_copy(full_url, g_server_url, sizeof(full_url));
    int ulen = (int)g_api->k_strlen(full_url);
    while (ulen > 0 && full_url[ulen - 1] == '/') full_url[--ulen] = '\0';
    mp_cat(full_url, path_and_query, sizeof(full_url));
    if (g_api->k_strncmp(full_url, "https://", 8) == 0) {
        int status = 0;
        bool ok = g_api->net_http_download(full_url, g_resp_buf, MP_RESP_CAP - 1, out_len, &status, true, false);
        g_resp_buf[*out_len] = '\0';
        if (status == 302 || status == 401 || g_api->k_strstr((const char *)g_resp_buf, "<html")) {
            mp_copy(g_note, "Cloud bloqueado (302). Use P2P direto ou LAN :8080!", sizeof(g_note));
            return false;
        }
        return ok;
    }
    const char *p = full_url;
    if (g_api->k_strncmp(p, "http://", 7) == 0) p += 7;
    char host[96]; int hi = 0;
    while (*p && *p != ':' && *p != '/' && hi + 1 < (int)sizeof(host)) host[hi++] = *p++;
    host[hi] = '\0';
    uint16_t port = 80;
    if (*p == ':') { p++; int pv = g_api->k_atoi(p); if (pv > 0 && pv <= 65535) port = (uint16_t)pv; while (*p && *p != '/') p++; }
    const char *req_path = (*p == '/') ? p : "/";
    uint32_t ip = 0; bool lit = false;
    parse_ip4_literal(host, &ip, &lit);
    if (!lit && !g_api->net_dns_resolve(host, &ip, false)) { mp_copy(g_note, "Falha DNS.", sizeof(g_note)); return false; }
    if (!g_api->net_tcp_open(ip, port)) { mp_copy(g_note, "TCP recusado. Use Modo P2P!", sizeof(g_note)); return false; }
    char req[384];
    mp_copy(req, "GET ", sizeof(req)); mp_cat(req, req_path, sizeof(req));
    mp_cat(req, " HTTP/1.0\r\nHost: ", sizeof(req)); mp_cat(req, host, sizeof(req));
    mp_cat(req, "\r\nConnection: close\r\n\r\n", sizeof(req));
    if (!g_api->net_tcp_send(req, (uint16_t)g_api->k_strlen(req))) { g_api->net_tcp_close_conn(); return false; }
    uint32_t tot = 0, t0 = g_api->timer_get_ms();
    while (tot + 1 < MP_RESP_CAP && (g_api->timer_get_ms() - t0) < 2200U) {
        int r = g_api->net_tcp_recv(g_resp_buf + tot, (MP_RESP_CAP - 1U) - tot, 500U);
        if (r > 0) tot += (uint32_t)r;
        else if (!g_api->net_tcp_is_open() || tot > 0) break;
    }
    g_api->net_tcp_close_conn();
    g_resp_buf[tot] = '\0';
    const char *body = g_api->k_strstr((const char *)g_resp_buf, "\r\n\r\n");
    if (body) {
        body += 4;
        uint32_t blen = (uint32_t)g_api->k_strlen(body);
        for (uint32_t i = 0; i <= blen; i++) g_resp_buf[i] = (uint8_t)body[i];
        *out_len = blen;
    } else *out_len = tot;
    return tot > 0;
}

static void parse_srv_state_txt(const char *txt) {
    char line[320]; int pos = 0; bool got_ok = false; int tc = 0;
    for (int i = 0; ; i++) {
        char c = txt[i]; if (c == '\r') continue;
        if (c == '\n' || c == '\0') {
            line[pos] = '\0';
            const char *eq = pos ? g_api->k_strchr(line, '=') : NULL;
            if (eq) {
                char k[24]; int kl = (int)(eq - line); if (kl > 23) kl = 23;
                for (int j = 0; j < kl; j++) k[j] = line[j]; k[kl] = '\0';
                const char *v = eq + 1;
                if (g_api->k_strcmp(k, "OK") == 0) got_ok = (g_api->k_atoi(v) == 1);
                else if (g_api->k_strcmp(k, "ERR") == 0) mp_copy(g_note, v, sizeof(g_note));
                else if (g_api->k_strcmp(k, "PID") == 0) mp_copy(g_pid, v, sizeof(g_pid));
                else if (g_api->k_strcmp(k, "CODE") == 0) mp_copy(g_room_code, v, sizeof(g_room_code));
                else if (g_api->k_strcmp(k, "GAME") == 0) g_sel_game = game_idx_from_str(v);
                else if (g_api->k_strcmp(k, "SEAT") == 0) g_seat = g_api->k_atoi(v);
                else if (g_api->k_strcmp(k, "TURN") == 0) g_turn = g_api->k_atoi(v);
                else if (g_api->k_strcmp(k, "WINNER") == 0) g_winner = g_api->k_atoi(v);
                else if (g_api->k_strcmp(k, "P1") == 0) mp_copy(g_p1_name, v, sizeof(g_p1_name));
                else if (g_api->k_strcmp(k, "P2") == 0) mp_copy(g_p2_name, v, sizeof(g_p2_name));
                else if (g_api->k_strcmp(k, "S1") == 0) g_s1 = g_api->k_atoi(v);
                else if (g_api->k_strcmp(k, "S2") == 0) g_s2 = g_api->k_atoi(v);
                else if (g_api->k_strcmp(k, "NOTE") == 0) mp_copy(g_note, v, sizeof(g_note));
                else if (g_api->k_strcmp(k, "MYBOARD") == 0) for (int idx = 0; idx < 100 && v[idx]; idx++) g_bs_my[idx] = (uint8_t)(v[idx] - '0');
                else if (g_api->k_strcmp(k, "ENEMY") == 0)   for (int idx = 0; idx < 100 && v[idx]; idx++) g_bs_en[idx] = (uint8_t)(v[idx] - '0');
                else if (g_api->k_strcmp(k, "TTT") == 0)     for (int idx = 0; idx < 9 && v[idx]; idx++) g_ttt[idx] = (uint8_t)(v[idx] - '0');
                else if (g_api->k_strcmp(k, "C4") == 0)      for (int idx = 0; idx < 42 && v[idx]; idx++) g_c4[idx] = (uint8_t)(v[idx] - '0');
                else if (g_api->k_strncmp(k, "CHAT", 4) == 0 && tc < 4) mp_copy(g_chat_log[tc++], v, 68);
            }
            pos = 0; if (c == '\0') break;
        } else if (pos + 1 < (int)sizeof(line)) line[pos++] = c;
    }
    if (got_ok) { g_in_room = true; g_chat_cnt = tc; }
}

static void srv_lobby_refresh(void) {
    if (g_busy) return; g_busy = true; uint32_t n = 0;
    if (mp_http_get("/api/mp/lobby?format=txt", &n)) {
        g_lobby_cnt = 0;
        const char *txt = (const char *)g_resp_buf;
        char line[160]; int pos = 0;
        for (int i = 0; ; i++) {
            char c = txt[i]; if (c == '\r') continue;
            if (c == '\n' || c == '\0') {
                line[pos] = '\0';
                if (pos > 3 && line[0] == 'R' && g_lobby_cnt < 8) {
                    const char *eq = g_api->k_strchr(line, '=');
                    if (eq) {
                        const char *v = eq + 1;
                        lobby_item_t *it = &g_lobby[g_lobby_cnt]; mp_zero(it, sizeof(*it));
                        int fld = 0, fi = 0;
                        for (int j = 0; v[j]; j++) {
                            if (v[j] == '|') { fld++; fi = 0; continue; }
                            if (fld == 0 && fi < 7) it->code[fi++] = v[j];
                            else if (fld == 1 && fi < 15) it->game[fi++] = v[j];
                            else if (fld == 3 && fi < 7) it->cap[fi++] = v[j];
                            else if (fld == 4 && fi < 17) it->p1[fi++] = v[j];
                            else if (fld == 5 && fi < 17) it->p2[fi++] = v[j];
                        }
                        it->game_idx = game_idx_from_str(it->game);
                        if (it->code[0]) g_lobby_cnt++;
                    }
                }
                pos = 0; if (c == '\0') break;
            } else if (pos + 1 < (int)sizeof(line)) line[pos++] = c;
        }
        mp_copy(g_note, "Lobby Web atualizado!", sizeof(g_note));
    }
    g_busy = false;
}

static void srv_join(int game_idx, const char *code_opt) {
    if (game_idx > 3) { mp_copy(g_note, "Este jogo roda em P2P direto (sem servidor)!", sizeof(g_note)); return; }
    if (g_busy) return; g_busy = true;
    char en[64], er[24], q[256];
    mp_url_enc(g_nick, en, sizeof(en));
    mp_url_enc(code_opt ? code_opt : g_room_in, er, sizeof(er));
    mp_copy(q, "/api/mp/join?format=txt&game=", sizeof(q)); mp_cat(q, G_IDS[game_idx], sizeof(q));
    mp_cat(q, "&name=", sizeof(q)); mp_cat(q, en, sizeof(q));
    if (er[0]) { mp_cat(q, "&room=", sizeof(q)); mp_cat(q, er, sizeof(q)); }
    uint32_t n = 0;
    if (mp_http_get(q, &n)) { parse_srv_state_txt((const char *)g_resp_buf); g_next_poll_ms = g_api->timer_get_ms() + 300U; }
    g_busy = false;
}

static void do_action(const char *op, int a, int b) {
    if (g_p2p_active) {
        if (g_p2p_is_host) {
            host_apply_action(1, op, a, b);
            p2p_send_state_pkt();
        } else if (g_p2p_peer_ok) {
            char pkt[80];
            mp_copy(pkt, "P2P|A|", sizeof(pkt));
            mp_cat(pkt, op, sizeof(pkt)); mp_cat(pkt, "|", sizeof(pkt));
            mp_cat_int(pkt, a, sizeof(pkt)); mp_cat(pkt, "|", sizeof(pkt));
            mp_cat_int(pkt, b, sizeof(pkt));
            if (g_sel_game == GAME_WORDLE) { mp_cat(pkt, "|", sizeof(pkt)); mp_cat(pkt, g_wl_guess, sizeof(pkt)); g_wl_guess[0] = '\0'; }
            (void)g_api->net_udp_send(g_p2p_peer_ip, P2P_UDP_PORT, P2P_UDP_PORT, pkt, (uint16_t)g_api->k_strlen(pkt), false);
        }
        g_api->hda_play_sfx(780, 22);
        return;
    }
    if (!g_in_room || g_busy) return;
    g_busy = true;
    char q[192];
    mp_copy(q, "/api/mp/do?format=txt&room=", sizeof(q)); mp_cat(q, g_room_code, sizeof(q));
    mp_cat(q, "&pid=", sizeof(q)); mp_cat(q, g_pid, sizeof(q));
    mp_cat(q, "&op=", sizeof(q)); mp_cat(q, op, sizeof(q));
    mp_cat(q, "&a=", sizeof(q)); mp_cat_int(q, a, sizeof(q));
    mp_cat(q, "&b=", sizeof(q)); mp_cat_int(q, b, sizeof(q));
    uint32_t n = 0;
    if (mp_http_get(q, &n)) parse_srv_state_txt((const char *)g_resp_buf);
    g_busy = false;
}

static void do_send_chat(void) {
    if (!g_in_room || !g_chat_in[0]) return;
    if (g_p2p_active) {
        char line[68], pkt[96];
        mp_copy(line, g_nick, sizeof(line)); mp_cat(line, ": ", sizeof(line)); mp_cat(line, g_chat_in, sizeof(line));
        mp_push_chat(line);
        if (g_p2p_peer_ok) {
            mp_copy(pkt, "P2P|C|", sizeof(pkt)); mp_cat(pkt, g_chat_in, sizeof(pkt));
            (void)g_api->net_udp_send(g_p2p_peer_ip, P2P_UDP_PORT, P2P_UDP_PORT, pkt, (uint16_t)g_api->k_strlen(pkt), false);
        }
        g_chat_in[0] = '\0';
        return;
    }
    if (g_busy) return; g_busy = true;
    char et[160], q[280];
    mp_url_enc(g_chat_in, et, sizeof(et));
    mp_copy(q, "/api/mp/do?format=txt&op=chat&room=", sizeof(q)); mp_cat(q, g_room_code, sizeof(q));
    mp_cat(q, "&pid=", sizeof(q)); mp_cat(q, g_pid, sizeof(q));
    mp_cat(q, "&text=", sizeof(q)); mp_cat(q, et, sizeof(q));
    uint32_t n = 0;
    if (mp_http_get(q, &n)) { parse_srv_state_txt((const char *)g_resp_buf); g_chat_in[0] = '\0'; }
    g_busy = false;
}

static void do_leave_room(void) {
    if (g_p2p_active) {
        if (g_p2p_peer_ok) {
            (void)g_api->net_udp_send(g_p2p_peer_ip, P2P_UDP_PORT, P2P_UDP_PORT, "P2P|Q|1", 7, false);
        }
        g_p2p_active = false; g_p2p_peer_ok = false; g_p2p_is_host = false;
    } else if (g_in_room && g_room_code[0]) {
        char q[160];
        mp_copy(q, "/api/mp/do?op=leave&room=", sizeof(q)); mp_cat(q, g_room_code, sizeof(q));
        mp_cat(q, "&pid=", sizeof(q)); mp_cat(q, g_pid, sizeof(q));
        uint32_t n = 0; (void)mp_http_get(q, &n);
    }
    g_in_room = false; g_seat = 0; g_winner = 0;
    if (g_net_mode == MODE_SERVER) srv_lobby_refresh();
}

/* ---------------- Responsive UI Drawing ---------------- */
static void compute_layout(int cx, int cy, int cw, int ch, mp_layout_t *l) {
    l->mode_p2p_x = cx + 14;
    l->mode_srv_x = cx + 132;
    l->btn3_x     = cx + cw - 70;
    l->btn2_x     = l->btn3_x - 62;
    l->btn1_x     = l->btn2_x - 68;
    l->addr_x     = cx + 258;
    l->addr_w     = l->btn1_x - 6 - l->addr_x;
    if (l->addr_w < 96) l->addr_w = 96;

    l->ota_w  = 46; l->ota_x  = cx + cw - 16 - l->ota_w;
    l->wifi_w = 54; l->wifi_x = l->ota_x - 5 - l->wifi_w;
    l->conn_w = 90; l->conn_x = l->wifi_x - 5 - l->conn_w;
    l->nick_x = cx + 80;
    l->nick_w = 108;
    l->room_lbl_x = l->nick_x + l->nick_w + 8;
    l->room_x     = l->room_lbl_x + 42;
    l->room_w     = l->conn_x - 8 - l->room_x;
    if (l->room_w < 56) l->room_w = 56;
    if (l->room_w > 110) l->room_w = 110;

    l->card_w   = (cw - 32) / 2;
    l->list_y   = cy + 286;
    l->list_h   = ch - 314;
    if (l->list_h < 90) l->list_h = 90;
    l->max_rows = (l->list_h - 32) / 25;
    if (l->max_rows < 2) l->max_rows = 2;
    if (l->max_rows > 6) l->max_rows = 6;
}

static void btn(int x, int y, int w, int h, const char *lbl, uint32_t bg, uint32_t bd, uint32_t fg) {
    g_api->gfx_fill_rounded_rect(x, y, w, h, 3, bg);
    g_api->gfx_rect(x, y, w, h, bd);
    g_api->gfx_fill_rect(x + 1, y + 1, 3, h - 2, bd);
    int tw = (int)g_api->k_strlen(lbl) * 8;
    g_api->gfx_draw_text_bold(x + (w - tw) / 2, y + (h - 14) / 2, lbl, fg);
}

static void draw_field(int x, int y, int w, int h, const char *txt, bool active) {
    g_api->gfx_fill_rect(x, y, w, h, active ? RGB(239,246,255) : RGB(255,255,255));
    g_api->gfx_rect(x, y, w, h, active ? RGB(37,99,235) : RGB(148,163,184));
    char disp[96];
    int len = (int)g_api->k_strlen(txt);
    int maxc = (w - (active ? 18 : 10)) / 8;
    if (maxc < 4) maxc = 4;
    if (maxc > 90) maxc = 90;
    if (len > maxc) mp_copy(disp, txt + (len - maxc), maxc + 1);
    else mp_copy(disp, txt, maxc + 1);
    if (active) mp_cat(disp, "_", sizeof(disp));
    g_api->gfx_set_clip(x + 2, y + 1, w - 4, h - 2);
    g_api->gfx_draw_text(x + 5, y + (h - 12) / 2, disp, RGB(15,23,42));
    g_api->gfx_reset_clip();
}

static void draw_lobby(int cx, int cy, int cw, int ch) {
    mp_layout_t l; compute_layout(cx, cy, cw, ch, &l);

    /* Mode & Address Bar */
    g_api->gfx_fill_rect(cx + 8, cy + 6, cw - 16, 62, RGB(255,255,255));
    g_api->gfx_rect(cx + 8, cy + 6, cw - 16, 62, RGB(203,213,225));
    bool p2p = (g_net_mode == MODE_P2P);
    btn(l.mode_p2p_x, cy + 10, 114, 20, "P2P Direto", p2p ? RGB(220,252,231) : RGB(241,245,249), p2p ? RGB(22,163,74) : RGB(148,163,184), p2p ? RGB(21,128,61) : RGB(51,65,85));
    btn(l.mode_srv_x, cy + 10, 118, 20, "Modo Web",   !p2p ? RGB(219,234,254) : RGB(241,245,249), !p2p ? RGB(37,99,235) : RGB(148,163,184), !p2p ? RGB(30,58,138) : RGB(51,65,85));
    draw_field(l.addr_x, cy + 10, l.addr_w, 20, p2p ? g_peer_ip_in : g_server_url, g_edit_field == EDIT_ADDR);

    if (p2p) {
        btn(l.btn1_x, cy + 10, 62, 20, "Entrar",  RGB(219,234,254), RGB(37,99,235),  RGB(30,58,138));
        btn(l.btn2_x, cy + 10, 56, 20, "Scan",    RGB(204,251,241), RGB(13,148,136), RGB(17,94,89));
        btn(l.btn3_x, cy + 10, 58, 20, "Host",    RGB(220,252,231), RGB(22,163,74),  RGB(21,128,61));
    } else {
        btn(l.btn1_x, cy + 10, 62, 20, "Cloud",   RGB(219,234,254), RGB(37,99,235),  RGB(30,58,138));
        btn(l.btn2_x, cy + 10, 56, 20, "QEMU",    RGB(204,251,241), RGB(13,148,136), RGB(17,94,89));
        btn(l.btn3_x, cy + 10, 58, 20, "LAN",     RGB(237,233,254), RGB(124,58,237), RGB(91,33,182));
    }

    g_api->gfx_draw_text_bold(cx + 14, cy + 41, "Apelido:", RGB(15,23,42));
    draw_field(l.nick_x, cy + 38, l.nick_w, 20, g_nick, g_edit_field == EDIT_NAME);
    g_api->gfx_draw_text_bold(l.room_lbl_x, cy + 41, p2p ? "IP:" : "Sala:", RGB(15,23,42));
    char myip[20];
    if (net_ready()) g_api->k_format_ip(g_api->net_get_config()->ip, myip);
    else mp_copy(myip, "Offline", sizeof(myip));
    draw_field(l.room_x, cy + 38, l.room_w, 20, p2p ? myip : g_room_in, !p2p && g_edit_field == EDIT_ROOM);

    btn(l.conn_x, cy + 38, l.conn_w, 20, net_ready() ? "Atualizar" : "Conectar",
        net_ready() ? RGB(220,252,231) : RGB(254,243,199),
        net_ready() ? RGB(22,163,74)   : RGB(217,119,6),
        net_ready() ? RGB(21,128,61)   : RGB(146,64,14));
    btn(l.wifi_x, cy + 38, l.wifi_w, 20, "Wi-Fi", RGB(224,242,254), RGB(2,132,199), RGB(12,74,110));
    btn(l.ota_x,  cy + 38, l.ota_w,  20, "OTA",   RGB(241,245,249), RGB(100,116,139), RGB(30,41,59));

    /* 8 Genuine MIT GitHub C Ports (2x4 grid) */
    for (int i = 0; i < NUM_MP_GAMES; i++) {
        int col = i % 2, row = i / 2;
        int gx = cx + 10 + col * (l.card_w + 10);
        int gy = cy + 74 + row * 51;
        g_api->gfx_fill_rect(gx, gy, l.card_w, 46, RGB(255,255,255));
        g_api->gfx_rect(gx, gy, l.card_w, 46, g_sel_game == i ? G_COLS[i] : RGB(203,213,225));
        g_api->gfx_fill_rect(gx, gy, 5, 46, G_COLS[i]);
        g_api->gfx_set_clip(gx + 7, gy + 2, l.card_w - 94, 22);
        g_api->gfx_draw_text_bold(gx + 11, gy + 6, G_TITLES[i], RGB(15,23,42));
        g_api->gfx_set_clip(gx + 7, gy + 24, l.card_w - 14, 18);
        g_api->gfx_draw_text(gx + 11, gy + 26, G_REPOS[i], RGB(71,85,105));
        g_api->gfx_reset_clip();
        btn(gx + l.card_w - 82, gy + 4, 76, 19, p2p ? "Host P2P" : "Jogar", G_BGS[i], G_COLS[i], G_FGS[i]);
    }

    /* Active Peers / Rooms List */
    g_api->gfx_fill_rect(cx + 8, l.list_y, cw - 16, l.list_h, RGB(255,255,255));
    g_api->gfx_rect(cx + 8, l.list_y, cw - 16, l.list_h, RGB(203,213,225));
    g_api->gfx_draw_text_bold(cx + 16, l.list_y + 7,
        p2p ? "Peers P2P na LAN (UDP :45678 - SEM SERVIDOR!):" : "Salas no Servidor Web (OS <-> Navegador):",
        RGB(30,58,138));
    if (g_lobby_cnt == 0) {
        if (p2p) {
            g_api->gfx_draw_text(cx + 16, l.list_y + 28, "Nenhum Host P2P detectado ainda na rede local.", RGB(71,85,105));
            g_api->gfx_draw_text(cx + 16, l.list_y + 46, "Clique 'Host P2P' em 1 PC ou digite o IP acima e 'Entrar'.", RGB(100,116,139));
        } else {
            g_api->gfx_draw_text(cx + 16, l.list_y + 30, "Nenhuma sala aberta. Clique 'Jogar' acima ou abra /mp no navegador.", RGB(71,85,105));
        }
    } else {
        int show = g_lobby_cnt > l.max_rows ? l.max_rows : g_lobby_cnt;
        for (int i = 0; i < show; i++) {
            int ry = l.list_y + 28 + i * 25;
            lobby_item_t *r = &g_lobby[i];
            g_api->gfx_fill_rect(cx + 14, ry, cw - 30, 22, RGB(248,250,252));
            g_api->gfx_rect(cx + 14, ry, cw - 30, 22, RGB(226,232,240));
            char rowtxt[84];
            mp_copy(rowtxt, r->code, sizeof(rowtxt)); mp_cat(rowtxt, " | ", sizeof(rowtxt));
            mp_cat(rowtxt, r->game, sizeof(rowtxt));  mp_cat(rowtxt, " | ", sizeof(rowtxt));
            mp_cat(rowtxt, r->p1, sizeof(rowtxt));
            g_api->gfx_set_clip(cx + 18, ry + 2, cw - 114, 18);
            g_api->gfx_draw_text(cx + 20, ry + 4, rowtxt, RGB(15,23,42));
            g_api->gfx_reset_clip();
            btn(cx + cw - 86, ry + 1, 66, 20, "Entrar", RGB(219,234,254), RGB(37,99,235), RGB(30,58,138));
        }
    }

    g_api->gfx_fill_rect(cx + 8, cy + ch - 23, cw - 16, 18, RGB(226,232,240));
    g_api->gfx_set_clip(cx + 10, cy + ch - 23, cw - 20, 18);
    g_api->gfx_draw_text_bold(cx + 14, cy + ch - 21, g_note, RGB(30,58,138));
    g_api->gfx_reset_clip();
}

static void draw_match(int cx, int cy, int cw, int ch) {
    /* Top HUD */
    g_api->gfx_fill_rect(cx + 8, cy + 6, cw - 16, 34, RGB(15,23,42));
    char hdr[80];
    mp_copy(hdr, g_p2p_active ? "P2P " : "Web ", sizeof(hdr));
    mp_cat(hdr, g_room_code, sizeof(hdr)); mp_cat(hdr, " | ", sizeof(hdr));
    mp_cat(hdr, g_p1_name, sizeof(hdr)); mp_cat(hdr, "(", sizeof(hdr)); mp_cat_int(hdr, g_s1, sizeof(hdr));
    mp_cat(hdr, ") x ", sizeof(hdr)); mp_cat(hdr, g_p2_name, sizeof(hdr));
    mp_cat(hdr, "(", sizeof(hdr)); mp_cat_int(hdr, g_s2, sizeof(hdr)); mp_cat(hdr, ")", sizeof(hdr));
    g_api->gfx_set_clip(cx + 12, cy + 8, cw - 180, 28);
    g_api->gfx_draw_text_bold(cx + 16, cy + 15, hdr, RGB(248,250,252));
    g_api->gfx_reset_clip();

    btn(cx + cw - 156, cy + 10, 74, 24, "Revanche", RGB(220,252,231), RGB(22,163,74), RGB(21,128,61));
    btn(cx + cw - 76,  cy + 10, 62, 24, "Sair",     RGB(254,226,226), RGB(220,38,38), RGB(153,27,27));

    uint32_t st_col = g_winner ? RGB(22,163,74) : (g_turn == g_seat ? RGB(37,99,235) : RGB(71,85,105));
    g_api->gfx_fill_rect(cx + 8, cy + 44, cw - 16, 22, st_col);
    g_api->gfx_set_clip(cx + 10, cy + 44, cw - 20, 22);
    g_api->gfx_draw_text_bold(cx + 14, cy + 48, g_note, RGB(255,255,255));
    g_api->gfx_reset_clip();

    int ay = cy + 72;
    if (g_sel_game == GAME_BATTLESHIP) {
        int gx1 = cx + (cw - 484) / 2; if (gx1 < cx + 14) gx1 = cx + 14;
        int gx2 = gx1 + 274, gy = ay + 18;
        g_api->gfx_draw_text_bold(gx1, ay, "MINHA FROTA", RGB(15,23,42));
        g_api->gfx_draw_text_bold(gx2, ay, "RADAR INIMIGO", RGB(185,28,28));
        for (int r = 0; r < 10; r++) {
            for (int c = 0; c < 10; c++) {
                uint8_t mv = g_bs_my[r * 10 + c];
                uint32_t mcol = mv == 3 ? RGB(220,38,38) : mv == 2 ? RGB(203,213,225) : mv == 1 ? RGB(71,85,105) : RGB(186,230,253);
                g_api->gfx_fill_rect(gx1 + c * 21, gy + r * 21, 20, 20, mcol);
                uint8_t ev = g_bs_en[r * 10 + c];
                uint32_t ecol = ev == 3 ? RGB(239,68,68) : ev == 2 ? RGB(148,163,184) : RGB(12,74,110);
                g_api->gfx_fill_rect(gx2 + c * 21, gy + r * 21, 20, 20, ecol);
            }
        }
    } else if (g_sel_game == GAME_TICTACTOE) {
        int cs = 78, bx = cx + (cw - 3 * cs) / 2, by = ay + 14;
        for (int i = 0; i < 9; i++) {
            int x = bx + (i % 3) * cs, y = by + (i / 3) * cs;
            bool w = (g_ttt_win[0] == i || g_ttt_win[1] == i || g_ttt_win[2] == i);
            g_api->gfx_fill_rect(x, y, cs - 4, cs - 4, w ? RGB(187,247,208) : RGB(255,255,255));
            g_api->gfx_rect(x, y, cs - 4, cs - 4, RGB(30,58,138));
            if (g_ttt[i] == 1) {
                g_api->gfx_line(x + 14, y + 14, x + cs - 18, y + cs - 18, RGB(220,38,38));
                g_api->gfx_line(x + cs - 18, y + 14, x + 14, y + cs - 18, RGB(220,38,38));
            } else if (g_ttt[i] == 2) {
                g_api->gfx_fill_circle(x + 37, y + 37, 22, RGB(37,99,235));
                g_api->gfx_fill_circle(x + 37, y + 37, 15, w ? RGB(187,247,208) : RGB(255,255,255));
            }
        }
    } else if (g_sel_game == GAME_CONNECT4) {
        int cs = 42, bx = cx + (cw - 7 * cs) / 2, by = ay + 10;
        g_api->gfx_fill_rounded_rect(bx - 6, by - 4, 7 * cs + 12, 6 * cs + 8, 6, RGB(30,64,175));
        for (int r = 0; r < 6; r++) for (int c = 0; c < 7; c++) {
            int idx = r * 7 + c;
            uint32_t col = g_c4[idx] == 1 ? RGB(239,68,68) : g_c4[idx] == 2 ? RGB(250,204,21) : RGB(241,245,249);
            g_api->gfx_fill_circle(bx + c * cs + 21, by + r * cs + 21, 16, col);
        }
    } else if (g_sel_game == GAME_REVERSI) {
        int cs = 32, bx = cx + (cw - 8 * cs) / 2, by = ay + 8;
        for (int r = 0; r < 8; r++) for (int c = 0; c < 8; c++) {
            int x = bx + c * cs, y = by + r * cs;
            g_api->gfx_fill_rect(x, y, cs - 1, cs - 1, RGB(21,128,61));
            uint8_t v = g_rev[r * 8 + c];
            if (v) g_api->gfx_fill_circle(x + cs / 2, y + cs / 2, 11, v == 1 ? RGB(15,23,42) : RGB(248,250,252));
        }
    } else if (g_sel_game == GAME_PEG) {
        int cs = 36, bx = cx + (cw - 7 * cs) / 2, by = ay + 10;
        for (int r = 0; r < 7; r++) for (int c = 0; c < 7; c++) {
            int idx = r * 7 + c; uint8_t v = g_peg[idx];
            if (v == 2) continue;
            int x = bx + c * cs, y = by + r * cs;
            g_api->gfx_fill_rounded_rect(x, y, cs - 4, cs - 4, 5, g_peg_sel == idx ? RGB(254,240,138) : RGB(217,119,6));
            g_api->gfx_fill_circle(x + 16, y + 16, v == 1 ? 10 : 6, v == 1 ? RGB(15,23,42) : RGB(120,53,15));
        }
    } else if (g_sel_game == GAME_HANGMAN) {
        char mask[40]; int p = 0;
        for (int i = 0; g_hm_word[i] && p < 34; i++) {
            bool got = g_winner || (g_hm_used_mask & (1U << (uint32_t)(g_hm_word[i] - 'A')));
            mask[p++] = got ? g_hm_word[i] : '_'; mask[p++] = ' ';
        }
        mask[p] = '\0';
        g_api->gfx_draw_text_scale(cx + 120, ay + 24, mask, RGB(15,23,42), 2);
        char er[48]; mp_copy(er, "Erros P1: ", sizeof(er)); mp_cat_int(er, g_hm_err1, sizeof(er));
        mp_cat(er, "/6   |   Erros P2: ", sizeof(er)); mp_cat_int(er, g_hm_err2, sizeof(er)); mp_cat(er, "/6", sizeof(er));
        g_api->gfx_draw_text_bold(cx + 160, ay + 80, er, RGB(185,28,28));
        /* Touch A-Z Keyboard */
        int kx0 = cx + 52, ky0 = ay + 120;
        for (int i = 0; i < 26; i++) {
            int col = i % 9, row = i / 9;
            bool used = (g_hm_used_mask & (1U << (uint32_t)i)) != 0;
            char ch[2] = { (char)('A' + i), '\0' };
            btn(kx0 + col * 58, ky0 + row * 42, 52, 34, ch,
                used ? RGB(203,213,225) : RGB(219,234,254),
                used ? RGB(100,116,139) : RGB(37,99,235),
                used ? RGB(100,116,139) : RGB(30,58,138));
        }
    } else if (g_sel_game == GAME_WORDLE) {
        int bx = cx + (cw - 240) / 2, by = ay + 14;
        for (int r = 0; r < 4; r++) {
            for (int c = 0; c < 5; c++) {
                uint32_t bg = RGB(255,255,255);
                if (r < g_wl_rows) bg = g_wl_eval[r][c] == 2 ? RGB(34,197,94) : g_wl_eval[r][c] == 1 ? RGB(250,204,21) : RGB(148,163,184);
                g_api->gfx_fill_rect(bx + c * 48, by + r * 48, 44, 44, bg);
                g_api->gfx_rect(bx + c * 48, by + r * 48, 44, 44, RGB(71,85,105));
                char ch[2] = { 0, 0 };
                if (r < g_wl_rows) ch[0] = g_wl_hist[r][c];
                else if (r == g_wl_rows && c < (int)g_api->k_strlen(g_wl_guess)) ch[0] = g_wl_guess[c];
                if (ch[0]) g_api->gfx_draw_text_scale(bx + c * 48 + 14, by + r * 48 + 8, ch, RGB(15,23,42), 2);
            }
        }
        g_api->gfx_draw_text_bold(cx + (cw - 320) / 2, by + 206, "Digite 5 letras + Enter (ex: MOTOR)", RGB(30,58,138));
    } else {
        /* Snake Arena 30x18 + Touch D-Pad */
        int ax = cx + (cw - 524) / 2; if (ax < cx + 14) ax = cx + 14;
        int ay_b = ay + 10, cs = 13;
        g_api->gfx_fill_rect(ax, ay_b, 30 * cs, 18 * cs, RGB(15,23,42));
        g_api->gfx_fill_circle(ax + g_sn_food.x * cs + 6, ay_b + g_sn_food.y * cs + 6, 5, RGB(239,68,68));
        for (int i = 0; i < g_sn1_len; i++) g_api->gfx_fill_rect(ax + g_sn1[i].x * cs + 1, ay_b + g_sn1[i].y * cs + 1, cs - 2, cs - 2, RGB(34,197,94));
        for (int i = 0; i < g_sn2_len; i++) g_api->gfx_fill_rect(ax + g_sn2[i].x * cs + 1, ay_b + g_sn2[i].y * cs + 1, cs - 2, cs - 2, RGB(249,115,22));
        int dx = ax + 408, dy = ay + 48;
        btn(dx + 38, dy,      36, 36, "^", RGB(219,234,254), RGB(37,99,235), RGB(30,58,138));
        btn(dx,      dy + 40, 36, 36, "<", RGB(219,234,254), RGB(37,99,235), RGB(30,58,138));
        btn(dx + 38, dy + 80, 36, 36, "v", RGB(219,234,254), RGB(37,99,235), RGB(30,58,138));
        btn(dx + 76, dy + 40, 36, 36, ">", RGB(219,234,254), RGB(37,99,235), RGB(30,58,138));
    }

    /* Chat Strip */
    int chy = cy + ch - 80;
    g_api->gfx_fill_rect(cx + 8, chy, cw - 16, 50, RGB(255,255,255));
    g_api->gfx_rect(cx + 8, chy, cw - 16, 50, RGB(203,213,225));
    for (int i = 0; i < g_chat_cnt && i < 3; i++) {
        g_api->gfx_draw_text(cx + 14, chy + 4 + i * 15, g_chat_log[i], RGB(30,41,59));
    }
    draw_field(cx + 8, cy + ch - 25, cw - 92, 20, g_chat_in, g_edit_field == EDIT_CHAT);
    btn(cx + cw - 78, cy + ch - 25, 70, 20, "Enviar", RGB(219,234,254), RGB(37,99,235), RGB(30,58,138));
}

int aex_main(const aex_api_t *api, int op, int a, int b, int c, int d, const void *ptr) {
    g_api = api;

    if (op == AEX_OP_INIT) {
        if (!g_init) {
            mp_zero(g_bs_my, sizeof(g_bs_my)); mp_zero(g_bs_en, sizeof(g_bs_en));
            init_reversi_board(); init_peg_board();
            ensure_p2p_socket();
            g_init = true;
        }
        return 1;
    }

    if (op == AEX_OP_DRAW) {
        g_api->gfx_fill_rect(a, b, c, d, RGB(241,245,249));
        if (!g_in_room) draw_lobby(a, b, c, d);
        else            draw_match(a, b, c, d);
        return 1;
    }

    if (op == AEX_OP_TICK) {
        uint32_t now = (uint32_t)a;
        bool redrew = false;
        if (g_net_mode == MODE_P2P && net_ready()) {
            ensure_p2p_socket();
            int prev_cnt = g_lobby_cnt, prev_seq = g_seq;
            p2p_poll_udp();
            if (g_lobby_cnt != prev_cnt || g_seq != prev_seq) redrew = true;
            if (g_p2p_active && g_p2p_is_host) {
                if (!g_p2p_peer_ok && (int32_t)(now - g_p2p_bcast_ms) >= 0) {
                    g_p2p_bcast_ms = now + 1200U;
                    char bc[48];
                    mp_copy(bc, "P2P|B|", sizeof(bc));
                    mp_cat_int(bc, g_sel_game, sizeof(bc));
                    mp_cat(bc, "|", sizeof(bc));
                    mp_cat(bc, g_nick, sizeof(bc));
                    (void)g_api->net_udp_send(0xFFFFFFFFU, P2P_UDP_PORT, P2P_UDP_PORT, bc, (uint16_t)g_api->k_strlen(bc), true);
                }
                if (g_p2p_peer_ok && g_sel_game == GAME_SNAKE && (int32_t)(now - g_p2p_snake_ms) >= 0) {
                    g_p2p_snake_ms = now + 220U;
                    host_tick_snake();
                    p2p_send_state_pkt();
                    redrew = true;
                }
                if (g_p2p_peer_ok && (int32_t)(now - g_p2p_sync_ms) >= 0) {
                    g_p2p_sync_ms = now + 1200U;
                    p2p_send_state_pkt();
                }
            }
            return redrew ? 1 : 0;
        }
        /* Server Web mode polling */
        if (g_in_room && !g_p2p_active) {
            mouse_state_t ms; g_api->mouse_peek_state(&ms);
            if (!ms.left_down && (int32_t)(now - g_next_poll_ms) >= 0) {
                g_next_poll_ms = now + 950U;
                char q[160];
                mp_copy(q, "/api/mp/state?format=txt&room=", sizeof(q)); mp_cat(q, g_room_code, sizeof(q));
                mp_cat(q, "&pid=", sizeof(q)); mp_cat(q, g_pid, sizeof(q));
                uint32_t n = 0; if (mp_http_get(q, &n)) { parse_srv_state_txt((const char *)g_resp_buf); return 1; }
            }
        }
        return 0;
    }

    if (op == AEX_OP_MOUSE) {
        const mouse_state_t *ms = (const mouse_state_t *)ptr;
        if (!ms || !ms->left_pressed) return 0;
        int cx = a, cy = b, cw = c, ch = d, mx = ms->x, my = ms->y;

        if (!g_in_room) {
            mp_layout_t l; compute_layout(cx, cy, cw, ch, &l);
            bool p2p = (g_net_mode == MODE_P2P);
            g_edit_field = EDIT_NONE;
            if (my >= cy + 10 && my < cy + 30) {
                if (mx >= l.mode_p2p_x && mx < l.mode_p2p_x + 114) { g_net_mode = MODE_P2P; g_lobby_cnt = 0; ensure_p2p_socket(); mp_copy(g_note, "Modo P2P ativo (UDP :45678, sem servidor central).", sizeof(g_note)); return 1; }
                if (mx >= l.mode_srv_x && mx < l.mode_srv_x + 118) { g_net_mode = MODE_SERVER; g_lobby_cnt = 0; mp_copy(g_note, "Modo Web ativo (use ota_server.py :8080 para jogar com navegador).", sizeof(g_note)); return 1; }
                if (mx >= l.addr_x && mx < l.addr_x + l.addr_w) { g_edit_field = EDIT_ADDR; return 1; }
                if (p2p) {
                    if (mx >= l.btn1_x && mx < l.btn1_x + 62) {
                        uint32_t ip = 0; bool ok = false; parse_ip4_literal(g_peer_ip_in, &ip, &ok);
                        if (ok) p2p_join_ip(ip); else mp_copy(g_note, "IP invalido! Ex: 192.168.1.15", sizeof(g_note));
                        return 1;
                    }
                    if (mx >= l.btn2_x && mx < l.btn2_x + 56) { ensure_p2p_socket(); p2p_poll_udp(); mp_copy(g_note, "Escutando beacons P2P na LAN (:45678)...", sizeof(g_note)); return 1; }
                    if (mx >= l.btn3_x && mx < l.btn3_x + 58) { p2p_start_host(g_sel_game); return 1; }
                } else {
                    if (mx >= l.btn1_x && mx < l.btn1_x + 62) { mp_copy(g_server_url, CLOUD_URL_DEFAULT, sizeof(g_server_url)); return 1; }
                    if (mx >= l.btn2_x && mx < l.btn2_x + 56) { mp_copy(g_server_url, "http://10.0.2.2:3000", sizeof(g_server_url)); return 1; }
                    if (mx >= l.btn3_x && mx < l.btn3_x + 58) {
                        uint32_t gw = g_api->net_get_config()->gateway; char gip[20];
                        if (gw) g_api->k_format_ip(gw, gip); else mp_copy(gip, "192.168.1.1", sizeof(gip));
                        mp_copy(g_server_url, "http://", sizeof(g_server_url)); mp_cat(g_server_url, gip, sizeof(g_server_url)); mp_cat(g_server_url, ":8080", sizeof(g_server_url));
                        return 1;
                    }
                }
            }
            if (my >= cy + 38 && my < cy + 58) {
                if (mx >= l.nick_x && mx < l.nick_x + l.nick_w) { g_edit_field = EDIT_NAME; return 1; }
                if (!p2p && mx >= l.room_x && mx < l.room_x + l.room_w) { g_edit_field = EDIT_ROOM; return 1; }
                if (mx >= l.conn_x && mx < l.conn_x + l.conn_w) {
                    if (!net_ready()) { (void)g_api->net_try_usb_tether(false); (void)g_api->net_dhcp_discover(false); }
                    if (p2p) { ensure_p2p_socket(); p2p_poll_udp(); mp_copy(g_note, net_ready() ? "P2P pronto na LAN!" : "Sem cabo/USB! Clique 'Wi-Fi'.", sizeof(g_note)); }
                    else srv_lobby_refresh();
                    return 1;
                }
                if (mx >= l.wifi_x && mx < l.wifi_x + l.wifi_w) { g_api->gui_open_app(WIN_WIFI); return 1; }
                if (mx >= l.ota_x  && mx < l.ota_x  + l.ota_w)  { g_api->gui_open_app(WIN_NET_OTA); return 1; }
            }
            /* 8 Game Cards */
            for (int i = 0; i < NUM_MP_GAMES; i++) {
                int gx = cx + 10 + (i % 2) * (l.card_w + 10), gy = cy + 74 + (i / 2) * 51;
                if (mx >= gx && mx < gx + l.card_w && my >= gy && my < gy + 46) {
                    g_sel_game = i;
                    if (p2p) p2p_start_host(i);
                    else     srv_join(i, g_room_in[0] ? g_room_in : NULL);
                    return 1;
                }
            }
            /* Peers / Rooms */
            int show = g_lobby_cnt > l.max_rows ? l.max_rows : g_lobby_cnt;
            for (int i = 0; i < show; i++) {
                int ry = l.list_y + 28 + i * 25;
                if (mx >= cx + 14 && mx < cx + cw - 16 && my >= ry && my < ry + 22) {
                    if (p2p) p2p_join_ip(g_lobby[i].ip);
                    else     srv_join(g_lobby[i].game_idx, g_lobby[i].code);
                    return 1;
                }
            }
            return 1;
        }

        /* Match UI clicks */
        if (my >= cy + 10 && my < cy + 34) {
            if (mx >= cx + cw - 156 && mx < cx + cw - 82) { do_action("rematch", 0, 0); return 1; }
            if (mx >= cx + cw - 76  && mx < cx + cw - 14) { do_leave_room(); return 1; }
        }
        if (my >= cy + ch - 25 && my < cy + ch - 5) {
            if (mx >= cx + 8 && mx < cx + cw - 84) { g_edit_field = EDIT_CHAT; return 1; }
            if (mx >= cx + cw - 78 && mx < cx + cw - 8) { do_send_chat(); return 1; }
        }
        g_edit_field = EDIT_NONE;

        int ay = cy + 72;
        if (g_sel_game == GAME_BATTLESHIP) {
            int gx1 = cx + (cw - 484) / 2; if (gx1 < cx + 14) gx1 = cx + 14;
            int gx2 = gx1 + 274, gy = ay + 18;
            if (mx >= gx2 && mx < gx2 + 210 && my >= gy && my < gy + 210) do_action("shoot", (mx - gx2) / 21, (my - gy) / 21);
        } else if (g_sel_game == GAME_TICTACTOE) {
            int cs = 78, bx = cx + (cw - 3 * cs) / 2, by = ay + 14;
            if (mx >= bx && mx < bx + 3 * cs && my >= by && my < by + 3 * cs) do_action("move", ((my - by) / cs) * 3 + (mx - bx) / cs, 0);
        } else if (g_sel_game == GAME_CONNECT4) {
            int cs = 42, bx = cx + (cw - 7 * cs) / 2, by = ay + 10;
            if (mx >= bx && mx < bx + 7 * cs && my >= by && my < by + 6 * cs) do_action("drop", (mx - bx) / cs, 0);
        } else if (g_sel_game == GAME_REVERSI) {
            int cs = 32, bx = cx + (cw - 8 * cs) / 2, by = ay + 8;
            if (mx >= bx && mx < bx + 8 * cs && my >= by && my < by + 8 * cs) do_action("rev", (mx - bx) / cs, (my - by) / cs);
        } else if (g_sel_game == GAME_PEG) {
            int cs = 36, bx = cx + (cw - 7 * cs) / 2, by = ay + 10;
            if (mx >= bx && mx < bx + 7 * cs && my >= by && my < by + 7 * cs) {
                int idx = ((my - by) / cs) * 7 + (mx - bx) / cs;
                if (g_peg[idx] == 1) g_peg_sel = idx;
                else if (g_peg[idx] == 0 && g_peg_sel >= 0) { do_action("peg", g_peg_sel, idx); g_peg_sel = -1; }
            }
        } else if (g_sel_game == GAME_HANGMAN) {
            int kx0 = cx + 52, ky0 = ay + 120;
            for (int i = 0; i < 26; i++) {
                int x = kx0 + (i % 9) * 58, y = ky0 + (i / 9) * 42;
                if (mx >= x && mx < x + 52 && my >= y && my < y + 34) { do_action("ltr", 'A' + i, 0); break; }
            }
        } else if (g_sel_game == GAME_SNAKE) {
            int ax = cx + (cw - 524) / 2; if (ax < cx + 14) ax = cx + 14;
            int dx = ax + 408, dy = ay + 48;
            if (mx >= dx + 38 && mx < dx + 74 && my >= dy && my < dy + 36)       do_action("dir", 0, 0);
            else if (mx >= dx + 38 && mx < dx + 74 && my >= dy + 80 && my < dy + 116) do_action("dir", 1, 0);
            else if (mx >= dx      && mx < dx + 36 && my >= dy + 40 && my < dy + 76)  do_action("dir", 2, 0);
            else if (mx >= dx + 76 && mx < dx + 112 && my >= dy + 40 && my < dy + 76) do_action("dir", 3, 0);
        }
        return 1;
    }

    if (op == AEX_OP_KEY) {
        uint8_t k = (uint8_t)a;
        if (g_edit_field != EDIT_NONE) {
            char *tgt = (g_edit_field == EDIT_ADDR) ? (g_net_mode == MODE_P2P ? g_peer_ip_in : g_server_url) :
                        (g_edit_field == EDIT_NAME) ? g_nick :
                        (g_edit_field == EDIT_ROOM) ? g_room_in : g_chat_in;
            int cap   = (g_edit_field == EDIT_ADDR) ? (g_net_mode == MODE_P2P ? 24 : 144) :
                        (g_edit_field == EDIT_NAME) ? 20 :
                        (g_edit_field == EDIT_ROOM) ? 10 : 64;
            int l = (int)g_api->k_strlen(tgt);
            if (k == '\b') { if (l > 0) tgt[l - 1] = '\0'; return 1; }
            if (k == '\n') { if (g_edit_field == EDIT_CHAT) do_send_chat(); else g_edit_field = EDIT_NONE; return 1; }
            if (k == 27)   { g_edit_field = EDIT_NONE; return 1; }
            if (k >= 32 && k < 127 && l + 1 < cap) { tgt[l] = (char)k; tgt[l + 1] = '\0'; }
            return 1;
        }
        if (g_in_room) {
            if (g_sel_game == GAME_SNAKE) {
                if (k == KEY_UP    || k == 'w' || k == 'W') { do_action("dir", 0, 0); return 1; }
                if (k == KEY_DOWN  || k == 's' || k == 'S') { do_action("dir", 1, 0); return 1; }
                if (k == KEY_LEFT  || k == 'a' || k == 'A') { do_action("dir", 2, 0); return 1; }
                if (k == KEY_RIGHT || k == 'd' || k == 'D') { do_action("dir", 3, 0); return 1; }
            }
            if (g_sel_game == GAME_TICTACTOE && k >= '1' && k <= '9') { do_action("move", (int)(k - '1'), 0); return 1; }
            if (g_sel_game == GAME_CONNECT4 && k >= '1' && k <= '7')  { do_action("drop", (int)(k - '1'), 0); return 1; }
            if (g_sel_game == GAME_HANGMAN && ((k >= 'a' && k <= 'z') || (k >= 'A' && k <= 'Z'))) {
                int ch = (k >= 'a') ? (k - 32) : k; do_action("ltr", ch, 0); return 1;
            }
            if (g_sel_game == GAME_WORDLE) {
                int l = (int)g_api->k_strlen(g_wl_guess);
                if (k == '\b' && l > 0) { g_wl_guess[l - 1] = '\0'; return 1; }
                if (k == '\n' && l == 5) { do_action("wl", 0, 0); return 1; }
                if (((k >= 'a' && k <= 'z') || (k >= 'A' && k <= 'Z')) && l < 5) {
                    g_wl_guess[l] = (char)(k >= 'a' ? k - 32 : k); g_wl_guess[l + 1] = '\0'; return 1;
                }
            }
        }
        return 0;
    }

    return 0;
}
