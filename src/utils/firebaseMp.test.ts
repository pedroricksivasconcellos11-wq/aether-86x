import test from 'node:test';
import assert from 'node:assert/strict';
import {
  applyCloudMove,
  checkCloudWinner,
  createInitialBoard,
  generateCloudRoomCode,
  sanitizeCloudChat,
  sanitizeCloudNickname,
  sanitizeCloudRoomCode,
  type CloudMpRoom,
} from './firebaseMp';

function makeRoom(game: 'tictactoe' | 'connect4'): CloudMpRoom {
  return {
    code: 'AB12',
    game,
    status: 'playing',
    isPublic: true,
    ownerUid: 'u1',
    seat1Uid: 'u1',
    seat1Name: 'Ana',
    seat1Score: 0,
    seat2Uid: 'u2',
    seat2Name: 'Beto',
    seat2Score: 0,
    turn: 1,
    winner: 0,
    board: createInitialBoard(game),
    note: '',
    seq: 2,
  };
}

test('room code and text sanitizers follow blueprint limits', () => {
  assert.equal(sanitizeCloudRoomCode('ab-12!99'), 'AB1299');
  assert.match(generateCloudRoomCode(), /^[A-Z0-9]{4}$/);
  assert.equal(sanitizeCloudNickname('  '), 'Jogador');
  assert.equal(sanitizeCloudChat('oi\nmundo').includes('\n'), false);
});

test('tictactoe turn enforcement and win detection', () => {
  const room = makeRoom('tictactoe');
  assert.equal(applyCloudMove(room, 0, 2).ok, false); // wrong turn
  const m1 = applyCloudMove(room, 0, 1);
  assert.equal(m1.ok, true);
  if (!m1.ok) return;
  assert.equal(m1.nextTurn, 2);

  // Occupied cell blocked
  room.board = m1.nextBoard;
  room.turn = 2;
  assert.equal(applyCloudMove(room, 0, 2).ok, false);

  // Forced win for P1
  room.board = [1, 1, 0, 2, 2, 0, 0, 0, 0];
  room.turn = 1;
  const win = applyCloudMove(room, 2, 1);
  assert.equal(win.ok, true);
  if (!win.ok) return;
  assert.equal(win.nextStatus, 'finished');
  assert.equal(win.nextWinner, 1);
  assert.equal(win.nextSeat1Score, 1);
});

test('connect4 gravity and vertical 4-in-a-row win', () => {
  const room = makeRoom('connect4');
  // Stack 3 P1 pieces in col 0 (rows 5, 4, 3)
  room.board[5 * 7 + 0] = 1;
  room.board[4 * 7 + 0] = 1;
  room.board[3 * 7 + 0] = 1;
  const move = applyCloudMove(room, 0, 1);
  assert.equal(move.ok, true);
  if (!move.ok) return;
  assert.equal(move.nextBoard[2 * 7 + 0], 1);
  assert.equal(move.nextStatus, 'finished');
  assert.equal(move.nextWinner, 1);
  assert.equal(checkCloudWinner('connect4', move.nextBoard).line?.length, 4);
});
