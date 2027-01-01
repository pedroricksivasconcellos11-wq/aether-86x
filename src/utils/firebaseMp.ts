export type CloudMpGameId = 'tictactoe' | 'connect4';

export interface CloudMpRoom {
  code: string;
  game: CloudMpGameId;
  status: 'waiting' | 'playing' | 'finished';
  isPublic: boolean;
  ownerUid: string;
  seat1Uid: string;
  seat1Name: string;
  seat1Score: number;
  seat2Uid: string;
  seat2Name: string;
  seat2Score: number;
  turn: 0 | 1 | 2;
  winner: 0 | 1 | 2 | 3; // 3 = draw
  board: number[];
  note: string;
  seq: number;
}

export interface CloudMpChatMessage {
  id: string;
  roomCode: string;
  senderUid: string;
  senderName: string;
  seat: 1 | 2;
  text: string;
}

export const CLOUD_CONNECT4_COLS = 7;
export const CLOUD_CONNECT4_ROWS = 6;

export function createInitialBoard(game: CloudMpGameId): number[] {
  return new Array<number>(game === 'tictactoe' ? 9 : CLOUD_CONNECT4_COLS * CLOUD_CONNECT4_ROWS).fill(0);
}

export function sanitizeCloudRoomCode(raw: string): string {
  return raw
    .toUpperCase()
    .replace(/[^A-Z0-9]/g, '')
    .slice(0, 6);
}

export function generateCloudRoomCode(rng: () => number = Math.random): string {
  const chars = 'ABCDEFGHJKLMNPQRSTUVWXYZ23456789';
  let out = '';
  for (let i = 0; i < 4; i++) {
    out += chars[Math.floor(rng() * chars.length) % chars.length];
  }
  return out;
}

export function sanitizeCloudNickname(raw: string, fallback = 'Jogador'): string {
  const clean = raw
    .replace(/[^a-zA-Z0-9 _.-]/g, '')
    .trim()
    .slice(0, 20);
  return clean || fallback;
}

export function sanitizeCloudChat(raw: string): string {
  return raw
    .replace(/[\r\n\t]/g, ' ')
    .trim()
    .slice(0, 80);
}

export function checkCloudWinner(
  game: CloudMpGameId,
  board: number[]
): { winner: 0 | 1 | 2 | 3; line: number[] | null } {
  if (game === 'tictactoe') {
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
      const v = board[line[0]];
      if (v !== 0 && v === board[line[1]] && v === board[line[2]]) {
        return { winner: v as 1 | 2, line };
      }
    }
    if (board.every((c) => c !== 0)) {
      return { winner: 3, line: null };
    }
    return { winner: 0, line: null };
  }

  // connect4 (6x7)
  const dirs = [
    [0, 1],
    [1, 0],
    [1, 1],
    [1, -1],
  ];
  for (let r = 0; r < CLOUD_CONNECT4_ROWS; r++) {
    for (let c = 0; c < CLOUD_CONNECT4_COLS; c++) {
      const p = board[r * CLOUD_CONNECT4_COLS + c];
      if (!p) continue;
      for (const [dr, dc] of dirs) {
        const cells = [r * CLOUD_CONNECT4_COLS + c];
        for (let step = 1; step < 4; step++) {
          const nr = r + dr * step;
          const nc = c + dc * step;
          if (nr < 0 || nr >= CLOUD_CONNECT4_ROWS || nc < 0 || nc >= CLOUD_CONNECT4_COLS) break;
          if (board[nr * CLOUD_CONNECT4_COLS + nc] !== p) break;
          cells.push(nr * CLOUD_CONNECT4_COLS + nc);
        }
        if (cells.length === 4) {
          return { winner: p as 1 | 2, line: cells };
        }
      }
    }
  }
  if (board.every((c) => c !== 0)) {
    return { winner: 3, line: null };
  }
  return { winner: 0, line: null };
}

export function applyCloudMove(
  room: CloudMpRoom,
  indexOrCol: number,
  seat: 1 | 2
):
  | {
      ok: true;
      nextBoard: number[];
      nextStatus: 'playing' | 'finished';
      nextTurn: 1 | 2;
      nextWinner: 0 | 1 | 2 | 3;
      nextSeat1Score: number;
      nextSeat2Score: number;
      note: string;
    }
  | { ok: false; error: string } {
  if (room.status !== 'playing') {
    return { ok: false, error: 'A partida não está em andamento.' };
  }
  if (room.turn !== seat) {
    return { ok: false, error: 'Aguarde a sua vez.' };
  }

  const nextBoard = [...room.board];
  if (room.game === 'tictactoe') {
    if (!Number.isInteger(indexOrCol) || indexOrCol < 0 || indexOrCol > 8) {
      return { ok: false, error: 'Casa inválida.' };
    }
    if (nextBoard[indexOrCol] !== 0) {
      return { ok: false, error: 'Casa já ocupada.' };
    }
    nextBoard[indexOrCol] = seat;
  } else {
    if (!Number.isInteger(indexOrCol) || indexOrCol < 0 || indexOrCol >= CLOUD_CONNECT4_COLS) {
      return { ok: false, error: 'Coluna inválida.' };
    }
    let row = -1;
    for (let r = CLOUD_CONNECT4_ROWS - 1; r >= 0; r--) {
      if (nextBoard[r * CLOUD_CONNECT4_COLS + indexOrCol] === 0) {
        row = r;
        break;
      }
    }
    if (row < 0) {
      return { ok: false, error: 'Coluna cheia.' };
    }
    nextBoard[row * CLOUD_CONNECT4_COLS + indexOrCol] = seat;
  }

  const check = checkCloudWinner(room.game, nextBoard);
  if (check.winner !== 0) {
    const nextSeat1Score = check.winner === 1 ? room.seat1Score + 1 : room.seat1Score;
    const nextSeat2Score = check.winner === 2 ? room.seat2Score + 1 : room.seat2Score;
    const winnerName =
      check.winner === 1 ? room.seat1Name : check.winner === 2 ? room.seat2Name : '';
    const note =
      check.winner === 3
        ? 'Empate! Clique em Revanche para jogar outra.'
        : `Vitória de P${check.winner} (${winnerName})!`;
    return {
      ok: true,
      nextBoard,
      nextStatus: 'finished',
      nextTurn: seat,
      nextWinner: check.winner,
      nextSeat1Score,
      nextSeat2Score,
      note: note.slice(0, 120),
    };
  }

  const nextTurn: 1 | 2 = seat === 1 ? 2 : 1;
  const note =
    room.game === 'tictactoe'
      ? `P${seat} marcou casa ${indexOrCol + 1}. Vez de P${nextTurn}.`
      : `P${seat} soltou ficha na coluna ${indexOrCol + 1}. Vez de P${nextTurn}.`;
  return {
    ok: true,
    nextBoard,
    nextStatus: 'playing',
    nextTurn,
    nextWinner: 0,
    nextSeat1Score: room.seat1Score,
    nextSeat2Score: room.seat2Score,
    note: note.slice(0, 120),
  };
}
