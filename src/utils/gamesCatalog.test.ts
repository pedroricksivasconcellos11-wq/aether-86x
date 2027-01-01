import test from 'node:test';
import assert from 'node:assert/strict';
import {
  DEFAULT_SEED_GAMES,
  GAME_PACKAGES,
  filterGames,
  findGameByFileName,
  formatFileSize,
  isValidCrc32,
  isValidOtaUrl,
  isValidVersion,
  toReleaseId,
} from './gamesCatalog';

test('seed games respect Firestore quota limit (<= 10 docs)', () => {
  assert.ok(DEFAULT_SEED_GAMES.length > 0);
  assert.ok(DEFAULT_SEED_GAMES.length <= 10);
});

test('every game package has safe filename and matching downloadUrl', () => {
  const ids = new Set<string>();
  for (const pkg of GAME_PACKAGES) {
    assert.ok(!ids.has(pkg.id), `duplicate id ${pkg.id}`);
    ids.add(pkg.id);
    assert.match(pkg.fileName, /^[A-Za-z0-9_.\-]+$/);
    assert.equal(pkg.downloadUrl, `/api/games/download/${pkg.fileName}`);
    assert.equal(findGameByFileName(pkg.fileName)?.id, pkg.id);
  }
  assert.equal(findGameByFileName('../etc/passwd'), undefined);
});

test('filterGames filters by category and case-insensitive text', () => {
  const doom = filterGames(GAME_PACKAGES, 'doom', 'acao');
  assert.equal(doom.length, 2);
  const allArcade = filterGames(GAME_PACKAGES, '', 'arcade');
  assert.ok(allArcade.length >= 3);
  assert.equal(filterGames(GAME_PACKAGES, 'nao-existe-xyz', 'todos').length, 0);
});

test('OTA validators enforce format constraints', () => {
  assert.equal(isValidVersion('3.14.0'), true);
  assert.equal(isValidVersion('3.14'), true);
  assert.equal(isValidVersion('v3.14-bad'), false);
  assert.equal(isValidCrc32('deadBEEF'), true);
  assert.equal(isValidCrc32('1234'), false);
  assert.equal(isValidOtaUrl('/ota/kernel.bin'), true);
  assert.equal(isValidOtaUrl('https://example.com/kernel.bin'), true);
  assert.equal(isValidOtaUrl('http://insecure.example/k.bin'), false);
  assert.equal(toReleaseId('3.14.0', 420), 'v3-14-0-b420');
  assert.equal(formatFileSize(1536), '1.5 KB');
});
