import test from 'node:test';
import assert from 'node:assert/strict';
import { MultiplayerEngine } from './multiplayerEngine.ts';

test('MultiplayerEngine creates room, assigns P1/P2 tokens, and rejects 3rd player', () => {
  const engine = new MultiplayerEngine(() => 1000);
  const j1 = engine.joinOrCreateRoom({ game: 'tictactoe', roomCode: 'TEST', name: 'Alice' });
  assert.equal(j1.ok, true);
  if (!j1.ok) return;
  assert.equal(j1.seat, 1);
  assert.equal(j1.room.status, 'waiting');

  const j2 = engine.joinOrCreateRoom({ game: 'tictactoe', roomCode: 'TEST', name: 'Bob' });
  assert.equal(j2.ok, true);
  if (!j2.ok) return;
  assert.equal(j2.seat, 2);
  assert.equal(j2.room.status, 'playing');

  const j3 = engine.joinOrCreateRoom({ game: 'tictactoe', roomCode: 'TEST', name: 'Eve' });
  assert.equal(j3.ok, false);
});

test('Battleship masks unhit opponent ships via fog-of-war and detects victory', () => {
  const engine = new MultiplayerEngine(() => 2000);
  const j1 = engine.joinOrCreateRoom({ game: 'battleship', roomCode: 'NAV1', name: 'CaptA' });
  const j2 = engine.joinOrCreateRoom({ game: 'battleship', roomCode: 'NAV1', name: 'CaptB' });
  assert.ok(j1.ok && j2.ok);
  if (!j1.ok || !j2.ok) return;

  // Verify enemyFog never leaks cell == 1
  const v1 = engine.getClientView(j1.room, j1.pid);
  assert.ok(v1.battleship);
  assert.equal(v1.battleship.enemyFog.includes(1), false);

  // Sink all 17 ship cells of P2 from P1's turns
  const p2Board = j2.room.battleship!.boards[1];
  let idx = 0;
  while (j1.room.status === 'playing' && idx < 100) {
    const x = idx % 10;
    const y = Math.floor(idx / 10);
    if (p2Board[idx] === 1) {
      const res = engine.performAction({ code: 'NAV1', pid: j1.pid, op: 'shoot', a: x, b: y });
      assert.equal(res.ok, true);
    }
    idx++;
  }
  assert.equal(j1.room.status, 'finished');
  assert.equal(j1.room.winner, 1);
});

test('Tic-Tac-Toe enforces turn order, rejects invalid tokens, and detects 3-in-a-row', () => {
  const engine = new MultiplayerEngine(() => 3000);
  const j1 = engine.joinOrCreateRoom({ game: 'tictactoe', roomCode: 'TTT1', name: 'P1' });
  const j2 = engine.joinOrCreateRoom({ game: 'tictactoe', roomCode: 'TTT1', name: 'P2' });
  assert.ok(j1.ok && j2.ok);
  if (!j1.ok || !j2.ok) return;

  // Unauthorized token rejected
  const badTok = engine.performAction({ code: 'TTT1', pid: 'bad', op: 'move', a: 0 });
  assert.equal(badTok.ok, false);

  const first = j1.room.turn === 1 ? j1 : j2;
  const second = first.seat === 1 ? j2 : j1;

  // Out-of-turn player rejected
  const wrongTurn = engine.performAction({ code: 'TTT1', pid: second.pid, op: 'move', a: 0 });
  assert.equal(wrongTurn.ok, false);

  // Play row 0 (0,1,2) for starter
  assert.equal(engine.performAction({ code: 'TTT1', pid: first.pid, op: 'move', a: 0 }).ok, true);
  assert.equal(engine.performAction({ code: 'TTT1', pid: second.pid, op: 'move', a: 3 }).ok, true);
  assert.equal(engine.performAction({ code: 'TTT1', pid: first.pid, op: 'move', a: 1 }).ok, true);
  assert.equal(engine.performAction({ code: 'TTT1', pid: second.pid, op: 'move', a: 4 }).ok, true);
  assert.equal(engine.performAction({ code: 'TTT1', pid: first.pid, op: 'move', a: 2 }).ok, true);

  assert.equal(j1.room.status, 'finished');
  assert.equal(j1.room.winner, first.seat);
});

test('Connect Four drops discs to lowest row and wins vertically', () => {
  const engine = new MultiplayerEngine(() => 4000);
  const j1 = engine.joinOrCreateRoom({ game: 'connect4', roomCode: 'C4A1', name: 'R' });
  const j2 = engine.joinOrCreateRoom({ game: 'connect4', roomCode: 'C4A1', name: 'Y' });
  assert.ok(j1.ok && j2.ok);
  if (!j1.ok || !j2.ok) return;

  for (let turn = 0; turn < 3; turn++) {
    assert.equal(engine.performAction({ code: 'C4A1', pid: j1.pid, op: 'drop', a: 0 }).ok, true);
    assert.equal(engine.performAction({ code: 'C4A1', pid: j2.pid, op: 'drop', a: 1 }).ok, true);
  }
  assert.equal(engine.performAction({ code: 'C4A1', pid: j1.pid, op: 'drop', a: 0 }).ok, true);
  assert.equal(j1.room.status, 'finished');
  assert.equal(j1.room.winner, 1);
});

test('Snake Arena blocks 180-deg reversal, moves snakes, and serializes compact text', () => {
  const engine = new MultiplayerEngine(() => 5000);
  const j1 = engine.joinOrCreateRoom({ game: 'snake', roomCode: 'SNK1', name: 'Cobrinha' });
  const j2 = engine.joinOrCreateRoom({ game: 'snake', roomCode: 'SNK1', name: 'Viper' });
  assert.ok(j1.ok && j2.ok);
  if (!j1.ok || !j2.ok) return;

  // Try reversing P1 from R -> L (should be ignored)
  engine.performAction({ code: 'SNK1', pid: j1.pid, op: 'dir', a: 'L' });
  assert.equal(j1.room.snake!.nextDirs[0], 'R');

  // Valid turn P1 -> U
  engine.performAction({ code: 'SNK1', pid: j1.pid, op: 'dir', a: 'U' });
  assert.equal(j1.room.snake!.nextDirs[0], 'U');

  const oldY = j1.room.snake!.snakes[0][0].y;
  assert.equal(engine.stepSnakeRoom(j1.room, 5200), true);
  assert.equal(j1.room.snake!.snakes[0][0].y, oldY - 1);

  const txt = engine.serializeClientViewText(j1.room, j1.pid);
  assert.ok(txt.includes('CODE=SNK1'));
  assert.ok(txt.includes('SNAKE1='));
});
