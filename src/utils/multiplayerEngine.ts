import crypto from 'node:crypto';

export type MpGameId = 'battleship' | 'tictactoe' | 'snake' | 'connect4';
export type MpSeat = 1 | 2;

export interface MpPlayerInfo {
  seat: MpSeat;
  name: string;
  connected: boolean;
  score: number;
  lastSeenMs: number;
}

export interface MpChatMessage {
  id: number;
  seat: MpSeat | 0;
  sender: string;
  text: string;
  ts: number;
}

export interface MpRoomSummary {
  code: string;
  game: MpGameId;
  status: 'waiting' | 'setup' | 'playing' | 'finished';
  players: { seat: MpSeat; name: string; score: number }[];
  turn: 0 | MpSeat;
  winner: 0 | MpSeat | 3; // 3 = draw
  createdAt: number;
  updatedAt: number;
}

export interface BattleshipState {
  // Cell values for owner board: 0=water, 1=ship, 2=miss, 3=hit
  boards: [number[], number[]];
  ready: [boolean, boolean];
  shipsLeft: [number, number]; // number of remaining ship cells
  lastShot?: { by: MpSeat; x: number; y: number; hit: boolean; sunk?: number };
}

export interface TicTacToeState {
  board: number[]; // 9 cells: 0=empty, 1=X (P1), 2=O (P2)
  starter: MpSeat;
  winLine: number[] | null;
}

export interface Connect4State {
  // 6 rows x 7 cols, index = r * 7 + c
  board: number[];
  lastMove?: { col: number; row: number; seat: MpSeat };
  winCells: number[] | null;
}

export interface SnakePoint {
  x: number;
  y: number;
}

export type SnakeDir = 'U' | 'D' | 'L' | 'R';

export interface SnakeState {
  width: number;
  height: number;
  snakes: [SnakePoint[], SnakePoint[]];
  dirs: [SnakeDir, SnakeDir];
  nextDirs: [SnakeDir, SnakeDir];
  alive: [boolean, boolean];
  food: SnakePoint;
  tickCount: number;
  lastTickMs: number;
}

export interface MpRoom {
  code: string;
  game: MpGameId;
  status: 'waiting' | 'setup' | 'playing' | 'finished';
  turn: 0 | MpSeat;
  winner: 0 | MpSeat | 3; // 0=none, 1=P1, 2=P2, 3=draw
  players: [MpPlayerInfo | null, MpPlayerInfo | null];
  tokens: [string | null, string | null];
  chat: MpChatMessage[];
  nextChatId: number;
  seq: number;
  createdAt: number;
  updatedAt: number;
  note: string;
  battleship?: BattleshipState;
  tictactoe?: TicTacToeState;
  connect4?: Connect4State;
  snake?: SnakeState;
}

export interface MpClientView {
  code: string;
  game: MpGameId;
  status: 'waiting' | 'setup' | 'playing' | 'finished';
  seat: 0 | MpSeat;
  turn: 0 | MpSeat;
  winner: 0 | MpSeat | 3;
  seq: number;
  note: string;
  players: { seat: MpSeat; name: string; score: number; connected: boolean }[];
  chat: MpChatMessage[];
  battleship?: {
    myBoard: number[];
    enemyFog: number[]; // 0=unknown, 2=miss, 3=hit (never leaks hidden ships)
    ready: [boolean, boolean];
    shipsLeft: [number, number];
    lastShot?: { by: MpSeat; x: number; y: number; hit: boolean };
  };
  tictactoe?: TicTacToeState;
  connect4?: Connect4State;
  snake?: SnakeState;
}

export const BATTLESHIP_FLEET = [5, 4, 3, 3, 2];
export const SNAKE_W = 30;
export const SNAKE_H = 18;
export const CONNECT4_COLS = 7;
export const CONNECT4_ROWS = 6;

export const GAME_TITLES: Record<MpGameId, string> = {
  battleship: 'Batalha Naval (gabrielbiasi/batalha-naval-em-c · MIT)',
  tictactoe: 'Jogo da Velha TCP (VPariz/jogo-da-velha-sockets-tcp · MIT)',
  snake: 'Snake Arena TCP (manhminno/Multiplayer-Snake-Game · MIT)',
  connect4: 'Connect Four Online (Sakib62/Connect-Four · MIT)',
};

export function sanitizeName(raw: unknown, fallback = 'Jogador'): string {
  const s = String(raw ?? '')
    .replace(/[^a-zA-Z0-9 _.-]/g, '')
    .trim()
    .slice(0, 16);
  return s || fallback;
}

export function sanitizeRoomCode(raw: unknown): string {
  return String(raw ?? '')
    .toUpperCase()
    .replace(/[^A-Z0-9]/g, '')
    .slice(0, 6);
}

export function sanitizeChatText(raw: unknown): string {
  return String(raw ?? '')
    .replace(/[\r\n\t|]/g, ' ')
    .replace(/[^\x20-\x7EÀ-ÿ]/g, '')
    .trim()
    .slice(0, 80);
}

export function isValidGameId(v: unknown): v is MpGameId {
  return v === 'battleship' || v === 'tictactoe' || v === 'snake' || v === 'connect4';
}

export function generateRandomFleet(rng: () => number = Math.random): number[] {
  const board = new Array<number>(100).fill(0);
  for (const size of BATTLESHIP_FLEET) {
    let placed = false;
    for (let attempt = 0; attempt < 200 && !placed; attempt++) {
      const horiz = rng() < 0.5;
      const x = Math.floor(rng() * (horiz ? 11 - size : 10));
      const y = Math.floor(rng() * (horiz ? 10 : 11 - size));
      let clear = true;
      for (let i = 0; i < size; i++) {
        const cx = horiz ? x + i : x;
        const cy = horiz ? y : y + i;
        if (board[cy * 10 + cx] !== 0) {
          clear = false;
          break;
        }
      }
      if (clear) {
        for (let i = 0; i < size; i++) {
          const cx = horiz ? x + i : x;
          const cy = horiz ? y : y + i;
          board[cy * 10 + cx] = 1;
        }
        placed = true;
      }
    }
    if (!placed) {
      // Deterministic fallback row placement
      const row = BATTLESHIP_FLEET.indexOf(size) * 2;
      for (let i = 0; i < size; i++) board[row * 10 + i] = 1;
    }
  }
  return board;
}

export function validateFleetBoard(board: number[]): boolean {
  if (!Array.isArray(board) || board.length !== 100) return false;
  let shipCells = 0;
  for (const c of board) {
    if (c !== 0 && c !== 1) return false;
    if (c === 1) shipCells++;
  }
  const expected = BATTLESHIP_FLEET.reduce((a, b) => a + b, 0); // 17
  return shipCells === expected;
}

function createInitialGameState(game: MpGameId, starter: MpSeat = 1): Pick<
  MpRoom,
  'status' | 'turn' | 'winner' | 'note' | 'battleship' | 'tictactoe' | 'connect4' | 'snake'
> {
  if (game === 'battleship') {
    const b1 = generateRandomFleet();
    const b2 = generateRandomFleet();
    const total = BATTLESHIP_FLEET.reduce((a, b) => a + b, 0);
    return {
      status: 'playing',
      turn: starter,
      winner: 0,
      note: 'Frota posicionada! Clique no radar inimigo para disparar.',
      battleship: {
        boards: [b1, b2],
        ready: [true, true],
        shipsLeft: [total, total],
      },
    };
  }
  if (game === 'tictactoe') {
    return {
      status: 'playing',
      turn: starter,
      winner: 0,
      note: starter === 1 ? 'START:P1 (X joga primeiro)' : 'START:P2 (O joga primeiro)',
      tictactoe: {
        board: new Array<number>(9).fill(0),
        starter,
        winLine: null,
      },
    };
  }
  if (game === 'connect4') {
    return {
      status: 'playing',
      turn: starter,
      winner: 0,
      note: 'Escolha uma coluna (1-7) para soltar sua ficha.',
      connect4: {
        board: new Array<number>(CONNECT4_ROWS * CONNECT4_COLS).fill(0),
        winCells: null,
      },
    };
  }
  // snake
  return {
    status: 'playing',
    turn: 0,
    winner: 0,
    note: 'Arena Snake Multiplayer ao vivo!',
    snake: {
      width: SNAKE_W,
      height: SNAKE_H,
      snakes: [
        [
          { x: 6, y: 9 },
          { x: 5, y: 9 },
          { x: 4, y: 9 },
          { x: 3, y: 9 },
        ],
        [
          { x: SNAKE_W - 7, y: 9 },
          { x: SNAKE_W - 6, y: 9 },
          { x: SNAKE_W - 5, y: 9 },
          { x: SNAKE_W - 4, y: 9 },
        ],
      ],
      dirs: ['R', 'L'],
      nextDirs: ['R', 'L'],
      alive: [true, true],
      food: { x: Math.floor(SNAKE_W / 2), y: 5 },
      tickCount: 0,
      lastTickMs: Date.now(),
    },
  };
}

function checkTicTacToeWinner(board: number[]): { winner: 0 | MpSeat | 3; line: number[] | null } {
  const lines = [
    [0, 1, 2],
    [3, 4, 5],
    [6, 7, 8],
    [0, 3, 6],
    [1, 4, 7],
    [2, 5, 8],
    [0, 4, 8],
    [2, 4, 6],
  ];
  for (const line of lines) {
    const a = board[line[0]];
    if (a !== 0 && a === board[line[1]] && a === board[line[2]]) {
      return { winner: a as MpSeat, line };
    }
  }
  if (board.every((c) => c !== 0)) {
    return { winner: 3, line: null };
  }
  return { winner: 0, line: null };
}

function checkConnect4Winner(board: number[]): { winner: 0 | MpSeat | 3; cells: number[] | null } {
  const dirs = [
    [0, 1],
    [1, 0],
    [1, 1],
    [1, -1],
  ];
  for (let r = 0; r < CONNECT4_ROWS; r++) {
    for (let c = 0; c < CONNECT4_COLS; c++) {
      const p = board[r * CONNECT4_COLS + c];
      if (!p) continue;
      for (const [dr, dc] of dirs) {
        const cells = [r * CONNECT4_COLS + c];
        for (let step = 1; step < 4; step++) {
          const nr = r + dr * step;
          const nc = c + dc * step;
          if (nr < 0 || nr >= CONNECT4_ROWS || nc < 0 || nc >= CONNECT4_COLS) break;
          if (board[nr * CONNECT4_COLS + nc] !== p) break;
          cells.push(nr * CONNECT4_COLS + nc);
        }
        if (cells.length === 4) {
          return { winner: p as MpSeat, cells };
        }
      }
    }
  }
  if (board.every((v) => v !== 0)) {
    return { winner: 3, cells: null };
  }
  return { winner: 0, cells: null };
}

export class MultiplayerEngine {
  private rooms = new Map<string, MpRoom>();

  constructor(private readonly nowFn: () => number = () => Date.now()) {}

  private genRoomCode(): string {
    const chars = 'ABCDEFGHJKLMNPQRSTUVWXYZ23456789';
    for (let k = 0; k < 32; k++) {
      let code = '';
      for (let i = 0; i < 4; i++) {
        code += chars[crypto.randomInt(0, chars.length)];
      }
      if (!this.rooms.has(code)) return code;
    }
    return `R${crypto.randomInt(100, 999)}`;
  }

  private genToken(): string {
    return crypto.randomBytes(8).toString('hex');
  }

  pruneStaleRooms(maxIdleMs = 15 * 60 * 1000): number {
    const cutoff = this.nowFn() - maxIdleMs;
    let removed = 0;
    for (const [code, room] of this.rooms.entries()) {
      if (room.updatedAt < cutoff) {
        this.rooms.delete(code);
        removed++;
      }
    }
    return removed;
  }

  listRooms(): MpRoomSummary[] {
    this.pruneStaleRooms();
    const out: MpRoomSummary[] = [];
    for (const room of this.rooms.values()) {
      const players: { seat: MpSeat; name: string; score: number }[] = [];
      if (room.players[0]) {
        players.push({ seat: 1, name: room.players[0].name, score: room.players[0].score });
      }
      if (room.players[1]) {
        players.push({ seat: 2, name: room.players[1].name, score: room.players[1].score });
      }
      out.push({
        code: room.code,
        game: room.game,
        status: room.status,
        players,
        turn: room.turn,
        winner: room.winner,
        createdAt: room.createdAt,
        updatedAt: room.updatedAt,
      });
    }
    out.sort((a, b) => b.updatedAt - a.updatedAt);
    return out;
  }

  getRoom(code: string): MpRoom | undefined {
    return this.rooms.get(sanitizeRoomCode(code));
  }

  joinOrCreateRoom(params: {
    game?: unknown;
    roomCode?: unknown;
    name?: unknown;
    existingPid?: unknown;
  }): { ok: true; room: MpRoom; seat: MpSeat; pid: string } | { ok: false; error: string } {
    this.pruneStaleRooms();
    const cleanCode = sanitizeRoomCode(params.roomCode);
    const cleanName = sanitizeName(params.name, 'AetherPlayer');
    const game: MpGameId = isValidGameId(params.game) ? params.game : 'battleship';
    const now = this.nowFn();

    let room: MpRoom | undefined;
    if (cleanCode) {
      room = this.rooms.get(cleanCode);
      if (!room) {
        // Create room with requested code if it doesn't exist
        room = this.createEmptyRoom(cleanCode, game, now);
      }
    } else {
      // Quick join waiting room of matching game
      for (const candidate of this.rooms.values()) {
        if (candidate.game === game && (!candidate.players[0] || !candidate.players[1])) {
          room = candidate;
          break;
        }
      }
      if (!room) {
        room = this.createEmptyRoom(this.genRoomCode(), game, now);
      }
    }

    // Reconnect existing token if same player
    const pidArg = typeof params.existingPid === 'string' ? params.existingPid.trim() : '';
    if (pidArg) {
      if (room.tokens[0] === pidArg && room.players[0]) {
        room.players[0].connected = true;
        room.players[0].lastSeenMs = now;
        room.players[0].name = cleanName;
        room.updatedAt = now;
        return { ok: true, room, seat: 1, pid: pidArg };
      }
      if (room.tokens[1] === pidArg && room.players[1]) {
        room.players[1].connected = true;
        room.players[1].lastSeenMs = now;
        room.players[1].name = cleanName;
        room.updatedAt = now;
        return { ok: true, room, seat: 2, pid: pidArg };
      }
    }

    let seat: MpSeat;
    if (!room.players[0]) {
      seat = 1;
    } else if (!room.players[1]) {
      seat = 2;
    } else {
      return { ok: false, error: 'Sala lotada (2/2 jogadores conectados).' };
    }

    const token = this.genToken();
    room.players[seat - 1] = {
      seat,
      name: cleanName,
      connected: true,
      score: 0,
      lastSeenMs: now,
    };
    room.tokens[seat - 1] = token;

    if (room.players[0] && room.players[1]) {
      const starter: MpSeat = room.game === 'tictactoe' ? (crypto.randomInt(0, 2) === 0 ? 1 : 2) : 1;
      Object.assign(room, createInitialGameState(room.game, starter));
      this.appendSystemChat(room, `${cleanName} entrou como P${seat}. Partida iniciada!`);
    } else {
      room.status = 'waiting';
      room.note = `Aguardando P2 entrar na sala ${room.code}...`;
      this.appendSystemChat(room, `${cleanName} abriu a sala ${room.code}.`);
    }

    room.seq++;
    room.updatedAt = now;
    return { ok: true, room, seat, pid: token };
  }

  private createEmptyRoom(code: string, game: MpGameId, now: number): MpRoom {
    const init = createInitialGameState(game, 1);
    const room: MpRoom = {
      code,
      game,
      ...init,
      status: 'waiting',
      players: [null, null],
      tokens: [null, null],
      chat: [],
      nextChatId: 1,
      seq: 1,
      createdAt: now,
      updatedAt: now,
    };
    this.rooms.set(code, room);
    return room;
  }

  private appendSystemChat(room: MpRoom, text: string): void {
    room.chat.push({
      id: room.nextChatId++,
      seat: 0,
      sender: 'Sistema',
      text: text.slice(0, 80),
      ts: this.nowFn(),
    });
    if (room.chat.length > 16) room.chat.shift();
  }

  authenticateSeat(room: MpRoom, pid: unknown): 0 | MpSeat {
    if (typeof pid !== 'string' || !pid) return 0;
    if (room.tokens[0] === pid) return 1;
    if (room.tokens[1] === pid) return 2;
    return 0;
  }

  leaveRoom(code: string, pid: unknown): MpRoom | undefined {
    const room = this.getRoom(code);
    if (!room) return undefined;
    const seat = this.authenticateSeat(room, pid);
    if (!seat) return room;
    const leftName = room.players[seat - 1]?.name || `P${seat}`;
    room.players[seat - 1] = null;
    room.tokens[seat - 1] = null;
    if (!room.players[0] && !room.players[1]) {
      this.rooms.delete(room.code);
      return undefined;
    }
    room.status = 'waiting';
    room.winner = 0;
    room.note = `${leftName} saiu. Aguardando novo oponente.`;
    this.appendSystemChat(room, `${leftName} saiu da sala.`);
    room.seq++;
    room.updatedAt = this.nowFn();
    return room;
  }

  sendChat(code: string, pid: unknown, text: unknown): { ok: true; room: MpRoom } | { ok: false; error: string } {
    const room = this.getRoom(code);
    if (!room) return { ok: false, error: 'Sala nao encontrada.' };
    const seat = this.authenticateSeat(room, pid);
    if (!seat) return { ok: false, error: 'Token de jogador invalido.' };
    const clean = sanitizeChatText(text);
    if (!clean) return { ok: false, error: 'Mensagem vazia.' };
    const p = room.players[seat - 1];
    if (p) p.lastSeenMs = this.nowFn();
    room.chat.push({
      id: room.nextChatId++,
      seat,
      sender: p ? p.name : `P${seat}`,
      text: clean,
      ts: this.nowFn(),
    });
    if (room.chat.length > 16) room.chat.shift();
    room.seq++;
    room.updatedAt = this.nowFn();
    return { ok: true, room };
  }

  performAction(params: {
    code: unknown;
    pid: unknown;
    op: unknown;
    a?: unknown;
    b?: unknown;
  }): { ok: true; room: MpRoom } | { ok: false; error: string } {
    const room = this.getRoom(String(params.code ?? ''));
    if (!room) return { ok: false, error: 'Sala nao encontrada.' };

    const seat = this.authenticateSeat(room, params.pid);
    if (!seat) return { ok: false, error: 'Token de jogador invalido.' };

    const now = this.nowFn();
    const pInfo = room.players[seat - 1];
    if (pInfo) {
      pInfo.lastSeenMs = now;
      pInfo.connected = true;
    }

    const op = String(params.op ?? '').toLowerCase();
    const a = Number(params.a);
    const b = Number(params.b);

    if (op === 'rematch' || op === 'reset') {
      if (!room.players[0] || !room.players[1]) {
        return { ok: false, error: 'Aguardando 2o jogador para reiniciar.' };
      }
      const starter: MpSeat = room.game === 'tictactoe' ? (crypto.randomInt(0, 2) === 0 ? 1 : 2) : 1;
      Object.assign(room, createInitialGameState(room.game, starter));
      this.appendSystemChat(room, `P${seat} iniciou nova partida!`);
      room.seq++;
      room.updatedAt = now;
      return { ok: true, room };
    }

    if (room.status !== 'playing') {
      return { ok: false, error: room.status === 'waiting' ? 'Aguardando oponente.' : 'Partida ja encerrada (clique Revanche).' };
    }

    if (room.game === 'battleship' && room.battleship) {
      if (op === 'randomize' && room.battleship.lastShot === undefined && room.turn === 1) {
        room.battleship.boards[seat - 1] = generateRandomFleet();
        room.seq++;
        room.updatedAt = now;
        return { ok: true, room };
      }
      if (op !== 'shoot') return { ok: false, error: 'Acao invalida para Batalha Naval.' };
      if (room.turn !== seat) return { ok: false, error: 'Aguarde a vez do oponente.' };
      if (!Number.isInteger(a) || !Number.isInteger(b) || a < 0 || a > 9 || b < 0 || b > 9) {
        return { ok: false, error: 'Coordenada fora do tabuleiro 10x10.' };
      }
      const enemyIdx = seat === 1 ? 1 : 0;
      const eBoard = room.battleship.boards[enemyIdx];
      const cell = eBoard[b * 10 + a];
      if (cell === 2 || cell === 3) {
        return { ok: false, error: 'Coordenada ja foi atacada!' };
      }
      const hit = cell === 1;
      eBoard[b * 10 + a] = hit ? 3 : 2;
      if (hit) {
        room.battleship.shipsLeft[enemyIdx]--;
      }
      room.battleship.lastShot = { by: seat, x: a, y: b, hit };

      if (room.battleship.shipsLeft[enemyIdx] <= 0) {
        room.status = 'finished';
        room.winner = seat;
        if (room.players[seat - 1]) room.players[seat - 1]!.score++;
        room.note = `Vitoria de P${seat} (${room.players[seat - 1]?.name})! Toda frota inimiga afundou!`;
      } else {
        room.turn = hit ? seat : (seat === 1 ? 2 : 1);
        const colCh = String.fromCharCode(65 + a);
        room.note = hit
          ? `P${seat} acertou navio em ${colCh}${b + 1}! Joga de novo.`
          : `P${seat} atirou na agua em ${colCh}${b + 1}. Vez de P${room.turn}.`;
      }
      room.seq++;
      room.updatedAt = now;
      return { ok: true, room };
    }

    if (room.game === 'tictactoe' && room.tictactoe) {
      if (op !== 'move') return { ok: false, error: 'Acao invalida para Jogo da Velha.' };
      if (room.turn !== seat) return { ok: false, error: 'Nao e sua vez.' };
      // Supports 0..8 or 1..9 (VPariz/jogo-da-velha-sockets-tcp MOVE:<1-9>)
      const cellIdx = Number.isInteger(b) && b === 19 && a >= 1 && a <= 9 ? a - 1 : a;
      if (!Number.isInteger(cellIdx) || cellIdx < 0 || cellIdx > 8) {
        return { ok: false, error: 'Casa invalida (0-8).' };
      }
      if (room.tictactoe.board[cellIdx] !== 0) {
        return { ok: false, error: 'Casa ja ocupada.' };
      }
      room.tictactoe.board[cellIdx] = seat;
      const check = checkTicTacToeWinner(room.tictactoe.board);
      if (check.winner !== 0) {
        room.status = 'finished';
        room.winner = check.winner;
        room.tictactoe.winLine = check.line;
        if (check.winner === 3) {
          room.note = 'Empate! Deu Velha.';
        } else {
          if (room.players[check.winner - 1]) room.players[check.winner - 1]!.score++;
          room.note = `Vitoria de P${check.winner} (${room.players[check.winner - 1]?.name})!`;
        }
      } else {
        room.turn = seat === 1 ? 2 : 1;
        room.note = `MOVE:${cellIdx + 1} por P${seat} | Vez de P${room.turn}.`;
      }
      room.seq++;
      room.updatedAt = now;
      return { ok: true, room };
    }

    if (room.game === 'connect4' && room.connect4) {
      if (op !== 'drop') return { ok: false, error: 'Acao invalida para Connect Four.' };
      if (room.turn !== seat) return { ok: false, error: 'Aguarde sua vez.' };
      if (!Number.isInteger(a) || a < 0 || a >= CONNECT4_COLS) {
        return { ok: false, error: 'Coluna invalida (0-6).' };
      }
      let targetRow = -1;
      for (let r = CONNECT4_ROWS - 1; r >= 0; r--) {
        if (room.connect4.board[r * CONNECT4_COLS + a] === 0) {
          targetRow = r;
          break;
        }
      }
      if (targetRow < 0) return { ok: false, error: 'Coluna cheia.' };

      room.connect4.board[targetRow * CONNECT4_COLS + a] = seat;
      room.connect4.lastMove = { col: a, row: targetRow, seat };
      const res = checkConnect4Winner(room.connect4.board);
      if (res.winner !== 0) {
        room.status = 'finished';
        room.winner = res.winner;
        room.connect4.winCells = res.cells;
        if (res.winner === 3) {
          room.note = 'Empate no Connect Four!';
        } else {
          if (room.players[res.winner - 1]) room.players[res.winner - 1]!.score++;
          room.note = `Connect Four! Vitoria de P${res.winner}!`;
        }
      } else {
        room.turn = seat === 1 ? 2 : 1;
        room.note = `P${seat} jogou na coluna ${a + 1}. Vez de P${room.turn}.`;
      }
      room.seq++;
      room.updatedAt = now;
      return { ok: true, room };
    }

    if (room.game === 'snake' && room.snake) {
      if (op !== 'dir') return { ok: false, error: 'Acao invalida para Snake Arena.' };
      const dirMap: Record<number, SnakeDir> = { 0: 'U', 1: 'D', 2: 'L', 3: 'R' };
      const dStr = typeof params.a === 'string' && ['U', 'D', 'L', 'R'].includes(params.a)
        ? (params.a as SnakeDir)
        : dirMap[a];
      if (!dStr) return { ok: false, error: 'Direcao invalida.' };

      const cur = room.snake.dirs[seat - 1];
      const opposite =
        (cur === 'U' && dStr === 'D') ||
        (cur === 'D' && dStr === 'U') ||
        (cur === 'L' && dStr === 'R') ||
        (cur === 'R' && dStr === 'L');
      if (!opposite) {
        room.snake.nextDirs[seat - 1] = dStr;
      }
      room.updatedAt = now;
      return { ok: true, room };
    }

    return { ok: false, error: 'Operacao nao suportada.' };
  }

  stepSnakeRoom(room: MpRoom, now = this.nowFn()): boolean {
    if (room.game !== 'snake' || !room.snake || room.status !== 'playing') return false;
    if (!room.players[0] || !room.players[1]) return false;
    const st = room.snake;

    st.dirs[0] = st.nextDirs[0];
    st.dirs[1] = st.nextDirs[1];

    const moveDelta = (d: SnakeDir): SnakePoint => {
      if (d === 'U') return { x: 0, y: -1 };
      if (d === 'D') return { x: 0, y: 1 };
      if (d === 'L') return { x: -1, y: 0 };
      return { x: 1, y: 0 };
    };

    const nextHeads: [SnakePoint, SnakePoint] = [
      { x: st.snakes[0][0].x + moveDelta(st.dirs[0]).x, y: st.snakes[0][0].y + moveDelta(st.dirs[0]).y },
      { x: st.snakes[1][0].x + moveDelta(st.dirs[1]).x, y: st.snakes[1][0].y + moveDelta(st.dirs[1]).y },
    ];

    const hitsWall = (pt: SnakePoint) => pt.x < 0 || pt.x >= st.width || pt.y < 0 || pt.y >= st.height;
    const ateFood: [boolean, boolean] = [
      nextHeads[0].x === st.food.x && nextHeads[0].y === st.food.y,
      nextHeads[1].x === st.food.x && nextHeads[1].y === st.food.y,
    ];

    // Check collisions against walls & snake segments
    const body0 = ateFood[0] ? st.snakes[0] : st.snakes[0].slice(0, -1);
    const body1 = ateFood[1] ? st.snakes[1] : st.snakes[1].slice(0, -1);
    const inSegs = (pt: SnakePoint, list: SnakePoint[]) => list.some((s) => s.x === pt.x && s.y === pt.y);

    const headCollision = nextHeads[0].x === nextHeads[1].x && nextHeads[0].y === nextHeads[1].y;
    const dead0 = hitsWall(nextHeads[0]) || headCollision || inSegs(nextHeads[0], body0) || inSegs(nextHeads[0], body1);
    const dead1 = hitsWall(nextHeads[1]) || headCollision || inSegs(nextHeads[1], body1) || inSegs(nextHeads[1], body0);

    if (dead0 || dead1) {
      st.alive = [!dead0, !dead1];
      room.status = 'finished';
      if (dead0 && dead1) {
        room.winner = 3;
        room.note = 'Colisao dupla! Empate na Arena Snake.';
      } else if (dead1) {
        room.winner = 1;
        if (room.players[0]) room.players[0].score += 3;
        room.note = `P1 (${room.players[0]?.name}) venceu a Arena Snake!`;
      } else {
        room.winner = 2;
        if (room.players[1]) room.players[1].score += 3;
        room.note = `P2 (${room.players[1]?.name}) venceu a Arena Snake!`;
      }
      room.seq++;
      room.updatedAt = now;
      return true;
    }

    st.snakes[0].unshift(nextHeads[0]);
    if (!ateFood[0]) st.snakes[0].pop();
    else if (room.players[0]) room.players[0].score++;

    st.snakes[1].unshift(nextHeads[1]);
    if (!ateFood[1]) st.snakes[1].pop();
    else if (room.players[1]) room.players[1].score++;

    if (ateFood[0] || ateFood[1]) {
      for (let tries = 0; tries < 64; tries++) {
        const fx = crypto.randomInt(0, st.width);
        const fy = crypto.randomInt(0, st.height);
        if (!inSegs({ x: fx, y: fy }, st.snakes[0]) && !inSegs({ x: fx, y: fy }, st.snakes[1])) {
          st.food = { x: fx, y: fy };
          break;
        }
      }
    }

    st.tickCount++;
    st.lastTickMs = now;
    room.seq++;
    return true;
  }

  stepAllSnakeRooms(): MpRoom[] {
    const now = this.nowFn();
    const updated: MpRoom[] = [];
    for (const room of this.rooms.values()) {
      if (room.game === 'snake' && room.status === 'playing' && room.players[0] && room.players[1]) {
        if (this.stepSnakeRoom(room, now)) {
          updated.push(room);
        }
      }
    }
    return updated;
  }

  getClientView(room: MpRoom, pid?: unknown): MpClientView {
    const seat = this.authenticateSeat(room, pid);
    const players: MpClientView['players'] = [];
    if (room.players[0]) {
      players.push({
        seat: 1,
        name: room.players[0].name,
        score: room.players[0].score,
        connected: room.players[0].connected,
      });
    }
    if (room.players[1]) {
      players.push({
        seat: 2,
        name: room.players[1].name,
        score: room.players[1].score,
        connected: room.players[1].connected,
      });
    }

    const view: MpClientView = {
      code: room.code,
      game: room.game,
      status: room.status,
      seat,
      turn: room.turn,
      winner: room.winner,
      seq: room.seq,
      note: room.note,
      players,
      chat: room.chat.slice(-8),
    };

    if (room.game === 'battleship' && room.battleship) {
      const myIdx = seat === 2 ? 1 : 0;
      const enemyIdx = myIdx === 0 ? 1 : 0;
      const rawEnemy = room.battleship.boards[enemyIdx];
      // Fog of war: mask unhit ships (1 -> 0) so client never sees opponent ship coordinates!
      const enemyFog = rawEnemy.map((c) => (c === 1 ? 0 : c));
      view.battleship = {
        myBoard: seat ? [...room.battleship.boards[myIdx]] : new Array(100).fill(0),
        enemyFog,
        ready: [...room.battleship.ready] as [boolean, boolean],
        shipsLeft: [...room.battleship.shipsLeft] as [number, number],
        lastShot: room.battleship.lastShot,
      };
    } else if (room.game === 'tictactoe' && room.tictactoe) {
      view.tictactoe = {
        board: [...room.tictactoe.board],
        starter: room.tictactoe.starter,
        winLine: room.tictactoe.winLine ? [...room.tictactoe.winLine] : null,
      };
    } else if (room.game === 'connect4' && room.connect4) {
      view.connect4 = {
        board: [...room.connect4.board],
        lastMove: room.connect4.lastMove,
        winCells: room.connect4.winCells ? [...room.connect4.winCells] : null,
      };
    } else if (room.game === 'snake' && room.snake) {
      view.snake = {
        ...room.snake,
        snakes: [[...room.snake.snakes[0]], [...room.snake.snakes[1]]],
        dirs: [...room.snake.dirs] as [SnakeDir, SnakeDir],
        nextDirs: [...room.snake.nextDirs] as [SnakeDir, SnakeDir],
        alive: [...room.snake.alive] as [boolean, boolean],
      };
    }

    return view;
  }

  /**
   * Compact plain-text serializer for bare-metal Aether-x86 C client (MPGAME.AEX)
   * Zero JSON overhead; trivial KEY=VALUE parsing in freestanding C.
   */
  serializeClientViewText(room: MpRoom, pid?: unknown): string {
    const v = this.getClientView(room, pid);
    const p1 = v.players.find((p) => p.seat === 1);
    const p2 = v.players.find((p) => p.seat === 2);
    const lines = [
      `OK=1`,
      `CODE=${v.code}`,
      `GAME=${v.game}`,
      `STATUS=${v.status}`,
      `SEAT=${v.seat}`,
      `TURN=${v.turn}`,
      `WINNER=${v.winner}`,
      `SEQ=${v.seq}`,
      `P1=${p1 ? p1.name : '---'}`,
      `S1=${p1 ? p1.score : 0}`,
      `P2=${p2 ? p2.name : '---'}`,
      `S2=${p2 ? p2.score : 0}`,
      `NOTE=${v.note}`,
    ];

    if (v.battleship) {
      lines.push(`MYBOARD=${v.battleship.myBoard.join('')}`);
      lines.push(`ENEMY=${v.battleship.enemyFog.join('')}`);
      lines.push(`SHIPS=${v.battleship.shipsLeft[0]},${v.battleship.shipsLeft[1]}`);
    }
    if (v.tictactoe) {
      lines.push(`TTT=${v.tictactoe.board.join('')}`);
      lines.push(`WINLINE=${v.tictactoe.winLine ? v.tictactoe.winLine.join(',') : ''}`);
    }
    if (v.connect4) {
      lines.push(`C4=${v.connect4.board.join('')}`);
      lines.push(`WINC4=${v.connect4.winCells ? v.connect4.winCells.join(',') : ''}`);
    }
    if (v.snake) {
      const s1 = v.snake.snakes[0].map((pt) => `${pt.x},${pt.y}`).join(';');
      const s2 = v.snake.snakes[1].map((pt) => `${pt.x},${pt.y}`).join(';');
      lines.push(`FOOD=${v.snake.food.x},${v.snake.food.y}`);
      lines.push(`SNAKE1=${s1}`);
      lines.push(`SNAKE2=${s2}`);
      lines.push(`DIRS=${v.snake.dirs[0]}${v.snake.dirs[1]}`);
    }

    const recentChat = v.chat.slice(-4);
    for (let i = 0; i < recentChat.length; i++) {
      lines.push(`CHAT${i}=${recentChat[i].sender}: ${recentChat[i].text}`);
    }

    return lines.join('\n') + '\n';
  }

  serializeLobbyText(): string {
    const rooms = this.listRooms();
    const lines = [`COUNT=${rooms.length}`];
    for (let i = 0; i < Math.min(rooms.length, 10); i++) {
      const r = rooms[i];
      const p1 = r.players[0]?.name || '---';
      const p2 = r.players[1]?.name || 'livre';
      lines.push(`R${i}=${r.code}|${r.game}|${r.status}|${r.players.length}/2|${p1}|${p2}`);
    }
    return lines.join('\n') + '\n';
  }
}
