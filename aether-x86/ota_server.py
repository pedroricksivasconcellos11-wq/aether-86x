#!/usr/bin/env python3
"""
Aether-x86 OS - Servidor OTA Gratuito e Autonomo (Sem cartao / Sem nuvem paga)
Funciona em Windows, Linux, macOS e Android (Termux) usando apenas Python 3 padrao.

Uso:
  python3 ota_server.py                (porta 8080 - padrao do botao 'Celular (GW)')
  python3 ota_server.py --port 3000    (porta 3000 - padrao de rede local)

O que este servidor faz:
  1. Serve /ota/manifest.txt, /ota/kernel.bin e /ota/apkg.bin com CRC-32 real.
  2. Oferece pagina web em http://<IP>:8080/ para enviar novos kernel.bin / apkg.bin
     direto pelo navegador do celular ou PC (valida assinatura e limite de tamanho).
  3. Mostra automaticamente os enderecos IP locais para digitar em 'USB & Update'.
"""
import argparse
import html
import json
import os
import random
import re
import secrets
import socket
import sys
import threading
import time
import zlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

BASE_DIR = os.path.dirname(os.path.abspath(__file__))
KERNEL_PATH = os.path.join(BASE_DIR, "kernel.bin")
APKG_PATH = os.path.join(BASE_DIR, "apkg.bin")
UPDATER_H_PATH = os.path.join(BASE_DIR, "updater.h")

MAX_KERNEL_BYTES = 786432  # 1536 setores
MAX_APKG_BYTES = 524288    # 1024 setores
KERNEL_MAGIC = bytes([0xFA, 0x66, 0xB8, 0x10, 0x00])
APKG_MAGIC = b"APKG"


# ---------------------------------------------------------------------------
# Authoritative LAN Multiplayer Engine (mirrors src/utils/multiplayerEngine.ts)
# ---------------------------------------------------------------------------
class LocalMpEngine:
    FLEET = [5, 4, 3, 3, 2]
    SNAKE_W = 30
    SNAKE_H = 18

    def __init__(self):
        self.lock = threading.Lock()
        self.rooms = {}

    @staticmethod
    def clean_name(raw, fb="Jogador"):
        s = re.sub(r"[^a-zA-Z0-9 _.-]", "", str(raw or "")).strip()[:16]
        return s or fb

    @staticmethod
    def clean_code(raw):
        return re.sub(r"[^A-Z0-9]", "", str(raw or "").upper())[:6]

    @staticmethod
    def clean_chat(raw):
        s = re.sub(r"[\r\n\t|]", " ", str(raw or ""))
        s = re.sub(r"[^\x20-\x7E]", "", s).strip()[:80]
        return s

    @staticmethod
    def valid_game(g):
        return g if g in ("battleship", "tictactoe", "snake", "connect4") else "battleship"

    def _gen_code(self):
        chars = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"
        for _ in range(32):
            c = "".join(random.choice(chars) for _ in range(4))
            if c not in self.rooms:
                return c
        return f"R{random.randint(100, 999)}"

    @classmethod
    def _rand_fleet(cls):
        b = [0] * 100
        for sz in cls.FLEET:
            placed = False
            for _ in range(200):
                horiz = random.random() < 0.5
                x = random.randint(0, 10 - sz if horiz else 9)
                y = random.randint(0, 9 if horiz else 10 - sz)
                ok = True
                for i in range(sz):
                    cx = x + i if horiz else x
                    cy = y if horiz else y + i
                    if b[cy * 10 + cx] != 0:
                        ok = False
                        break
                if ok:
                    for i in range(sz):
                        cx = x + i if horiz else x
                        cy = y if horiz else y + i
                        b[cy * 10 + cx] = 1
                    placed = True
                    break
            if not placed:
                row = cls.FLEET.index(sz) * 2
                for i in range(sz):
                    b[row * 10 + i] = 1
        return b

    @classmethod
    def _init_state(cls, game, starter=1):
        if game == "battleship":
            tot = sum(cls.FLEET)
            return {
                "status": "playing",
                "turn": starter,
                "winner": 0,
                "note": "Frota posicionada! Clique no radar inimigo para disparar.",
                "battleship": {
                    "boards": [cls._rand_fleet(), cls._rand_fleet()],
                    "ready": [True, True],
                    "shipsLeft": [tot, tot],
                    "lastShot": None,
                },
            }
        if game == "tictactoe":
            return {
                "status": "playing",
                "turn": starter,
                "winner": 0,
                "note": f"START:P{starter} joga primeiro",
                "tictactoe": {"board": [0] * 9, "starter": starter, "winLine": None},
            }
        if game == "connect4":
            return {
                "status": "playing",
                "turn": starter,
                "winner": 0,
                "note": "Escolha uma coluna (1-7) para soltar sua ficha.",
                "connect4": {"board": [0] * 42, "lastMove": None, "winCells": None},
            }
        return {
            "status": "playing",
            "turn": 0,
            "winner": 0,
            "note": "Arena Snake Multiplayer ao vivo!",
            "snake": {
                "width": cls.SNAKE_W,
                "height": cls.SNAKE_H,
                "snakes": [
                    [[6, 9], [5, 9], [4, 9], [3, 9]],
                    [[cls.SNAKE_W - 7, 9], [cls.SNAKE_W - 6, 9], [cls.SNAKE_W - 5, 9], [cls.SNAKE_W - 4, 9]],
                ],
                "dirs": ["R", "L"],
                "nextDirs": ["R", "L"],
                "alive": [True, True],
                "food": [cls.SNAKE_W // 2, 5],
                "tickCount": 0,
            },
        }

    def _prune(self):
        cutoff = time.time() - 900
        dead = [k for k, v in self.rooms.items() if v["updatedAt"] < cutoff]
        for k in dead:
            del self.rooms[k]

    def list_rooms(self):
        with self.lock:
            self._prune()
            out = []
            for r in self.rooms.values():
                pls = [p for p in r["players"] if p is not None]
                out.append({
                    "code": r["code"],
                    "game": r["game"],
                    "status": r["status"],
                    "players": [{"seat": p["seat"], "name": p["name"], "score": p["score"]} for p in pls],
                    "turn": r["turn"],
                    "winner": r["winner"],
                    "updatedAt": int(r["updatedAt"] * 1000),
                })
            out.sort(key=lambda x: x["updatedAt"], reverse=True)
            return out

    def lobby_txt(self):
        rooms = self.list_rooms()
        lines = [f"COUNT={len(rooms)}"]
        for i, r in enumerate(rooms[:10]):
            p1 = next((p["name"] for p in r["players"] if p["seat"] == 1), "---")
            p2 = next((p["name"] for p in r["players"] if p["seat"] == 2), "livre")
            lines.append(f"R{i}={r['code']}|{r['game']}|{r['status']}|{len(r['players'])}/2|{p1}|{p2}")
        return "\n".join(lines) + "\n"

    def join_room(self, game, code, name, existing_pid=""):
        with self.lock:
            self._prune()
            game = self.valid_game(game)
            code = self.clean_code(code)
            name = self.clean_name(name, "AetherPlayer")
            now = time.time()
            room = None
            if code:
                room = self.rooms.get(code)
                if not room:
                    st = self._init_state(game, 1)
                    room = {
                        "code": code, "game": game, "players": [None, None], "tokens": [None, None],
                        "chat": [], "nextChatId": 1, "seq": 1, "createdAt": now, "updatedAt": now, **st,
                    }
                    room["status"] = "waiting"
                    self.rooms[code] = room
            else:
                for cand in self.rooms.values():
                    if cand["game"] == game and (cand["players"][0] is None or cand["players"][1] is None):
                        room = cand
                        break
                if not room:
                    nc = self._gen_code()
                    st = self._init_state(game, 1)
                    room = {
                        "code": nc, "game": game, "players": [None, None], "tokens": [None, None],
                        "chat": [], "nextChatId": 1, "seq": 1, "createdAt": now, "updatedAt": now, **st,
                    }
                    room["status"] = "waiting"
                    self.rooms[nc] = room

            if existing_pid:
                for idx in (0, 1):
                    if room["tokens"][idx] == existing_pid and room["players"][idx]:
                        room["players"][idx]["name"] = name
                        room["updatedAt"] = now
                        return True, room, idx + 1, existing_pid, ""

            if room["players"][0] is None:
                seat = 1
            elif room["players"][1] is None:
                seat = 2
            else:
                return False, None, 0, "", "Sala lotada (2/2)."

            pid = secrets.token_hex(8)
            room["players"][seat - 1] = {"seat": seat, "name": name, "score": 0, "connected": True}
            room["tokens"][seat - 1] = pid

            if room["players"][0] and room["players"][1]:
                starter = random.choice([1, 2]) if room["game"] == "tictactoe" else 1
                room.update(self._init_state(room["game"], starter))
                self._sys_chat(room, f"{name} entrou como P{seat}. Partida iniciada!")
            else:
                room["status"] = "waiting"
                room["note"] = f"Aguardando P2 na sala {room['code']}..."
                self._sys_chat(room, f"{name} abriu a sala {room['code']}.")
            room["seq"] += 1
            room["updatedAt"] = now
            return True, room, seat, pid, ""

    @staticmethod
    def _sys_chat(room, txt):
        room["chat"].append({"id": room["nextChatId"], "seat": 0, "sender": "Sistema", "text": txt[:80]})
        room["nextChatId"] += 1
        if len(room["chat"]) > 16:
            room["chat"].pop(0)

    def _auth(self, room, pid):
        if not pid:
            return 0
        if room["tokens"][0] == pid:
            return 1
        if room["tokens"][1] == pid:
            return 2
        return 0

    def act(self, code, pid, op, a=0, b=0):
        with self.lock:
            room = self.rooms.get(self.clean_code(code))
            if not room:
                return False, None, "Sala nao encontrada."
            seat = self._auth(room, pid)
            if not seat:
                return False, None, "Token invalido."
            now = time.time()
            op = str(op or "").lower()
            try:
                ai = int(a) if a != "" and a is not None else 0
            except ValueError:
                ai = -1
            try:
                bi = int(b) if b != "" and b is not None else 0
            except ValueError:
                bi = -1

            if op in ("rematch", "reset"):
                if not room["players"][0] or not room["players"][1]:
                    return False, None, "Aguardando P2."
                starter = random.choice([1, 2]) if room["game"] == "tictactoe" else 1
                room.update(self._init_state(room["game"], starter))
                self._sys_chat(room, f"P{seat} iniciou revanche!")
                room["seq"] += 1
                room["updatedAt"] = now
                return True, room, ""

            if room["status"] != "playing":
                return False, None, "Partida nao esta em andamento."

            if room["game"] == "battleship":
                bs = room["battleship"]
                if op != "shoot" or room["turn"] != seat:
                    return False, None, "Aguarde sua vez."
                if ai < 0 or ai > 9 or bi < 0 or bi > 9:
                    return False, None, "Coordenada invalida."
                eidx = 1 if seat == 1 else 0
                cell = bs["boards"][eidx][bi * 10 + ai]
                if cell in (2, 3):
                    return False, None, "Casa ja atacada."
                hit = cell == 1
                bs["boards"][eidx][bi * 10 + ai] = 3 if hit else 2
                if hit:
                    bs["shipsLeft"][eidx] -= 1
                bs["lastShot"] = {"by": seat, "x": ai, "y": bi, "hit": hit}
                if bs["shipsLeft"][eidx] <= 0:
                    room["status"] = "finished"
                    room["winner"] = seat
                    room["players"][seat - 1]["score"] += 1
                    room["note"] = f"Vitoria de P{seat}!"
                else:
                    room["turn"] = seat if hit else (2 if seat == 1 else 1)
                    room["note"] = f"P{seat} {'ACERTOU' if hit else 'errou'} em {chr(65 + ai)}{bi + 1}!"

            elif room["game"] == "tictactoe":
                ttt = room["tictactoe"]
                if op != "move" or room["turn"] != seat:
                    return False, None, "Aguarde sua vez."
                if ai < 0 or ai > 8 or ttt["board"][ai] != 0:
                    return False, None, "Casa invalida."
                ttt["board"][ai] = seat
                wins = [[0,1,2],[3,4,5],[6,7,8],[0,3,6],[1,4,7],[2,5,8],[0,4,8],[2,4,6]]
                w, wl = 0, None
                for ln in wins:
                    v = ttt["board"][ln[0]]
                    if v and v == ttt["board"][ln[1]] == ttt["board"][ln[2]]:
                        w, wl = v, ln
                        break
                if not w and all(c != 0 for c in ttt["board"]):
                    w = 3
                if w:
                    room["status"] = "finished"
                    room["winner"] = w
                    ttt["winLine"] = wl
                    if w in (1, 2):
                        room["players"][w - 1]["score"] += 1
                    room["note"] = "Empate!" if w == 3 else f"Vitoria de P{w}!"
                else:
                    room["turn"] = 2 if seat == 1 else 1
                    room["note"] = f"Vez de P{room['turn']}."

            elif room["game"] == "connect4":
                c4 = room["connect4"]
                if op != "drop" or room["turn"] != seat:
                    return False, None, "Aguarde sua vez."
                if ai < 0 or ai >= 7:
                    return False, None, "Coluna invalida."
                tr = -1
                for r in range(5, -1, -1):
                    if c4["board"][r * 7 + ai] == 0:
                        tr = r
                        break
                if tr < 0:
                    return False, None, "Coluna cheia."
                c4["board"][tr * 7 + ai] = seat
                c4["lastMove"] = {"col": ai, "row": tr, "seat": seat}
                w, wc = 0, None
                for r in range(6):
                    for c in range(7):
                        p = c4["board"][r * 7 + c]
                        if not p:
                            continue
                        for dr, dc in ((0,1),(1,0),(1,1),(1,-1)):
                            cells = [r * 7 + c]
                            for k in range(1, 4):
                                nr, nc = r + dr * k, c + dc * k
                                if 0 <= nr < 6 and 0 <= nc < 7 and c4["board"][nr * 7 + nc] == p:
                                    cells.append(nr * 7 + nc)
                                else:
                                    break
                            if len(cells) == 4:
                                w, wc = p, cells
                                break
                        if w:
                            break
                    if w:
                        break
                if not w and all(v != 0 for v in c4["board"]):
                    w = 3
                if w:
                    room["status"] = "finished"
                    room["winner"] = w
                    c4["winCells"] = wc
                    if w in (1, 2):
                        room["players"][w - 1]["score"] += 1
                    room["note"] = "Empate!" if w == 3 else f"Connect Four! Vitoria P{w}!"
                else:
                    room["turn"] = 2 if seat == 1 else 1
                    room["note"] = f"P{seat} jogou coluna {ai + 1}. Vez P{room['turn']}."

            elif room["game"] == "snake":
                sn = room["snake"]
                if op != "dir":
                    return False, None, "Acao invalida."
                dmap = {0: "U", 1: "D", 2: "L", 3: "R"}
                ds = a if a in ("U", "D", "L", "R") else dmap.get(ai)
                if not ds:
                    return False, None, "Direcao invalida."
                cur = sn["dirs"][seat - 1]
                opp = {("U","D"),("D","U"),("L","R"),("R","L")}
                if (cur, ds) not in opp:
                    sn["nextDirs"][seat - 1] = ds
                room["updatedAt"] = now
                return True, room, ""

            room["seq"] += 1
            room["updatedAt"] = now
            return True, room, ""

    def step_snakes(self):
        with self.lock:
            for room in self.rooms.values():
                if room["game"] != "snake" or room["status"] != "playing":
                    continue
                if not room["players"][0] or not room["players"][1]:
                    continue
                sn = room["snake"]
                sn["dirs"][0] = sn["nextDirs"][0]
                sn["dirs"][1] = sn["nextDirs"][1]
                dlt = {"U": (0, -1), "D": (0, 1), "L": (-1, 0), "R": (1, 0)}
                nh = [
                    [sn["snakes"][0][0][0] + dlt[sn["dirs"][0]][0], sn["snakes"][0][0][1] + dlt[sn["dirs"][0]][1]],
                    [sn["snakes"][1][0][0] + dlt[sn["dirs"][1]][0], sn["snakes"][1][0][1] + dlt[sn["dirs"][1]][1]],
                ]
                ate = [nh[0] == sn["food"], nh[1] == sn["food"]]
                b0 = sn["snakes"][0] if ate[0] else sn["snakes"][0][:-1]
                b1 = sn["snakes"][1] if ate[1] else sn["snakes"][1][:-1]
                def oob(p):
                    return p[0] < 0 or p[0] >= sn["width"] or p[1] < 0 or p[1] >= sn["height"]
                hc = nh[0] == nh[1]
                d0 = oob(nh[0]) or hc or nh[0] in b0 or nh[0] in b1
                d1 = oob(nh[1]) or hc or nh[1] in b1 or nh[1] in b0
                if d0 or d1:
                    sn["alive"] = [not d0, not d1]
                    room["status"] = "finished"
                    if d0 and d1:
                        room["winner"] = 3
                        room["note"] = "Empate na Arena Snake!"
                    elif d1:
                        room["winner"] = 1
                        room["players"][0]["score"] += 3
                        room["note"] = "P1 venceu a Arena Snake!"
                    else:
                        room["winner"] = 2
                        room["players"][1]["score"] += 3
                        room["note"] = "P2 venceu a Arena Snake!"
                else:
                    sn["snakes"][0].insert(0, nh[0])
                    if not ate[0]:
                        sn["snakes"][0].pop()
                    else:
                        room["players"][0]["score"] += 1
                    sn["snakes"][1].insert(0, nh[1])
                    if not ate[1]:
                        sn["snakes"][1].pop()
                    else:
                        room["players"][1]["score"] += 1
                    if ate[0] or ate[1]:
                        for _ in range(50):
                            fx = random.randint(0, sn["width"] - 1)
                            fy = random.randint(0, sn["height"] - 1)
                            if [fx, fy] not in sn["snakes"][0] and [fx, fy] not in sn["snakes"][1]:
                                sn["food"] = [fx, fy]
                                break
                    sn["tickCount"] += 1
                room["seq"] += 1

    def chat(self, code, pid, text):
        with self.lock:
            room = self.rooms.get(self.clean_code(code))
            if not room:
                return False, None, "Sala nao encontrada."
            seat = self._auth(room, pid)
            if not seat:
                return False, None, "Token invalido."
            txt = self.clean_chat(text)
            if not txt:
                return False, None, "Mensagem vazia."
            room["chat"].append({
                "id": room["nextChatId"],
                "seat": seat,
                "sender": room["players"][seat - 1]["name"],
                "text": txt,
            })
            room["nextChatId"] += 1
            if len(room["chat"]) > 16:
                room["chat"].pop(0)
            room["seq"] += 1
            room["updatedAt"] = time.time()
            return True, room, ""

    def leave(self, code, pid):
        with self.lock:
            room = self.rooms.get(self.clean_code(code))
            if not room:
                return
            seat = self._auth(room, pid)
            if not seat:
                return
            room["players"][seat - 1] = None
            room["tokens"][seat - 1] = None
            if not room["players"][0] and not room["players"][1]:
                del self.rooms[room["code"]]
            else:
                room["status"] = "waiting"
                room["winner"] = 0
                room["note"] = "Oponente saiu. Aguardando P2."
                room["seq"] += 1

    def serialize_txt(self, code, pid):
        with self.lock:
            room = self.rooms.get(self.clean_code(code))
            if not room:
                return None
            seat = self._auth(room, pid)
            p1 = room["players"][0]
            p2 = room["players"][1]
            lines = [
                "OK=1",
                f"CODE={room['code']}",
                f"GAME={room['game']}",
                f"STATUS={room['status']}",
                f"SEAT={seat}",
                f"TURN={room['turn']}",
                f"WINNER={room['winner']}",
                f"SEQ={room['seq']}",
                f"P1={p1['name'] if p1 else '---'}",
                f"S1={p1['score'] if p1 else 0}",
                f"P2={p2['name'] if p2 else '---'}",
                f"S2={p2['score'] if p2 else 0}",
                f"NOTE={room['note']}",
            ]
            if room["game"] == "battleship":
                bs = room["battleship"]
                myi = 1 if seat == 2 else 0
                eni = 1 - myi
                myb = "".join(str(x) for x in (bs["boards"][myi] if seat else [0] * 100))
                enf = "".join("0" if x == 1 else str(x) for x in bs["boards"][eni])
                lines.append(f"MYBOARD={myb}")
                lines.append(f"ENEMY={enf}")
                lines.append(f"SHIPS={bs['shipsLeft'][0]},{bs['shipsLeft'][1]}")
            elif room["game"] == "tictactoe":
                ttt = room["tictactoe"]
                lines.append("TTT=" + "".join(str(x) for x in ttt["board"]))
                lines.append("WINLINE=" + (",".join(str(x) for x in ttt["winLine"]) if ttt["winLine"] else ""))
            elif room["game"] == "connect4":
                c4 = room["connect4"]
                lines.append("C4=" + "".join(str(x) for x in c4["board"]))
                lines.append("WINC4=" + (",".join(str(x) for x in c4["winCells"]) if c4["winCells"] else ""))
            elif room["game"] == "snake":
                sn = room["snake"]
                s1 = ";".join(f"{p[0]},{p[1]}" for p in sn["snakes"][0])
                s2 = ";".join(f"{p[0]},{p[1]}" for p in sn["snakes"][1])
                lines.append(f"FOOD={sn['food'][0]},{sn['food'][1]}")
                lines.append(f"SNAKE1={s1}")
                lines.append(f"SNAKE2={s2}")
                lines.append(f"DIRS={sn['dirs'][0]}{sn['dirs'][1]}")
            for i, ch in enumerate(room["chat"][-4:]):
                lines.append(f"CHAT{i}={ch['sender']}: {ch['text']}")
            return "\n".join(lines) + "\n"

    def client_json(self, code, pid):
        with self.lock:
            room = self.rooms.get(self.clean_code(code))
            if not room:
                return None
            seat = self._auth(room, pid)
            pls = [p for p in room["players"] if p is not None]
            out = {
                "code": room["code"], "game": room["game"], "status": room["status"],
                "seat": seat, "turn": room["turn"], "winner": room["winner"],
                "seq": room["seq"], "note": room["note"], "players": pls,
                "chat": room["chat"][-8:],
            }
            if room["game"] == "battleship":
                bs = room["battleship"]
                myi = 1 if seat == 2 else 0
                eni = 1 - myi
                out["battleship"] = {
                    "myBoard": list(bs["boards"][myi]) if seat else [0] * 100,
                    "enemyFog": [0 if x == 1 else x for x in bs["boards"][eni]],
                    "ready": bs["ready"],
                    "shipsLeft": bs["shipsLeft"],
                    "lastShot": bs["lastShot"],
                }
            elif room["game"] in room:
                out[room["game"]] = room[room["game"]]
            return out


MP = LocalMpEngine()


def read_version():
    ver = "3.14.0"
    code = 420
    if os.path.isfile(UPDATER_H_PATH):
        try:
            txt = open(UPDATER_H_PATH, "r", encoding="utf-8", errors="ignore").read()
            mv = re.search(r'#define\s+AETHER_VERSION_STR\s+"([^"]+)"', txt)
            mc = re.search(r"#define\s+AETHER_VERSION_CODE\s+(\d+)", txt)
            if mv:
                ver = mv.group(1)
            if mc:
                code = int(mc.group(1))
        except OSError:
            pass
    return ver, code


def file_info(path):
    if not os.path.isfile(path):
        return 0, "00000000"
    data = open(path, "rb").read()
    crc = f"{zlib.crc32(data) & 0xFFFFFFFF:08x}"
    return len(data), crc


def build_manifest(prefix="/ota"):
    ver, code = read_version()
    ksz, kcrc = file_info(KERNEL_PATH)
    asz, acrc = file_info(APKG_PATH)
    lines = [
        f"CODE={code}",
        f"VERSION={ver}",
        f"BIN_URL={prefix}/kernel.bin",
        f"APKG_URL={prefix}/apkg.bin",
        "CHANGELOG=Aether-x86 OTA + Multiplayer Server (Local Gratis)",
        f"CRC32={kcrc}",
        f"APKG_CRC32={acrc}",
        f"SIZE={ksz}",
        f"APKG_SIZE={asz}",
    ]
    return ("\n".join(lines) + "\n").encode("utf-8")


def get_local_ips():
    ips = set()
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.settimeout(0.2)
        s.connect(("8.8.8.8", 80))
        ips.add(s.getsockname()[0])
        s.close()
    except OSError:
        pass
    try:
        for res in socket.getaddrinfo(socket.gethostname(), None, socket.AF_INET):
            ip = res[4][0]
            if not ip.startswith("127."):
                ips.add(ip)
    except OSError:
        pass
    return sorted(ips) or ["127.0.0.1"]


def parse_multipart(content_type, body):
    m = re.search(r'boundary=(?:"([^"]+)"|([^;\s]+))', content_type)
    if not m:
        return {}
    boundary = (m.group(1) or m.group(2)).encode("latin-1")
    parts = body.split(b"--" + boundary)
    files = {}
    for part in parts:
        if not part or part in (b"--", b"--\r\n", b"\r\n"):
            continue
        if part.startswith(b"\r\n"):
            part = part[2:]
        sep = part.find(b"\r\n\r\n")
        if sep < 0:
            continue
        hdr = part[:sep].decode("latin-1", errors="ignore")
        payload = part[sep + 4:]
        if payload.endswith(b"\r\n"):
            payload = payload[:-2]
        nm = re.search(r'name="([^"]+)"', hdr)
        if nm:
            files[nm.group(1)] = payload
    return files


class OTAHandler(BaseHTTPRequestHandler):
    server_version = "AetherOTA/2.0"

    def log_message(self, fmt, *args):
        print(f"[AetherSrv] {self.address_string()} - {fmt % args}", flush=True)

    def _send_bytes(self, code, content_type, data):
        self.send_response(code)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store, no-cache, must-revalidate")
        self.send_header("Access-Control-Allow-Origin", "*")
        self.end_headers()
        self.wfile.write(data)

    def _send_mp_room(self, room_code, pid, fmt, extra_txt=""):
        if fmt == "txt":
            txt = MP.serialize_txt(room_code, pid)
            if txt is None:
                self._send_bytes(404, "text/plain; charset=utf-8", b"OK=0\nERR=Sala nao encontrada.\n")
                return
            self._send_bytes(200, "text/plain; charset=utf-8", (extra_txt + txt).encode("utf-8"))
        else:
            st = MP.client_json(room_code, pid)
            if st is None:
                self._send_bytes(404, "application/json", b'{"ok":false,"error":"Sala nao encontrada."}')
                return
            self._send_bytes(200, "application/json", json.dumps({"ok": True, "pid": pid, "state": st}).encode("utf-8"))

    def _render_home(self, msg="", is_err=False):
        ver, code = read_version()
        ksz, kcrc = file_info(KERNEL_PATH)
        asz, acrc = file_info(APKG_PATH)
        port = self.server.server_port
        urls_html = "".join(
            f"<li><code>http://{html.escape(ip)}:{port}/ota/manifest.txt</code></li>"
            for ip in get_local_ips()
        )
        banner = ""
        if msg:
            col = "#991b1b" if is_err else "#166534"
            bg = "#fee2e2" if is_err else "#dcfce7"
            banner = f'<div style="background:{bg};color:{col};padding:10px 14px;border-radius:8px;margin-bottom:14px;font-weight:600">{html.escape(msg)}</div>'

        page = f"""<!DOCTYPE html>
<html lang="pt-BR">
<head>
<meta charset="utf-8" />
<meta name="viewport" content="width=device-width,initial-scale=1" />
<title>Aether-x86 OTA & Multiplayer Server (Gratis)</title>
<style>
  body {{ font-family: system-ui, sans-serif; background:#0f172a; color:#f1f5f9; margin:0; padding:20px; }}
  .card {{ max-width:640px; margin:0 auto; background:#1e293b; border:1px solid #334155; border-radius:12px; padding:22px; }}
  h1 {{ margin:0 0 8px; color:#38bdf8; font-size:22px; }}
  p, li {{ color:#cbd5e1; font-size:14px; line-height:1.5; }}
  code {{ background:#0f172a; color:#7dd3fc; padding:3px 7px; border-radius:5px; font-size:13px; }}
  .box {{ background:#0f172a; border:1px solid #334155; border-radius:8px; padding:12px 14px; margin:14px 0; font-family:monospace; font-size:13px; }}
  label {{ display:block; font-size:13px; margin:10px 0 4px; color:#e2e8f0; }}
  input[type=file] {{ width:100%; background:#0f172a; color:#e2e8f0; padding:8px; border:1px solid #475569; border-radius:6px; box-sizing:border-box; }}
  button {{ margin-top:14px; background:#16a34a; color:#fff; border:0; border-radius:8px; padding:10px 18px; font-weight:700; cursor:pointer; font-size:14px; }}
  button:hover {{ background:#15803d; }}
  a.lnk {{ display:inline-block; margin-right:10px; margin-top:8px; color:#38bdf8; text-decoration:none; font-size:13px; }}
</style>
</head>
<body>
<div class="card">
  <h1>Aether-x86 OTA &amp; Multiplayer Server (Local Gratis)</h1>
  <p>Sem cartao de credito e sem nuvem paga. Suporta OTA e Jogos Online em rede local!</p>
  <ul>{urls_html}</ul>
  {banner}
  <div class="box">
    <div>Versao: <b>v{html.escape(ver)} (Build {code})</b></div>
    <div>kernel.bin: <b>{ksz} bytes</b> · CRC32: <b>{kcrc}</b></div>
    <div>apkg.bin:   <b>{asz} bytes</b> · CRC32: <b>{acrc}</b></div>
    <div>Salas Multiplayer ativas: <b>{len(MP.list_rooms())}</b></div>
  </div>
  <form method="POST" action="/upload" enctype="multipart/form-data">
    <label>Atualizar kernel.bin (max 384 KB):</label>
    <input type="file" name="kernel" accept=".bin" />
    <label>Atualizar apkg.bin (max 512 KB):</label>
    <input type="file" name="apkg" accept=".bin" />
    <button type="submit">Publicar Nova Build no Servidor OTA</button>
  </form>
  <div style="margin-top:14px">
    <a class="lnk" href="/mp" style="background:#2563eb;color:#fff;padding:8px 14px;border-radius:7px;font-weight:700">Abrir Arena Multiplayer (/mp)</a>
    <a class="lnk" href="/ota/manifest.txt">manifest.txt</a>
    <a class="lnk" href="/api/mp/lobby">Multiplayer Lobby JSON</a>
  </div>
</div>
</body>
</html>"""
        self._send_bytes(200, "text/html; charset=utf-8", page.encode("utf-8"))

    def _render_mp(self):
        mp_html = """<!DOCTYPE html>
<html lang="pt-BR">
<head>
<meta charset="utf-8" />
<meta name="viewport" content="width=device-width,initial-scale=1" />
<title>Aether-x86 Arena Multiplayer Local (PvP OS &lt;-&gt; Navegador)</title>
<style>
  body { font-family: system-ui, sans-serif; background:#090d16; color:#f1f5f9; margin:0; padding:16px; }
  .wrap { max-width:960px; margin:0 auto; }
  .top { display:flex; flex-wrap:wrap; justify-content:space-between; align-items:center; gap:10px; margin-bottom:14px; }
  h1 { margin:0; font-size:20px; color:#38bdf8; }
  .card { background:#111827; border:1px solid #1e293b; border-radius:12px; padding:16px; margin-bottom:14px; }
  .row { display:flex; flex-wrap:wrap; gap:8px; align-items:center; }
  input { background:#090d16; border:1px solid #334155; color:#f8fafc; border-radius:8px; padding:8px 10px; font-size:14px; }
  button { background:#2563eb; color:#fff; border:0; border-radius:8px; padding:9px 14px; font-weight:600; cursor:pointer; }
  button:hover { background:#1d4ed8; }
  .btn-g { background:#16a34a; } .btn-r { background:#dc2626; } .btn-s { background:#334155; }
  .games { display:grid; grid-template-columns:repeat(auto-fit,minmax(210px,1fr)); gap:10px; margin-top:12px; }
  .gcard { background:#0b1220; border:1px solid #1e293b; border-radius:10px; padding:12px; }
  .grid10 { display:grid; grid-template-columns:repeat(10,24px); gap:3px; }
  .cell10 { width:24px; height:24px; border-radius:4px; border:1px solid #0e7490; background:#0c4a6e; color:#fff; font-weight:700; cursor:pointer; display:flex; align-items:center; justify-content:center; font-size:12px; }
  .grid3 { display:grid; grid-template-columns:repeat(3,72px); gap:8px; }
  .cell3 { width:72px; height:72px; border-radius:8px; border:1px solid #334155; background:#0b1220; color:#fff; font-size:28px; font-weight:800; cursor:pointer; }
  .grid7 { display:grid; grid-template-columns:repeat(7,38px); gap:5px; background:#1e3a8a; padding:10px; border-radius:10px; width:max-content; }
  .cell7 { width:38px; height:38px; border-radius:50%; border:0; background:#0b1220; cursor:pointer; }
  .chatbox { max-height:130px; overflow:auto; font-size:13px; background:#090d16; padding:8px; border-radius:8px; margin:10px 0; }
</style>
</head>
<body>
<div class="wrap">
  <div class="top">
    <div>
      <h1>Arena Multiplayer Local (PvP OS &lt;-&gt; Navegador)</h1>
      <div style="font-size:12px;color:#94a3b8">Conectado direto ao ota_server.py local — aponte o Aether-x86 para este IP na porta 8080 (botao LAN).</div>
    </div>
    <a href="/" style="color:#38bdf8;font-size:13px;text-decoration:none">&larr; Voltar ao OTA</a>
  </div>
  <div id="lobbyView">
    <div class="card">
      <div class="row">
        <input id="nick" value="WebPlayer" placeholder="Seu apelido" />
        <input id="code" placeholder="Sala (opcional)" style="text-transform:uppercase;width:130px" />
        <button class="btn-s" onclick="refreshLobby()">Atualizar Salas</button>
      </div>
      <div class="games">
        <div class="gcard"><b>Batalha Naval Online</b><div style="font-size:12px;color:#94a3b8;margin:4px 0 8px">gabrielbiasi/batalha-naval-em-c (MIT)</div><button onclick="joinGame('battleship')">Jogar</button></div>
        <div class="gcard"><b>Jogo da Velha TCP</b><div style="font-size:12px;color:#94a3b8;margin:4px 0 8px">VPariz/jogo-da-velha-sockets-tcp (MIT)</div><button onclick="joinGame('tictactoe')">Jogar</button></div>
        <div class="gcard"><b>Snake Arena TCP</b><div style="font-size:12px;color:#94a3b8;margin:4px 0 8px">manhminno/Multiplayer-Snake-Game (MIT)</div><button onclick="joinGame('snake')">Jogar</button></div>
        <div class="gcard"><b>Connect Four Online</b><div style="font-size:12px;color:#94a3b8;margin:4px 0 8px">Sakib62/Connect-Four (MIT)</div><button onclick="joinGame('connect4')">Jogar</button></div>
      </div>
    </div>
    <div class="card"><b>Salas Ativas</b><div id="roomsList" style="margin-top:8px;color:#94a3b8;font-size:14px">Carregando...</div></div>
  </div>
  <div id="matchView" style="display:none" class="card">
    <div class="top">
      <div id="hudTitle" style="font-weight:700"></div>
      <div class="row">
        <button class="btn-g" onclick="act('rematch',0,0)">Revanche</button>
        <button class="btn-r" onclick="leaveRoom()">Sair</button>
      </div>
    </div>
    <div id="noteBar" style="background:#1e3a8a;padding:8px 12px;border-radius:8px;margin-bottom:12px;font-size:14px"></div>
    <div id="boardArea"></div>
    <div class="chatbox" id="chatBox"></div>
    <div class="row"><input id="chatIn" placeholder="Mensagem..." style="flex:1" onkeydown="if(event.key==='Enter')sendChat()"><button onclick="sendChat()">Enviar</button></div>
  </div>
</div>
<script>
let pid='', code='', state=null, timer=null;
const esc=s=>String(s).replace(/[&<>]/g,m=>({'&':'&amp;','<':'&lt;','>':'&gt;'}[m]));
async function refreshLobby(){
  const r=await fetch('/api/mp/lobby').then(x=>x.json());
  const el=document.getElementById('roomsList');
  if(!r.rooms||!r.rooms.length){el.innerHTML='Nenhuma sala aberta ainda.';return;}
  el.innerHTML=r.rooms.map(rm=>`<div class="row" style="justify-content:space-between;padding:6px 0;border-bottom:1px solid #1e293b"><span><b>#${esc(rm.code)}</b> (${esc(rm.game)}) · ${esc(rm.p1)} vs ${esc(rm.p2||'---')} [${rm.players}/2]</span>${rm.players<2?`<button onclick="joinGame('${rm.game}','${rm.code}')">Entrar</button>`:'<span>Lotada</span>'}</div>`).join('');
}
async function joinGame(game,rmCode){
  const name=document.getElementById('nick').value||'WebPlayer';
  const c=(rmCode!==undefined?rmCode:document.getElementById('code').value).trim().toUpperCase();
  const res=await fetch('/api/mp/join',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({game,room:c,name})}).then(x=>x.json());
  if(!res.ok){alert(res.error);return;}
  pid=res.pid; code=res.state.code; state=res.state;
  document.getElementById('lobbyView').style.display='none';
  document.getElementById('matchView').style.display='block';
  renderMatch();
  clearInterval(timer);
  timer=setInterval(pollState, state.game==='snake'?220:800);
}
async function pollState(){
  if(!code||!pid)return;
  const res=await fetch(`/api/mp/state?room=${encodeURIComponent(code)}&pid=${encodeURIComponent(pid)}`).then(x=>x.json());
  if(res.ok){state=res.state;renderMatch();}
}
async function act(op,a,b){
  const res=await fetch('/api/mp/act',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({room:code,pid,op,a,b})}).then(x=>x.json());
  if(res.ok){state=res.state;renderMatch();}
}
async function sendChat(){
  const t=document.getElementById('chatIn').value.trim(); if(!t)return;
  document.getElementById('chatIn').value='';
  const res=await fetch(`/api/mp/do?op=chat&room=${encodeURIComponent(code)}&pid=${encodeURIComponent(pid)}&text=${encodeURIComponent(t)}`).then(x=>x.json());
  if(res.ok){state=res.state;renderMatch();}
}
async function leaveRoom(){
  clearInterval(timer);
  await fetch(`/api/mp/do?op=leave&room=${encodeURIComponent(code)}&pid=${encodeURIComponent(pid)}`);
  code=''; pid=''; state=null;
  document.getElementById('matchView').style.display='none';
  document.getElementById('lobbyView').style.display='block';
  refreshLobby();
}
function renderMatch(){
  if(!state)return;
  document.getElementById('hudTitle').textContent=`#${state.code} | P1 ${state.p1Name} (${state.s1}) x ${state.p2Name} (${state.s2}) [Voce: P${state.seat}]`;
  document.getElementById('noteBar').textContent=state.note;
  document.getElementById('chatBox').innerHTML=(state.chat||[]).map(x=>`<div>${esc(x)}</div>`).join('');
  const b=document.getElementById('boardArea');
  if(state.game==='battleship'){
    let my='',en='';
    for(let i=0;i<100;i++){
      const mv=state.myBoard[i], ev=state.enemyFog[i];
      const mc=mv===3?'#dc2626':mv===2?'#475569':mv===1?'#38bdf8':'#0f172a';
      const ec=ev===3?'#ef4444':ev===2?'#475569':'#0c4a6e';
      my+=`<div class="cell10" style="background:${mc}">${mv===3?'X':mv===2?'·':''}</div>`;
      en+=`<button class="cell10" style="background:${ec}" onclick="act('shoot',${i%10},${Math.floor(i/10)})">${ev===3?'X':ev===2?'·':''}</button>`;
    }
    b.innerHTML=`<div class="row" style="gap:24px"><div><div style="font-size:12px;margin-bottom:6px">MINHA FROTA</div><div class="grid10">${my}</div></div><div><div style="font-size:12px;margin-bottom:6px">RADAR INIMIGO</div><div class="grid10">${en}</div></div></div>`;
  }else if(state.game==='tictactoe'){
    b.innerHTML='<div class="grid3">'+state.ttt.map((v,i)=>`<button class="cell3" onclick="act('move',${i},0)">${v===1?'X':v===2?'O':''}</button>`).join('')+'</div>';
  }else if(state.game==='connect4'){
    let h='<div class="grid7">';
    for(let r=0;r<6;r++)for(let c=0;c<7;c++){
      const v=state.c4[r*7+c], col=v===1?'#ef4444':v===2?'#facc15':'#0b1220';
      h+=`<button class="cell7" style="background:${col}" onclick="act('drop',${c},0)"></button>`;
    }
    b.innerHTML=h+'</div>';
  }else{
    b.innerHTML=`<canvas id="snCv" width="450" height="270" style="background:#020617;border:1px solid #38bdf8;border-radius:8px"></canvas>
    <div class="row" style="margin-top:8px"><button onclick="act('dir',0,0)">^ Cima</button><button onclick="act('dir',2,0)">&lt; Esq</button><button onclick="act('dir',1,0)">v Baixo</button><button onclick="act('dir',3,0)">Dir &gt;</button></div>`;
    const ctx=document.getElementById('snCv').getContext('2d'), cs=15;
    ctx.fillStyle='#ef4444'; ctx.fillRect(state.food.x*cs+2,state.food.y*cs+2,cs-4,cs-4);
    ctx.fillStyle='#22c55e'; state.snake1.forEach(p=>ctx.fillRect(p.x*cs+1,p.y*cs+1,cs-2,cs-2));
    ctx.fillStyle='#f97316'; state.snake2.forEach(p=>ctx.fillRect(p.x*cs+1,p.y*cs+1,cs-2,cs-2));
  }
}
window.addEventListener('keydown',e=>{
  if(!state||state.game!=='snake'||document.activeElement.id==='chatIn')return;
  if(e.key==='ArrowUp'||e.key==='w')act('dir',0,0);
  if(e.key==='ArrowDown'||e.key==='s')act('dir',1,0);
  if(e.key==='ArrowLeft'||e.key==='a')act('dir',2,0);
  if(e.key==='ArrowRight'||e.key==='d')act('dir',3,0);
});
refreshLobby();
setInterval(()=>{if(!code)refreshLobby();},3000);
</script>
</body>
</html>"""
        self._send_bytes(200, "text/html; charset=utf-8", mp_html.encode("utf-8"))

    def do_GET(self):
        parsed = urlparse(self.path)
        p = parsed.path
        qs = parse_qs(parsed.query)
        q1 = lambda k, d="": qs.get(k, [d])[0]
        fmt = q1("format")

        if p in ("/", "/ota", "/ota/", "/ota/index.html"):
            self._render_home(msg=q1("msg"), is_err=q1("err") == "1")
            return
        if p in ("/mp", "/mp/"):
            self._render_mp()
            return
        if p in ("/ota/manifest.txt", "/manifest.txt"):
            prefix = "/ota" if p.startswith("/ota/") else ""
            self._send_bytes(200, "text/plain; charset=utf-8", build_manifest(prefix))
            return
        if p in ("/ota/kernel.bin", "/kernel.bin"):
            if not os.path.isfile(KERNEL_PATH):
                self._send_bytes(404, "text/plain; charset=utf-8", b"kernel.bin nao encontrado")
                return
            self._send_bytes(200, "application/octet-stream", open(KERNEL_PATH, "rb").read())
            return
        if p in ("/ota/apkg.bin", "/apkg.bin"):
            if not os.path.isfile(APKG_PATH):
                self._send_bytes(404, "text/plain; charset=utf-8", b"apkg.bin nao encontrado")
                return
            self._send_bytes(200, "application/octet-stream", open(APKG_PATH, "rb").read())
            return

        # Multiplayer endpoints
        if p == "/api/mp/lobby":
            if fmt == "txt":
                self._send_bytes(200, "text/plain; charset=utf-8", MP.lobby_txt().encode("utf-8"))
            else:
                self._send_bytes(200, "application/json", json.dumps({"ok": True, "rooms": MP.list_rooms()}).encode("utf-8"))
            return
        if p == "/api/mp/join":
            ok, room, _seat, pid, err = MP.join_room(q1("game"), q1("room") or q1("code"), q1("name"), q1("pid"))
            if not ok:
                body = f"OK=0\nERR={err}\n".encode("utf-8") if fmt == "txt" else json.dumps({"ok": False, "error": err}).encode("utf-8")
                self._send_bytes(400, "text/plain" if fmt == "txt" else "application/json", body)
                return
            self._send_mp_room(room["code"], pid, fmt, f"PID={pid}\n")
            return
        if p == "/api/mp/state":
            self._send_mp_room(q1("room") or q1("code"), q1("pid"), fmt)
            return
        if p == "/api/mp/do":
            op = q1("op")
            rc = q1("room") or q1("code")
            pid = q1("pid")
            if op == "chat":
                ok, room, err = MP.chat(rc, pid, q1("text"))
                if not ok:
                    body = f"OK=0\nERR={err}\n".encode("utf-8") if fmt == "txt" else json.dumps({"ok": False, "error": err}).encode("utf-8")
                    self._send_bytes(400, "text/plain" if fmt == "txt" else "application/json", body)
                    return
                self._send_mp_room(room["code"], pid, fmt)
                return
            if op == "leave":
                MP.leave(rc, pid)
                self._send_bytes(200, "text/plain; charset=utf-8", b"OK=1\nLEFT=1\n")
                return
            ok, room, err = MP.act(rc, pid, op, q1("a", "0"), q1("b", "0"))
            if not ok:
                body = f"OK=0\nERR={err}\n".encode("utf-8") if fmt == "txt" else json.dumps({"ok": False, "error": err}).encode("utf-8")
                self._send_bytes(400, "text/plain" if fmt == "txt" else "application/json", body)
                return
            self._send_mp_room(room["code"], pid, fmt)
            return

        self._send_bytes(404, "text/plain; charset=utf-8", b"Nao encontrado")

    def do_POST(self):
        parsed = urlparse(self.path)
        p = parsed.path
        qs = parse_qs(parsed.query)
        fmt = qs.get("format", [""])[0]
        clen = int(self.headers.get("Content-Length", "0"))

        if p in ("/api/mp/join", "/api/mp/act", "/api/mp/chat", "/api/mp/leave"):
            if clen <= 0 or clen > 8192:
                self._send_bytes(400, "application/json", b'{"ok":false,"error":"Payload invalido."}')
                return
            try:
                data = json.loads(self.rfile.read(clen).decode("utf-8", errors="ignore"))
            except Exception:
                self._send_bytes(400, "application/json", b'{"ok":false,"error":"JSON invalido."}')
                return
            fmt = fmt or str(data.get("format", ""))
            if p == "/api/mp/join":
                ok, room, _seat, pid, err = MP.join_room(
                    data.get("game"), data.get("room") or data.get("code"), data.get("name"), data.get("pid", "")
                )
                if not ok:
                    body = f"OK=0\nERR={err}\n".encode("utf-8") if fmt == "txt" else json.dumps({"ok": False, "error": err}).encode("utf-8")
                    self._send_bytes(400, "text/plain" if fmt == "txt" else "application/json", body)
                    return
                self._send_mp_room(room["code"], pid, fmt, f"PID={pid}\n")
                return
            if p == "/api/mp/act":
                ok, room, err = MP.act(
                    data.get("room") or data.get("code"), data.get("pid"), data.get("op"), data.get("a"), data.get("b")
                )
                if not ok:
                    body = f"OK=0\nERR={err}\n".encode("utf-8") if fmt == "txt" else json.dumps({"ok": False, "error": err}).encode("utf-8")
                    self._send_bytes(400, "text/plain" if fmt == "txt" else "application/json", body)
                    return
                self._send_mp_room(room["code"], str(data.get("pid", "")), fmt)
                return
            if p == "/api/mp/chat":
                ok, room, err = MP.chat(data.get("room") or data.get("code"), data.get("pid"), data.get("text"))
                if not ok:
                    body = f"OK=0\nERR={err}\n".encode("utf-8") if fmt == "txt" else json.dumps({"ok": False, "error": err}).encode("utf-8")
                    self._send_bytes(400, "text/plain" if fmt == "txt" else "application/json", body)
                    return
                self._send_mp_room(room["code"], str(data.get("pid", "")), fmt)
                return
            MP.leave(data.get("room") or data.get("code"), data.get("pid"))
            self._send_bytes(200, "application/json", b'{"ok":true}')
            return

        if p != "/upload":
            self._send_bytes(404, "text/plain; charset=utf-8", b"Nao encontrado")
            return
        if clen <= 0 or clen > (MAX_KERNEL_BYTES + MAX_APKG_BYTES + 65536):
            self._render_home("Envio invalido ou grande demais.", is_err=True)
            return
        body = self.rfile.read(clen)
        files = parse_multipart(self.headers.get("Content-Type", ""), body)
        updated = []

        kdata = files.get("kernel", b"")
        if kdata:
            if len(kdata) < 16384 or len(kdata) > MAX_KERNEL_BYTES or kdata[:5] != KERNEL_MAGIC:
                self._render_home("kernel.bin invalido (assinatura ou tamanho fora do limite).", is_err=True)
                return
            tmp = KERNEL_PATH + ".tmp"
            with open(tmp, "wb") as f:
                f.write(kdata)
            os.replace(tmp, KERNEL_PATH)
            updated.append(f"kernel.bin ({zlib.crc32(kdata) & 0xFFFFFFFF:08x})")

        adata = files.get("apkg", b"")
        if adata:
            if len(adata) < 64 or len(adata) > MAX_APKG_BYTES or adata[:4] != APKG_MAGIC:
                self._render_home("apkg.bin invalido (assinatura APKG ou tamanho fora do limite).", is_err=True)
                return
            tmp = APKG_PATH + ".tmp"
            with open(tmp, "wb") as f:
                f.write(adata)
            os.replace(tmp, APKG_PATH)
            updated.append(f"apkg.bin ({zlib.crc32(adata) & 0xFFFFFFFF:08x})")

        if not updated:
            self._render_home("Selecione pelo menos um arquivo (kernel.bin ou apkg.bin).", is_err=True)
            return
        self._render_home("Build publicada: " + ", ".join(updated) + "!")


def _snake_loop():
    while True:
        time.sleep(0.18)
        MP.step_snakes()


def main():
    ap = argparse.ArgumentParser(description="Servidor OTA & Multiplayer gratuito para Aether-x86 OS")
    ap.add_argument("--port", type=int, default=8080, help="Porta HTTP (padrao: 8080)")
    ap.add_argument("--host", default="0.0.0.0", help="Interface (padrao: 0.0.0.0)")
    args = ap.parse_args()

    t = threading.Thread(target=_snake_loop, daemon=True)
    t.start()

    srv = ThreadingHTTPServer((args.host, args.port), OTAHandler)
    ver, code = read_version()
    ksz, kcrc = file_info(KERNEL_PATH)
    asz, acrc = file_info(APKG_PATH)
    print("=" * 60)
    print(f"  Aether-x86 OTA & Multiplayer Server (GRATIS, sem cartao)")
    print(f"  Versao: v{ver} (Build {code})")
    print(f"  kernel.bin: {ksz} B (CRC32 {kcrc})")
    print(f"  apkg.bin:   {asz} B (CRC32 {acrc})")
    print("  URLs para OTA / Multiplayer LAN no Aether-x86:")
    for ip in get_local_ips():
        print(f"    -> http://{ip}:{args.port}/ota/manifest.txt")
    print(f"  Painel: http://localhost:{args.port}/")
    print("=" * 60, flush=True)
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        print("\nServidor encerrado.")


if __name__ == "__main__":
    main()

