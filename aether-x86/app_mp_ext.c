/*
 * Aether-x86 OS v3.15 - Genuine Online Multiplayer Ports (apps_aex/MPGAME.AEX)
 *
 * Authentic C ports adapted from real MIT-licensed GitHub multiplayer repositories:
 *   1. Batalha Naval Online   -> gabrielbiasi/batalha-naval-em-c (MIT)
 *   2. Jogo da Velha TCP      -> VPariz/jogo-da-velha-sockets-tcp (MIT)
 *   3. Snake Arena TCP        -> manhminno/Multiplayer-Snake-Game (MIT)
 *   4. Connect Four Online    -> Sakib62/Connect-Four (MIT)
 *
 * Connects to either:
 *   - Free Local ota_server.py  (http://<LAN_IP>:8080 or Gateway:8080)
 *   - Web Studio / Node Server  (HTTP 10.0.2.2:3000 or deployed Cloud HTTPS)
 * Zero mock bots: 100% real PvP against another Aether PC or Web Browser player.
 */
#include "aex_abi.h"
#include "keyboard.h"

#define RGB(r, g, b) ((uint32_t)(((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b)))

#define MP_WIN_W     636
#define MP_WIN_H     456
#define MP_RESP_CAP  4096

#define CLOUD_URL_DEFAULT "https://ais-pre-5qspqelfiowdqglx5pop62-569600990338.us-east5.run.app"

enum {
    GAME_BATTLESHIP = 0,
    GAME_TICTACTOE  = 1,
    GAME_SNAKE      = 2,
    GAME_CONNECT4   = 3,
};

enum {
    EDIT_NONE = 0,
    EDIT_URL  = 1,
    EDIT_NAME = 2,
    EDIT_ROOM = 3,
    EDIT_CHAT = 4,
};

typedef struct {
    char code[8];
    char game[16];
    char status[16];
    char cap[8];
    char p1[18];
    char p2[18];
} lobby_item_t;

typedef struct {
    int url_x, url_w;
    int cloud_x, qemu_x, lan_x;
    int nick_x, nick_w, room_lbl_x, room_x, room_w;
    int conn_x, conn_w, wifi_x, wifi_w, ota_x, ota_w;
    int card_w, list_y, list_h, max_rows;
} lobby_layout_t;

static const aex_api_t *g_api = NULL;
static bool g_init = false;

/* Connection & Identity */
static char g_server_url[144] = "http://10.0.2.2:3000";
static char g_nick[20]        = "AetherPC";
static char g_room_in[10]     = "";
static char g_chat_in[64]     = "";
static int  g_edit_field      = EDIT_NONE;

static int  g_sel_game        = GAME_BATTLESHIP;
static bool g_in_room         = false;
static char g_room_code[10]   = "";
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
static char g_note[88]        = "Conecte Wi-Fi/LAN e escolha 'LAN :8080', 'QEMU' ou 'Cloud'.";
static char g_chat_log[4][68];
static int  g_chat_cnt        = 0;

/* Lobby Cache */
static lobby_item_t g_lobby[8];
static int  g_lobby_cnt       = 0;

/* Game-specific State */
static uint8_t g_bs_my[100];
static uint8_t g_bs_en[100];
static int     g_bs_left1 = 17, g_bs_left2 = 17;

static uint8_t g_ttt[9];
static int     g_ttt_win[3] = { -1, -1, -1 };

static uint8_t g_c4[42];
static int     g_c4_win[4] = { -1, -1, -1, -1 };

typedef struct { int x, y; } pt_t;
static pt_t g_sn1[64], g_sn2[64];
static int  g_sn1_len = 0, g_sn2_len = 0;
static pt_t g_sn_food = { 15, 5 };

/* Network Polling & Buffer */
static uint8_t  g_resp_buf[MP_RESP_CAP];
static uint32_t g_next_poll_ms = 0;
static bool     g_busy         = false;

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
    .title       = "Jogos Online Multiplayer",
    .reserved    = { 0, 0 },
};

/* ---------------- Freestanding Helpers ---------------- */
static void mp_zero(void *dst, size_t n) {
    uint8_t *p = (uint8_t *)dst;
    for (size_t i = 0; i < n; i++) p[i] = 0;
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

static const char *game_id_str(int g) {
    if (g == GAME_TICTACTOE) return "tictactoe";
    if (g == GAME_SNAKE)     return "snake";
    if (g == GAME_CONNECT4)  return "connect4";
    return "battleship";
}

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
    *out_ip = (oct[0] << 24) | (oct[1] << 16) | (oct[2] << 8) | oct[3];
    *is_lit = true;
}

static bool is_html_or_auth_block(int status, const char *body) {
    if (status == 301 || status == 302 || status == 303 || status == 307 ||
        status == 401 || status == 403) {
        return true;
    }
    if (body && (body[0] == '<' ||
                 g_api->k_strstr(body, "<!DOCTYPE") != NULL ||
                 g_api->k_strstr(body, "<html") != NULL ||
                 g_api->k_strstr(body, "__cookie_check") != NULL)) {
        return true;
    }
    return false;
}

/*
 * Fast direct HTTP/1.0 GET via raw TCP socket when URL is http://host[:port]/...
 * Falls back to net_http_download (TLS 1.2) when URL starts with https://
 */
static bool mp_http_get(const char *path_and_query, uint32_t *out_len) {
    *out_len = 0;
    if (!g_api->net_link_up() || g_api->net_get_config()->ip == 0) {
        mp_copy(g_note, "Sem IP de rede! Clique 'Wi-Fi' ou 'Conectar' acima.", sizeof(g_note));
        return false;
    }

    char full_url[320];
    mp_copy(full_url, g_server_url, sizeof(full_url));
    int ulen = (int)g_api->k_strlen(full_url);
    while (ulen > 0 && full_url[ulen - 1] == '/') full_url[--ulen] = '\0';
    mp_cat(full_url, path_and_query, sizeof(full_url));

    /* Use kernel TLS 1.2 downloader for HTTPS */
    if (g_api->k_strncmp(full_url, "https://", 8) == 0) {
        int status = 0;
        bool ok = g_api->net_http_download(full_url, g_resp_buf, MP_RESP_CAP - 1, out_len, &status, true, false);
        g_resp_buf[*out_len] = '\0';
        if (is_html_or_auth_block(status, (const char *)g_resp_buf)) {
            mp_copy(g_note, "Cloud bloqueado sem login (302)! Use 'LAN' + ota_server.py.", sizeof(g_note));
            return false;
        }
        if (!ok) {
            mp_copy(g_note, "Falha HTTPS TLS 1.2 (verifique Wi-Fi/DNS/gateway).", sizeof(g_note));
            return false;
        }
        return true;
    }

    /* Fast plain HTTP over raw TCP */
    const char *p = full_url;
    if (g_api->k_strncmp(p, "http://", 7) == 0) p += 7;
    char host[96];
    int hi = 0;
    while (*p && *p != ':' && *p != '/' && hi + 1 < (int)sizeof(host)) host[hi++] = *p++;
    host[hi] = '\0';
    uint16_t port = 80;
    if (*p == ':') {
        p++;
        int pv = g_api->k_atoi(p);
        if (pv > 0 && pv <= 65535) port = (uint16_t)pv;
        while (*p && *p != '/') p++;
    }
    const char *req_path = (*p == '/') ? p : "/";

    uint32_t ip = 0;
    bool lit = false;
    parse_ip4_literal(host, &ip, &lit);
    if (!lit) {
        if (!g_api->net_dns_resolve(host, &ip, false)) {
            mp_copy(g_note, "Falha DNS! Verifique o endereco ou use IP local.", sizeof(g_note));
            return false;
        }
    }

    if (!g_api->net_tcp_open(ip, port)) {
        mp_copy(g_note, "TCP recusado (", sizeof(g_note));
        mp_cat(g_note, g_api->net_get_last_tcp_err(), sizeof(g_note));
        mp_cat(g_note, "). Rode ota_server.py!", sizeof(g_note));
        return false;
    }

    char req[384];
    mp_copy(req, "GET ", sizeof(req));
    mp_cat(req, req_path, sizeof(req));
    mp_cat(req, " HTTP/1.0\r\nHost: ", sizeof(req));
    mp_cat(req, host, sizeof(req));
    mp_cat(req, "\r\nConnection: close\r\n\r\n", sizeof(req));

    if (!g_api->net_tcp_send(req, (uint16_t)g_api->k_strlen(req))) {
        g_api->net_tcp_close_conn();
        mp_copy(g_note, "Erro ao enviar requisicao TCP.", sizeof(g_note));
        return false;
    }

    uint32_t tot = 0;
    uint32_t t0 = g_api->timer_get_ms();
    while (tot + 1 < MP_RESP_CAP && (g_api->timer_get_ms() - t0) < 2500U) {
        int r = g_api->net_tcp_recv(g_resp_buf + tot, (MP_RESP_CAP - 1U) - tot, 600U);
        if (r > 0) {
            tot += (uint32_t)r;
        } else {
            if (!g_api->net_tcp_is_open()) break;
            if (tot > 0) break;
        }
    }
    g_api->net_tcp_close_conn();
    g_resp_buf[tot] = '\0';
    if (tot == 0) {
        mp_copy(g_note, "Servidor sem resposta TCP.", sizeof(g_note));
        return false;
    }

    http_resp_meta_t meta;
    g_api->http_parse_headers(g_resp_buf, tot, &meta);

    /* Strip HTTP headers (\r\n\r\n) */
    const char *body = g_api->k_strstr((const char *)g_resp_buf, "\r\n\r\n");
    if (body) {
        body += 4;
        uint32_t blen = (uint32_t)g_api->k_strlen(body);
        for (uint32_t i = 0; i <= blen; i++) g_resp_buf[i] = (uint8_t)body[i];
        *out_len = blen;
    } else {
        *out_len = tot;
    }

    if (is_html_or_auth_block(meta.status, (const char *)g_resp_buf)) {
        mp_copy(g_note, "Servidor retornou HTML/bloqueio! Confira IP:porta.", sizeof(g_note));
        return false;
    }
    return true;
}

/* ---------------- Compact KEY=VALUE Response Parser ---------------- */
static void parse_int_list(const char *s, int *out, int max_n) {
    for (int i = 0; i < max_n; i++) out[i] = -1;
    int idx = 0, cur = 0;
    bool has = false;
    for (int i = 0; s[i] && idx < max_n; i++) {
        if (s[i] >= '0' && s[i] <= '9') {
            cur = cur * 10 + (s[i] - '0');
            has = true;
        } else if (s[i] == ',') {
            if (has) out[idx++] = cur;
            cur = 0; has = false;
        }
    }
    if (has && idx < max_n) out[idx] = cur;
}

static void parse_snake_pts(const char *s, pt_t *pts, int *out_len) {
    int cnt = 0;
    int cur = 0, x = 0;
    bool got_x = false, has_d = false;
    for (int i = 0; s[i] && cnt < 64; i++) {
        char c = s[i];
        if (c >= '0' && c <= '9') {
            cur = cur * 10 + (c - '0');
            has_d = true;
        } else if (c == ',') {
            x = cur; cur = 0; got_x = has_d; has_d = false;
        } else if (c == ';') {
            if (got_x && has_d) { pts[cnt].x = x; pts[cnt].y = cur; cnt++; }
            cur = 0; got_x = false; has_d = false;
        }
    }
    if (got_x && has_d && cnt < 64) { pts[cnt].x = x; pts[cnt].y = cur; cnt++; }
    *out_len = cnt;
}

static void parse_state_txt(const char *txt) {
    char line[320];
    int pos = 0;
    bool got_ok = false;
    int tmp_chat_cnt = 0;

    for (int i = 0; ; i++) {
        char c = txt[i];
        if (c == '\r') continue;
        if (c == '\n' || c == '\0') {
            line[pos] = '\0';
            if (pos > 0) {
                const char *eq = g_api->k_strchr(line, '=');
                if (eq) {
                    int kl = (int)(eq - line);
                    char k[24];
                    if (kl >= (int)sizeof(k)) kl = (int)sizeof(k) - 1;
                    for (int j = 0; j < kl; j++) k[j] = line[j];
                    k[kl] = '\0';
                    const char *v = eq + 1;

                    if (g_api->k_strcmp(k, "OK") == 0) got_ok = (g_api->k_atoi(v) == 1);
                    else if (g_api->k_strcmp(k, "ERR") == 0) mp_copy(g_note, v, sizeof(g_note));
                    else if (g_api->k_strcmp(k, "PID") == 0) mp_copy(g_pid, v, sizeof(g_pid));
                    else if (g_api->k_strcmp(k, "CODE") == 0) mp_copy(g_room_code, v, sizeof(g_room_code));
                    else if (g_api->k_strcmp(k, "GAME") == 0) {
                        if (g_api->k_strcmp(v, "tictactoe") == 0) g_sel_game = GAME_TICTACTOE;
                        else if (g_api->k_strcmp(v, "snake") == 0) g_sel_game = GAME_SNAKE;
                        else if (g_api->k_strcmp(v, "connect4") == 0) g_sel_game = GAME_CONNECT4;
                        else g_sel_game = GAME_BATTLESHIP;
                    }
                    else if (g_api->k_strcmp(k, "STATUS") == 0) mp_copy(g_status_str, v, sizeof(g_status_str));
                    else if (g_api->k_strcmp(k, "SEAT") == 0) g_seat = g_api->k_atoi(v);
                    else if (g_api->k_strcmp(k, "TURN") == 0) g_turn = g_api->k_atoi(v);
                    else if (g_api->k_strcmp(k, "WINNER") == 0) g_winner = g_api->k_atoi(v);
                    else if (g_api->k_strcmp(k, "SEQ") == 0) g_seq = g_api->k_atoi(v);
                    else if (g_api->k_strcmp(k, "P1") == 0) mp_copy(g_p1_name, v, sizeof(g_p1_name));
                    else if (g_api->k_strcmp(k, "S1") == 0) g_s1 = g_api->k_atoi(v);
                    else if (g_api->k_strcmp(k, "P2") == 0) mp_copy(g_p2_name, v, sizeof(g_p2_name));
                    else if (g_api->k_strcmp(k, "S2") == 0) g_s2 = g_api->k_atoi(v);
                    else if (g_api->k_strcmp(k, "NOTE") == 0) mp_copy(g_note, v, sizeof(g_note));
                    else if (g_api->k_strcmp(k, "MYBOARD") == 0) {
                        for (int idx = 0; idx < 100 && v[idx]; idx++) g_bs_my[idx] = (uint8_t)(v[idx] - '0');
                    } else if (g_api->k_strcmp(k, "ENEMY") == 0) {
                        for (int idx = 0; idx < 100 && v[idx]; idx++) g_bs_en[idx] = (uint8_t)(v[idx] - '0');
                    } else if (g_api->k_strcmp(k, "SHIPS") == 0) {
                        int sh[2] = {17, 17};
                        parse_int_list(v, sh, 2);
                        if (sh[0] >= 0) g_bs_left1 = sh[0];
                        if (sh[1] >= 0) g_bs_left2 = sh[1];
                    } else if (g_api->k_strcmp(k, "TTT") == 0) {
                        for (int idx = 0; idx < 9 && v[idx]; idx++) g_ttt[idx] = (uint8_t)(v[idx] - '0');
                    } else if (g_api->k_strcmp(k, "WINLINE") == 0) {
                        parse_int_list(v, g_ttt_win, 3);
                    } else if (g_api->k_strcmp(k, "C4") == 0) {
                        for (int idx = 0; idx < 42 && v[idx]; idx++) g_c4[idx] = (uint8_t)(v[idx] - '0');
                    } else if (g_api->k_strcmp(k, "WINC4") == 0) {
                        parse_int_list(v, g_c4_win, 4);
                    } else if (g_api->k_strcmp(k, "FOOD") == 0) {
                        int fd[2] = {15, 5};
                        parse_int_list(v, fd, 2);
                        if (fd[0] >= 0 && fd[1] >= 0) { g_sn_food.x = fd[0]; g_sn_food.y = fd[1]; }
                    } else if (g_api->k_strcmp(k, "SNAKE1") == 0) {
                        parse_snake_pts(v, g_sn1, &g_sn1_len);
                    } else if (g_api->k_strcmp(k, "SNAKE2") == 0) {
                        parse_snake_pts(v, g_sn2, &g_sn2_len);
                    } else if (g_api->k_strncmp(k, "CHAT", 4) == 0 && tmp_chat_cnt < 4) {
                        mp_copy(g_chat_log[tmp_chat_cnt++], v, 68);
                    }
                }
            }
            pos = 0;
            if (c == '\0') break;
        } else if (pos + 1 < (int)sizeof(line)) {
            line[pos++] = c;
        }
    }
    if (got_ok) {
        g_in_room = true;
        g_chat_cnt = tmp_chat_cnt;
    }
}

static void parse_lobby_txt(const char *txt) {
    char line[160];
    int pos = 0;
    g_lobby_cnt = 0;
    for (int i = 0; ; i++) {
        char c = txt[i];
        if (c == '\r') continue;
        if (c == '\n' || c == '\0') {
            line[pos] = '\0';
            if (pos > 3 && line[0] == 'R' && g_lobby_cnt < 8) {
                const char *eq = g_api->k_strchr(line, '=');
                if (eq) {
                    const char *v = eq + 1;
                    lobby_item_t *it = &g_lobby[g_lobby_cnt];
                    mp_zero(it, sizeof(*it));
                    int fld = 0, fi = 0;
                    for (int j = 0; v[j]; j++) {
                        if (v[j] == '|') { fld++; fi = 0; continue; }
                        if (fld == 0 && fi < 7) it->code[fi++] = v[j];
                        else if (fld == 1 && fi < 15) it->game[fi++] = v[j];
                        else if (fld == 2 && fi < 15) it->status[fi++] = v[j];
                        else if (fld == 3 && fi < 7) it->cap[fi++] = v[j];
                        else if (fld == 4 && fi < 17) it->p1[fi++] = v[j];
                        else if (fld == 5 && fi < 17) it->p2[fi++] = v[j];
                    }
                    if (it->code[0]) g_lobby_cnt++;
                }
            }
            pos = 0;
            if (c == '\0') break;
        } else if (pos + 1 < (int)sizeof(line)) {
            line[pos++] = c;
        }
    }
}

/* ---------------- Actions ---------------- */
static void do_lobby_refresh(void) {
    if (g_busy) return;
    g_busy = true;
    uint32_t n = 0;
    if (mp_http_get("/api/mp/lobby?format=txt", &n)) {
        parse_lobby_txt((const char *)g_resp_buf);
        mp_copy(g_note, "Lobby online! Entre em uma sala ou clique 'Jogar Online >'.", sizeof(g_note));
    }
    g_busy = false;
}

static void do_join_room(int game_idx, const char *code_opt) {
    if (g_busy) return;
    g_busy = true;
    g_sel_game = game_idx;
    char enick[64], eroom[24], q[256];
    mp_url_enc(g_nick, enick, sizeof(enick));
    mp_url_enc(code_opt ? code_opt : g_room_in, eroom, sizeof(eroom));
    mp_copy(q, "/api/mp/join?format=txt&game=", sizeof(q));
    mp_cat(q, game_id_str(game_idx), sizeof(q));
    mp_cat(q, "&name=", sizeof(q));
    mp_cat(q, enick, sizeof(q));
    if (eroom[0]) {
        mp_cat(q, "&room=", sizeof(q));
        mp_cat(q, eroom, sizeof(q));
    }
    uint32_t n = 0;
    if (mp_http_get(q, &n)) {
        g_chat_cnt = 0;
        parse_state_txt((const char *)g_resp_buf);
        g_next_poll_ms = g_api->timer_get_ms() + 300U;
    }
    g_busy = false;
}

static void do_poll_state(void) {
    if (!g_in_room || g_busy || !g_room_code[0]) return;
    g_busy = true;
    char q[160];
    mp_copy(q, "/api/mp/state?format=txt&room=", sizeof(q));
    mp_cat(q, g_room_code, sizeof(q));
    mp_cat(q, "&pid=", sizeof(q));
    mp_cat(q, g_pid, sizeof(q));
    uint32_t n = 0;
    if (mp_http_get(q, &n)) {
        parse_state_txt((const char *)g_resp_buf);
    }
    g_busy = false;
}

static void do_action(const char *op, int a, int b) {
    if (!g_in_room || g_busy) return;
    g_busy = true;
    char nb1[16], nb2[16], q[192];
    g_api->k_itoa(a, nb1);
    g_api->k_itoa(b, nb2);
    mp_copy(q, "/api/mp/do?format=txt&room=", sizeof(q));
    mp_cat(q, g_room_code, sizeof(q));
    mp_cat(q, "&pid=", sizeof(q));
    mp_cat(q, g_pid, sizeof(q));
    mp_cat(q, "&op=", sizeof(q));
    mp_cat(q, op, sizeof(q));
    mp_cat(q, "&a=", sizeof(q));
    mp_cat(q, nb1, sizeof(q));
    mp_cat(q, "&b=", sizeof(q));
    mp_cat(q, nb2, sizeof(q));
    uint32_t n = 0;
    if (mp_http_get(q, &n)) {
        parse_state_txt((const char *)g_resp_buf);
        g_api->hda_play_sfx(780, 28);
    }
    g_busy = false;
}

static void do_send_chat(void) {
    if (!g_in_room || !g_chat_in[0] || g_busy) return;
    g_busy = true;
    char etxt[160], q[280];
    mp_url_enc(g_chat_in, etxt, sizeof(etxt));
    mp_copy(q, "/api/mp/do?format=txt&op=chat&room=", sizeof(q));
    mp_cat(q, g_room_code, sizeof(q));
    mp_cat(q, "&pid=", sizeof(q));
    mp_cat(q, g_pid, sizeof(q));
    mp_cat(q, "&text=", sizeof(q));
    mp_cat(q, etxt, sizeof(q));
    uint32_t n = 0;
    if (mp_http_get(q, &n)) {
        parse_state_txt((const char *)g_resp_buf);
        g_chat_in[0] = '\0';
    }
    g_busy = false;
}

static void do_leave_room(void) {
    if (!g_in_room) return;
    if (!g_busy && g_room_code[0]) {
        char q[160];
        mp_copy(q, "/api/mp/do?op=leave&room=", sizeof(q));
        mp_cat(q, g_room_code, sizeof(q));
        mp_cat(q, "&pid=", sizeof(q));
        mp_cat(q, g_pid, sizeof(q));
        uint32_t n = 0;
        (void)mp_http_get(q, &n);
    }
    g_in_room = false;
    g_room_code[0] = '\0';
    g_pid[0] = '\0';
    g_seat = 0;
    do_lobby_refresh();
}

/* ---------------- Responsive UI Layout & Drawing ---------------- */
static void compute_lobby_layout(int cx, int cy, int cw, int ch, lobby_layout_t *l) {
    /* Top bar row 1: Servidor + [Cloud] [QEMU] [LAN] */
    l->lan_x   = cx + cw - 72;
    l->qemu_x  = l->lan_x - 62;
    l->cloud_x = l->qemu_x - 66;
    l->url_x   = cx + 92;
    l->url_w   = l->cloud_x - 6 - l->url_x;
    if (l->url_w < 120) l->url_w = 120;

    /* Row 2: Apelido + Sala + [Conectar/Atualizar] [Wi-Fi] [OTA] */
    l->ota_w  = 48;
    l->ota_x  = cx + cw - 16 - l->ota_w;
    l->wifi_w = 58;
    l->wifi_x = l->ota_x - 6 - l->wifi_w;
    l->conn_w = 96;
    l->conn_x = l->wifi_x - 6 - l->conn_w;

    l->nick_x = cx + 86;
    int avail_fields = l->conn_x - l->nick_x - 62;
    l->nick_w = (avail_fields * 62) / 100;
    if (l->nick_w < 90) l->nick_w = 90;
    if (l->nick_w > 180) l->nick_w = 180;
    l->room_lbl_x = l->nick_x + l->nick_w + 8;
    l->room_x     = l->room_lbl_x + 44;
    l->room_w     = l->conn_x - 8 - l->room_x;
    if (l->room_w < 54) l->room_w = 54;
    if (l->room_w > 110) l->room_w = 110;

    /* 2x2 Game Cards */
    l->card_w = (cw - 28) / 2;

    /* Active Rooms List */
    l->list_y = cy + 228;
    l->list_h = ch - 256;
    if (l->list_h < 100) l->list_h = 100;
    l->max_rows = (l->list_h - 34) / 28;
    if (l->max_rows < 3) l->max_rows = 3;
    if (l->max_rows > 8) l->max_rows = 8;
}

/*
 * High-contrast Aero tinted button with dark ink text + crisp accent border.
 * Stays 100% legible on both QEMU and Compaq C700 / CCE TF74W TN LCD angles.
 */
static void btn(int x, int y, int w, int h, const char *lbl, uint32_t bg, uint32_t border, uint32_t fg) {
    g_api->gfx_fill_rounded_rect(x, y, w, h, 3, bg);
    g_api->gfx_rect(x, y, w, h, border);
    g_api->gfx_fill_rect(x + 1, y + 1, 3, h - 2, border);
    int tw = (int)g_api->k_strlen(lbl) * 8;
    g_api->gfx_draw_text_bold(x + (w - tw) / 2, y + (h - 14) / 2, lbl, fg);
}

static void draw_field(int x, int y, int w, int h, const char *txt, bool active) {
    g_api->gfx_fill_rect(x, y, w, h, active ? RGB(239, 246, 255) : RGB(255, 255, 255));
    g_api->gfx_rect(x, y, w, h, active ? RGB(37, 99, 235) : RGB(148, 163, 184));
    char disp[96];
    int len = (int)g_api->k_strlen(txt);
    int maxc = (w - (active ? 18 : 10)) / 8;
    if (maxc < 4) maxc = 4;
    if (maxc > 90) maxc = 90;
    if (len > maxc) mp_copy(disp, txt + (len - maxc), maxc + 1);
    else mp_copy(disp, txt, maxc + 1);
    if (active) mp_cat(disp, "_", sizeof(disp));
    g_api->gfx_set_clip(x + 2, y + 1, w - 4, h - 2);
    g_api->gfx_draw_text(x + 5, y + (h - 12) / 2, disp, RGB(15, 23, 42));
    g_api->gfx_reset_clip();
}

static void draw_lobby(int cx, int cy, int cw, int ch) {
    lobby_layout_t l;
    compute_lobby_layout(cx, cy, cw, ch, &l);

    /* Server Bar + Presets */
    g_api->gfx_fill_rect(cx + 10, cy + 8, cw - 20, 62, RGB(255, 255, 255));
    g_api->gfx_rect(cx + 10, cy + 8, cw - 20, 62, RGB(203, 213, 225));
    g_api->gfx_draw_text_bold(cx + 16, cy + 14, "Servidor:", RGB(30, 58, 138));
    draw_field(l.url_x, cy + 11, l.url_w, 20, g_server_url, g_edit_field == EDIT_URL);
    btn(l.cloud_x, cy + 11, 60, 20, "Cloud",  RGB(219, 234, 254), RGB(37, 99, 235),  RGB(30, 58, 138));
    btn(l.qemu_x,  cy + 11, 56, 20, "QEMU",   RGB(204, 251, 241), RGB(13, 148, 136), RGB(17, 94, 89));
    btn(l.lan_x,   cy + 11, 56, 20, "LAN",    RGB(237, 233, 254), RGB(124, 58, 237), RGB(91, 33, 182));

    g_api->gfx_draw_text_bold(cx + 16, cy + 43, "Apelido:", RGB(15, 23, 42));
    draw_field(l.nick_x, cy + 40, l.nick_w, 20, g_nick, g_edit_field == EDIT_NAME);
    g_api->gfx_draw_text_bold(l.room_lbl_x, cy + 43, "Sala:", RGB(15, 23, 42));
    draw_field(l.room_x, cy + 40, l.room_w, 20, g_room_in, g_edit_field == EDIT_ROOM);

    bool online = (g_api->net_link_up() && g_api->net_get_config()->ip != 0);
    btn(l.conn_x, cy + 40, l.conn_w, 20, online ? "Atualizar" : "Conectar",
        online ? RGB(220, 252, 231) : RGB(254, 243, 199),
        online ? RGB(22, 163, 74)   : RGB(217, 119, 6),
        online ? RGB(21, 128, 61)   : RGB(146, 64, 14));
    btn(l.wifi_x, cy + 40, l.wifi_w, 20, "Wi-Fi",
        RGB(224, 242, 254), RGB(2, 132, 199), RGB(12, 74, 110));
    btn(l.ota_x, cy + 40, l.ota_w, 20, "OTA",
        RGB(241, 245, 249), RGB(100, 116, 139), RGB(30, 41, 59));

    /* 4 Genuine GitHub Port Game Cards (2x2) */
    static const char *g_titles[4] = {
        "Batalha Naval Online",
        "Jogo da Velha TCP",
        "Snake Arena TCP",
        "Connect Four Online"
    };
    static const char *g_repos[4] = {
        "gabrielbiasi/batalha-naval-em-c",
        "VPariz/jogo-da-velha-sockets-tcp",
        "manhminno/Multiplayer-Snake-Game",
        "Sakib62/Connect-Four (MIT)"
    };
    static const uint32_t g_bgs[4] = {
        RGB(224, 242, 254), RGB(237, 233, 254), RGB(220, 252, 231), RGB(255, 237, 213)
    };
    static const uint32_t g_cols[4] = {
        RGB(14, 116, 144), RGB(124, 58, 237), RGB(22, 163, 74), RGB(194, 65, 12)
    };
    static const uint32_t g_fgs[4] = {
        RGB(12, 74, 110), RGB(91, 33, 182), RGB(21, 128, 61), RGB(154, 52, 18)
    };

    for (int i = 0; i < 4; i++) {
        int col = i % 2, row = i / 2;
        int gx = cx + 10 + col * (l.card_w + 8);
        int gy = cy + 78 + row * 72;
        g_api->gfx_fill_rect(gx, gy, l.card_w, 64, RGB(255, 255, 255));
        g_api->gfx_rect(gx, gy, l.card_w, 64, g_sel_game == i ? g_cols[i] : RGB(203, 213, 225));
        g_api->gfx_fill_rect(gx, gy, 6, 64, g_cols[i]);
        g_api->gfx_set_clip(gx + 8, gy + 2, l.card_w - 12, 60);
        g_api->gfx_draw_text_bold(gx + 14, gy + 8, g_titles[i], RGB(15, 23, 42));
        g_api->gfx_draw_text(gx + 14, gy + 24, g_repos[i], RGB(71, 85, 105));
        btn(gx + 14, gy + 41, 132, 19, "Jogar Online >", g_bgs[i], g_cols[i], g_fgs[i]);
        g_api->gfx_reset_clip();
    }

    /* Active Rooms List */
    g_api->gfx_fill_rect(cx + 10, l.list_y, cw - 20, l.list_h, RGB(255, 255, 255));
    g_api->gfx_rect(cx + 10, l.list_y, cw - 20, l.list_h, RGB(203, 213, 225));
    g_api->gfx_draw_text_bold(cx + 18, l.list_y + 8, "Salas Ativas no Servidor (PvP OS <-> Navegador):", RGB(30, 58, 138));
    if (g_lobby_cnt == 0) {
        g_api->gfx_draw_text(cx + 18, l.list_y + 36, "Nenhuma sala aberta ainda. Conecte na rede e clique 'Jogar Online'!", RGB(71, 85, 105));
        g_api->gfx_draw_text(cx + 18, l.list_y + 56, "Dica LAN gratis: rode ota_server.py no PC/Termux e clique 'LAN' acima.", RGB(100, 116, 139));
    } else {
        int show = g_lobby_cnt > l.max_rows ? l.max_rows : g_lobby_cnt;
        for (int i = 0; i < show; i++) {
            int ry = l.list_y + 30 + i * 27;
            lobby_item_t *r = &g_lobby[i];
            g_api->gfx_fill_rect(cx + 16, ry, cw - 34, 24, RGB(248, 250, 252));
            g_api->gfx_rect(cx + 16, ry, cw - 34, 24, RGB(226, 232, 240));
            char rowtxt[84];
            mp_copy(rowtxt, r->code, sizeof(rowtxt));
            mp_cat(rowtxt, " | ", sizeof(rowtxt));
            mp_cat(rowtxt, r->game, sizeof(rowtxt));
            mp_cat(rowtxt, " | ", sizeof(rowtxt));
            mp_cat(rowtxt, r->cap, sizeof(rowtxt));
            mp_cat(rowtxt, " | ", sizeof(rowtxt));
            mp_cat(rowtxt, r->p1, sizeof(rowtxt));
            mp_cat(rowtxt, " vs ", sizeof(rowtxt));
            mp_cat(rowtxt, r->p2, sizeof(rowtxt));
            g_api->gfx_set_clip(cx + 20, ry + 2, cw - 122, 20);
            g_api->gfx_draw_text(cx + 22, ry + 5, rowtxt, RGB(15, 23, 42));
            g_api->gfx_reset_clip();
            btn(cx + cw - 92, ry + 2, 70, 20, "Entrar", RGB(219, 234, 254), RGB(37, 99, 235), RGB(30, 58, 138));
        }
    }

    g_api->gfx_fill_rect(cx + 10, cy + ch - 23, cw - 20, 18, RGB(226, 232, 240));
    g_api->gfx_set_clip(cx + 12, cy + ch - 23, cw - 24, 18);
    g_api->gfx_draw_text_bold(cx + 14, cy + ch - 21, g_note, RGB(30, 58, 138));
    g_api->gfx_reset_clip();
}

static void draw_match(int cx, int cy, int cw, int ch) {
    /* Top HUD */
    g_api->gfx_fill_rect(cx + 8, cy + 6, cw - 16, 36, RGB(15, 23, 42));
    char hdr[76], nb[12];
    mp_copy(hdr, "Sala ", sizeof(hdr));
    mp_cat(hdr, g_room_code, sizeof(hdr));
    mp_cat(hdr, " | P1 ", sizeof(hdr));
    mp_cat(hdr, g_p1_name, sizeof(hdr));
    mp_cat(hdr, "(", sizeof(hdr));
    g_api->k_itoa(g_s1, nb); mp_cat(hdr, nb, sizeof(hdr));
    mp_cat(hdr, ") x ", sizeof(hdr));
    mp_cat(hdr, g_p2_name, sizeof(hdr));
    mp_cat(hdr, "(", sizeof(hdr));
    g_api->k_itoa(g_s2, nb); mp_cat(hdr, nb, sizeof(hdr));
    mp_cat(hdr, ")", sizeof(hdr));
    g_api->gfx_set_clip(cx + 12, cy + 8, cw - 256, 30);
    g_api->gfx_draw_text_bold(cx + 16, cy + 16, hdr, RGB(248, 250, 252));
    g_api->gfx_reset_clip();

    btn(cx + cw - 236, cy + 11, 72, 24, "Atualizar", RGB(219, 234, 254), RGB(37, 99, 235), RGB(30, 58, 138));
    btn(cx + cw - 158, cy + 11, 74, 24, "Revanche",  RGB(220, 252, 231), RGB(22, 163, 74), RGB(21, 128, 61));
    btn(cx + cw - 78,  cy + 11, 62, 24, "Sair",      RGB(254, 226, 226), RGB(220, 38, 38), RGB(153, 27, 27));

    /* Turn / Status Strip */
    uint32_t st_col = (g_winner != 0) ? RGB(22, 163, 74) :
                      (g_turn == g_seat && g_seat != 0) ? RGB(37, 99, 235) : RGB(71, 85, 105);
    g_api->gfx_fill_rect(cx + 8, cy + 46, cw - 16, 22, st_col);
    g_api->gfx_set_clip(cx + 10, cy + 46, cw - 20, 22);
    g_api->gfx_draw_text_bold(cx + 14, cy + 50, g_note, RGB(255, 255, 255));
    g_api->gfx_reset_clip();

    int ay = cy + 74;

    if (g_sel_game == GAME_BATTLESHIP) {
        int gx1 = cx + (cw - 484) / 2;
        if (gx1 < cx + 16) gx1 = cx + 16;
        int gx2 = gx1 + 274, gy = ay + 18;
        g_api->gfx_draw_text_bold(gx1, ay, "MINHA FROTA (Eu: P )", RGB(15, 23, 42));
        g_api->gfx_draw_text_bold(gx2, ay, "RADAR INIMIGO (Clique)", RGB(185, 28, 28));
        char sbuf[16]; g_api->k_itoa(g_seat, sbuf);
        g_api->gfx_draw_text_bold(gx1 + 144, ay, sbuf, RGB(37, 99, 235));

        for (int r = 0; r < 10; r++) {
            for (int c = 0; c < 10; c++) {
                uint8_t mv = g_bs_my[r * 10 + c];
                uint32_t mcol = RGB(186, 230, 253);
                if (mv == 1) mcol = RGB(71, 85, 105);
                else if (mv == 2) mcol = RGB(226, 232, 240);
                else if (mv == 3) mcol = RGB(220, 38, 38);
                int mx = gx1 + c * 21, my = gy + r * 21;
                g_api->gfx_fill_rect(mx, my, 20, 20, mcol);
                g_api->gfx_rect(mx, my, 20, 20, RGB(14, 116, 144));
                if (mv == 2) g_api->gfx_fill_circle(mx + 10, my + 10, 3, RGB(100, 116, 139));

                uint8_t ev = g_bs_en[r * 10 + c];
                uint32_t ecol = RGB(12, 74, 110);
                if (ev == 2) ecol = RGB(148, 163, 184);
                else if (ev == 3) ecol = RGB(239, 68, 68);
                int ex = gx2 + c * 21, ey = gy + r * 21;
                g_api->gfx_fill_rect(ex, ey, 20, 20, ecol);
                g_api->gfx_rect(ex, ey, 20, 20, RGB(56, 189, 248));
                if (ev == 3) g_api->gfx_fill_circle(ex + 10, ey + 10, 5, RGB(254, 240, 138));
            }
        }
        char cnts[48];
        mp_copy(cnts, "Restantes -> P1: ", sizeof(cnts));
        g_api->k_itoa(g_bs_left1, nb); mp_cat(cnts, nb, sizeof(cnts));
        mp_cat(cnts, " | P2: ", sizeof(cnts));
        g_api->k_itoa(g_bs_left2, nb); mp_cat(cnts, nb, sizeof(cnts));
        g_api->gfx_draw_text_bold(gx1, gy + 216, cnts, RGB(15, 23, 42));
    } else if (g_sel_game == GAME_TICTACTOE) {
        int cs = 78;
        int bx = cx + (cw - 3 * cs) / 2, by = ay + 10;
        for (int i = 0; i < 9; i++) {
            int r = i / 3, c = i % 3;
            int x = bx + c * cs, y = by + r * cs;
            bool is_win = (g_ttt_win[0] == i || g_ttt_win[1] == i || g_ttt_win[2] == i);
            g_api->gfx_fill_rect(x, y, cs - 4, cs - 4, is_win ? RGB(187, 247, 208) : RGB(255, 255, 255));
            g_api->gfx_rect(x, y, cs - 4, cs - 4, RGB(30, 58, 138));
            if (g_ttt[i] == 1) {
                g_api->gfx_line(x + 14, y + 14, x + cs - 18, y + cs - 18, RGB(220, 38, 38));
                g_api->gfx_line(x + cs - 18, y + 14, x + 14, y + cs - 18, RGB(220, 38, 38));
            } else if (g_ttt[i] == 2) {
                g_api->gfx_fill_circle(x + (cs - 4) / 2, y + (cs - 4) / 2, 22, RGB(37, 99, 235));
                g_api->gfx_fill_circle(x + (cs - 4) / 2, y + (cs - 4) / 2, 15, is_win ? RGB(187, 247, 208) : RGB(255, 255, 255));
            }
        }
        g_api->gfx_draw_text(cx + (cw - 384) / 2, by + 240, "VPariz/jogo-da-velha-sockets-tcp (1-9 ou clique)", RGB(71, 85, 105));
    } else if (g_sel_game == GAME_CONNECT4) {
        int cs = 42;
        int bx = cx + (cw - 7 * cs) / 2, by = ay + 8;
        g_api->gfx_fill_rounded_rect(bx - 6, by - 4, 7 * cs + 12, 6 * cs + 8, 6, RGB(30, 64, 175));
        for (int r = 0; r < 6; r++) {
            for (int c = 0; c < 7; c++) {
                int idx = r * 7 + c;
                uint8_t v = g_c4[idx];
                bool win = (g_c4_win[0] == idx || g_c4_win[1] == idx || g_c4_win[2] == idx || g_c4_win[3] == idx);
                uint32_t col = (v == 1) ? RGB(239, 68, 68) : (v == 2) ? RGB(250, 204, 21) : RGB(241, 245, 249);
                int cxp = bx + c * cs + cs / 2;
                int cyp = by + r * cs + cs / 2;
                if (win) g_api->gfx_fill_circle(cxp, cyp, 18, RGB(22, 163, 74));
                g_api->gfx_fill_circle(cxp, cyp, 15, col);
            }
        }
        g_api->gfx_draw_text(cx + (cw - 360) / 2, by + 260, "Clique na coluna ou tecle 1..7 (Sakib62 MIT)", RGB(71, 85, 105));
    } else {
        /* Snake Arena 30x18 (13px per cell = 390x234) + Touch D-Pad */
        int ax = cx + (cw - 524) / 2;
        if (ax < cx + 14) ax = cx + 14;
        int ay_b = ay + 8, cw_s = 13;
        g_api->gfx_fill_rect(ax, ay_b, 30 * cw_s, 18 * cw_s, RGB(15, 23, 42));
        g_api->gfx_rect(ax, ay_b, 30 * cw_s, 18 * cw_s, RGB(56, 189, 248));
        g_api->gfx_fill_circle(ax + g_sn_food.x * cw_s + 6, ay_b + g_sn_food.y * cw_s + 6, 5, RGB(239, 68, 68));
        for (int i = 0; i < g_sn1_len; i++) {
            g_api->gfx_fill_rect(ax + g_sn1[i].x * cw_s + 1, ay_b + g_sn1[i].y * cw_s + 1,
                                 cw_s - 2, cw_s - 2, i == 0 ? RGB(134, 239, 172) : RGB(22, 163, 74));
        }
        for (int i = 0; i < g_sn2_len; i++) {
            g_api->gfx_fill_rect(ax + g_sn2[i].x * cw_s + 1, ay_b + g_sn2[i].y * cw_s + 1,
                                 cw_s - 2, cw_s - 2, i == 0 ? RGB(254, 240, 138) : RGB(234, 88, 12));
        }
        int dx = ax + 408, dy = ay + 48;
        g_api->gfx_draw_text_bold(dx + 8, dy - 20, "Controle Touch:", RGB(15, 23, 42));
        btn(dx + 38, dy,      36, 36, "^", RGB(219, 234, 254), RGB(37, 99, 235), RGB(30, 58, 138));
        btn(dx,      dy + 40, 36, 36, "<", RGB(219, 234, 254), RGB(37, 99, 235), RGB(30, 58, 138));
        btn(dx + 38, dy + 80, 36, 36, "v", RGB(219, 234, 254), RGB(37, 99, 235), RGB(30, 58, 138));
        btn(dx + 76, dy + 40, 36, 36, ">", RGB(219, 234, 254), RGB(37, 99, 235), RGB(30, 58, 138));
        g_api->gfx_draw_text(dx + 8, dy + 130, "WASD / Setas", RGB(71, 85, 105));
    }

    /* Compact Live Chat Strip at Bottom */
    int chy = cy + ch - 82;
    g_api->gfx_fill_rect(cx + 8, chy, cw - 16, 52, RGB(255, 255, 255));
    g_api->gfx_rect(cx + 8, chy, cw - 16, 52, RGB(203, 213, 225));
    int start = g_chat_cnt > 3 ? g_chat_cnt - 3 : 0;
    for (int i = start; i < g_chat_cnt; i++) {
        g_api->gfx_set_clip(cx + 12, chy + 2, cw - 24, 48);
        g_api->gfx_draw_text(cx + 14, chy + 5 + (i - start) * 15, g_chat_log[i], RGB(30, 41, 59));
        g_api->gfx_reset_clip();
    }
    draw_field(cx + 8, cy + ch - 25, cw - 92, 20, g_chat_in, g_edit_field == EDIT_CHAT);
    btn(cx + cw - 78, cy + ch - 25, 70, 20, "Enviar", RGB(219, 234, 254), RGB(37, 99, 235), RGB(30, 58, 138));
}

int aex_main(const aex_api_t *api, int op, int a, int b, int c, int d, const void *ptr) {
    g_api = api;

    if (op == AEX_OP_INIT) {
        if (!g_init) {
            mp_zero(g_bs_my, sizeof(g_bs_my));
            mp_zero(g_bs_en, sizeof(g_bs_en));
            mp_zero(g_ttt, sizeof(g_ttt));
            mp_zero(g_c4, sizeof(g_c4));
            const net_config_t *nc = g_api->net_get_config();
            if (g_api->net_link_up() && nc && nc->ip != 0) {
                char ipbuf[20];
                g_api->k_format_ip(nc->ip, ipbuf);
                mp_copy(g_note, "Rede ativa (", sizeof(g_note));
                mp_cat(g_note, ipbuf, sizeof(g_note));
                mp_cat(g_note, "). Clique 'Atualizar' ou 'Jogar Online >'!", sizeof(g_note));
            } else {
                mp_copy(g_note, "Offline: clique 'Wi-Fi' para conectar ou 'Conectar' (USB/Cabo).", sizeof(g_note));
            }
            g_init = true;
        }
        return 1;
    }

    if (op == AEX_OP_DRAW) {
        g_api->gfx_fill_rect(a, b, c, d, RGB(241, 245, 249));
        if (!g_in_room) draw_lobby(a, b, c, d);
        else            draw_match(a, b, c, d);
        return 1;
    }

    if (op == AEX_OP_TICK) {
        uint32_t now = (uint32_t)a;
        if (!g_in_room) return 0;
        mouse_state_t ms;
        g_api->mouse_peek_state(&ms);
        if (ms.left_down) return 0;
        uint32_t interval = (g_sel_game == GAME_SNAKE && g_api->k_strcmp(g_status_str, "playing") == 0) ? 240U : 950U;
        if ((int32_t)(now - g_next_poll_ms) >= 0) {
            g_next_poll_ms = now + interval;
            do_poll_state();
            return 1;
        }
        return 0;
    }

    if (op == AEX_OP_MOUSE) {
        const mouse_state_t *ms = (const mouse_state_t *)ptr;
        if (!ms || !ms->left_pressed) return 0;
        int cx = a, cy = b, cw = c, ch = d;
        int mx = ms->x, my = ms->y;

        if (!g_in_room) {
            lobby_layout_t l;
            compute_lobby_layout(cx, cy, cw, ch, &l);

            /* Input focus boxes */
            g_edit_field = EDIT_NONE;
            if (mx >= l.url_x && mx < l.url_x + l.url_w && my >= cy + 11 && my < cy + 31) { g_edit_field = EDIT_URL; return 1; }
            if (mx >= l.nick_x && mx < l.nick_x + l.nick_w && my >= cy + 40 && my < cy + 60) { g_edit_field = EDIT_NAME; return 1; }
            if (mx >= l.room_x && mx < l.room_x + l.room_w && my >= cy + 40 && my < cy + 60) { g_edit_field = EDIT_ROOM; return 1; }

            /* Preset server buttons */
            if (my >= cy + 11 && my < cy + 31) {
                if (mx >= l.cloud_x && mx < l.cloud_x + 60) {
                    mp_copy(g_server_url, CLOUD_URL_DEFAULT, sizeof(g_server_url));
                    mp_copy(g_note, "Cloud selecionado (requer app publicado sem bloqueio 302).", sizeof(g_note));
                    return 1;
                }
                if (mx >= l.qemu_x && mx < l.qemu_x + 56) {
                    mp_copy(g_server_url, "http://10.0.2.2:3000", sizeof(g_server_url));
                    mp_copy(g_note, "Servidor QEMU local (10.0.2.2:3000) selecionado.", sizeof(g_note));
                    return 1;
                }
                if (mx >= l.lan_x && mx < l.lan_x + 56) {
                    uint32_t gw = g_api->net_get_config()->gateway;
                    char gip[20];
                    if (gw) g_api->k_format_ip(gw, gip);
                    else mp_copy(gip, "192.168.1.1", sizeof(gip));
                    mp_copy(g_server_url, "http://", sizeof(g_server_url));
                    mp_cat(g_server_url, gip, sizeof(g_server_url));
                    mp_cat(g_server_url, ":8080", sizeof(g_server_url));
                    mp_copy(g_note, "LAN (:8080) pronto! Edite o IP se o ota_server.py estiver em outro PC.", sizeof(g_note));
                    return 1;
                }
            }

            /* Row 2 action buttons: Conectar/Atualizar, Wi-Fi, OTA */
            if (my >= cy + 40 && my < cy + 60) {
                if (mx >= l.conn_x && mx < l.conn_x + l.conn_w) {
                    bool was_off = (!g_api->net_link_up() || g_api->net_get_config()->ip == 0);
                    if (was_off) {
                        (void)g_api->net_try_usb_tether(false);
                        (void)g_api->net_dhcp_discover(false);
                    }
                    if (!g_api->net_link_up() || g_api->net_get_config()->ip == 0) {
                        mp_copy(g_note, "Sem cabo/USB! Clique 'Wi-Fi' para conectar na rede.", sizeof(g_note));
                    } else {
                        do_lobby_refresh();
                    }
                    return 1;
                }
                if (mx >= l.wifi_x && mx < l.wifi_x + l.wifi_w) {
                    g_api->gui_open_app(WIN_WIFI);
                    return 1;
                }
                if (mx >= l.ota_x && mx < l.ota_x + l.ota_w) {
                    g_api->gui_open_app(WIN_NET_OTA);
                    return 1;
                }
            }

            /* 4 Game Cards */
            for (int i = 0; i < 4; i++) {
                int col = i % 2, row = i / 2;
                int gx = cx + 10 + col * (l.card_w + 8);
                int gy = cy + 78 + row * 72;
                if (mx >= gx && mx < gx + l.card_w && my >= gy && my < gy + 64) {
                    do_join_room(i, g_room_in[0] ? g_room_in : NULL);
                    return 1;
                }
            }

            /* Lobby Room List Click */
            int show = g_lobby_cnt > l.max_rows ? l.max_rows : g_lobby_cnt;
            for (int i = 0; i < show; i++) {
                int ry = l.list_y + 30 + i * 27;
                if (mx >= cx + 16 && mx < cx + cw - 18 && my >= ry && my < ry + 24) {
                    int g = GAME_BATTLESHIP;
                    if (g_api->k_strcmp(g_lobby[i].game, "tictactoe") == 0) g = GAME_TICTACTOE;
                    else if (g_api->k_strcmp(g_lobby[i].game, "snake") == 0) g = GAME_SNAKE;
                    else if (g_api->k_strcmp(g_lobby[i].game, "connect4") == 0) g = GAME_CONNECT4;
                    do_join_room(g, g_lobby[i].code);
                    return 1;
                }
            }
            return 1;
        }

        /* Match UI clicks */
        if (my >= cy + 11 && my < cy + 35) {
            if (mx >= cx + cw - 236 && mx < cx + cw - 164) { do_poll_state(); return 1; }
            if (mx >= cx + cw - 158 && mx < cx + cw - 84)  { do_action("rematch", 0, 0); return 1; }
            if (mx >= cx + cw - 78  && mx < cx + cw - 16)  { do_leave_room(); return 1; }
        }
        /* Chat input / Send */
        if (my >= cy + ch - 25 && my < cy + ch - 5) {
            if (mx >= cx + 8 && mx < cx + cw - 84) { g_edit_field = EDIT_CHAT; return 1; }
            if (mx >= cx + cw - 78 && mx < cx + cw - 8) { do_send_chat(); return 1; }
        }
        g_edit_field = EDIT_NONE;

        int ay = cy + 74;
        if (g_sel_game == GAME_BATTLESHIP) {
            int gx1 = cx + (cw - 484) / 2;
            if (gx1 < cx + 16) gx1 = cx + 16;
            int gx2 = gx1 + 274, gy = ay + 18;
            if (mx >= gx2 && mx < gx2 + 210 && my >= gy && my < gy + 210) {
                do_action("shoot", (mx - gx2) / 21, (my - gy) / 21);
                return 1;
            }
        } else if (g_sel_game == GAME_TICTACTOE) {
            int cs = 78;
            int bx = cx + (cw - 3 * cs) / 2, by = ay + 10;
            if (mx >= bx && mx < bx + 3 * cs && my >= by && my < by + 3 * cs) {
                int c_i = (mx - bx) / cs, r_i = (my - by) / cs;
                do_action("move", r_i * 3 + c_i, 0);
                return 1;
            }
        } else if (g_sel_game == GAME_CONNECT4) {
            int cs = 42;
            int bx = cx + (cw - 7 * cs) / 2, by = ay + 8;
            if (mx >= bx && mx < bx + 7 * cs && my >= by && my < by + 6 * cs) {
                do_action("drop", (mx - bx) / cs, 0);
                return 1;
            }
        } else if (g_sel_game == GAME_SNAKE) {
            int ax = cx + (cw - 524) / 2;
            if (ax < cx + 14) ax = cx + 14;
            int dx = ax + 408, dy = ay + 48;
            if (mx >= dx + 38 && mx < dx + 74 && my >= dy && my < dy + 36)       { do_action("dir", 0, 0); return 1; }
            if (mx >= dx + 38 && mx < dx + 74 && my >= dy + 80 && my < dy + 116) { do_action("dir", 1, 0); return 1; }
            if (mx >= dx      && mx < dx + 36 && my >= dy + 40 && my < dy + 76)  { do_action("dir", 2, 0); return 1; }
            if (mx >= dx + 76 && mx < dx + 112 && my >= dy + 40 && my < dy + 76) { do_action("dir", 3, 0); return 1; }
        }
        return 1;
    }

    if (op == AEX_OP_KEY) {
        uint8_t k = (uint8_t)a;
        if (g_edit_field != EDIT_NONE) {
            char *tgt = (g_edit_field == EDIT_URL)  ? g_server_url :
                        (g_edit_field == EDIT_NAME) ? g_nick :
                        (g_edit_field == EDIT_ROOM) ? g_room_in : g_chat_in;
            int cap   = (g_edit_field == EDIT_URL)  ? (int)sizeof(g_server_url) :
                        (g_edit_field == EDIT_NAME) ? (int)sizeof(g_nick) :
                        (g_edit_field == EDIT_ROOM) ? (int)sizeof(g_room_in) : (int)sizeof(g_chat_in);
            int l = (int)g_api->k_strlen(tgt);
            if (k == '\b') {
                if (l > 0) tgt[l - 1] = '\0';
                return 1;
            }
            if (k == '\n') {
                if (g_edit_field == EDIT_CHAT) do_send_chat();
                else if (g_edit_field == EDIT_ROOM) do_join_room(g_sel_game, g_room_in[0] ? g_room_in : NULL);
                else g_edit_field = EDIT_NONE;
                return 1;
            }
            if (k == 27) { g_edit_field = EDIT_NONE; return 1; }
            if (k >= 32 && k < 127 && l + 1 < cap) {
                if (g_edit_field == EDIT_ROOM && k >= 'a' && k <= 'z') k = (uint8_t)(k - 32);
                tgt[l] = (char)k;
                tgt[l + 1] = '\0';
            }
            return 1;
        }

        if (g_in_room) {
            if (g_sel_game == GAME_SNAKE) {
                if (k == KEY_UP    || k == 'w' || k == 'W') { do_action("dir", 0, 0); return 1; }
                if (k == KEY_DOWN  || k == 's' || k == 'S') { do_action("dir", 1, 0); return 1; }
                if (k == KEY_LEFT  || k == 'a' || k == 'A') { do_action("dir", 2, 0); return 1; }
                if (k == KEY_RIGHT || k == 'd' || k == 'D') { do_action("dir", 3, 0); return 1; }
            }
            if (g_sel_game == GAME_TICTACTOE && k >= '1' && k <= '9') {
                do_action("move", (int)(k - '1'), 0);
                return 1;
            }
            if (g_sel_game == GAME_CONNECT4 && k >= '1' && k <= '7') {
                do_action("drop", (int)(k - '1'), 0);
                return 1;
            }
            if (k == 'r' || k == 'R') { do_poll_state(); return 1; }
        }
        return 0;
    }

    return 0;
}
