import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';

/**
 * Static & payload-level security rule assertions aligned with security_spec.md.
 * (No emulator required in container; complements @firebase/eslint-plugin-security-rules.)
 */
const RULES_PATH = fs.existsSync('firestore.rules') ? 'firestore.rules' : 'DRAFT_firestore.rules';
const rulesText = fs.readFileSync(RULES_PATH, 'utf8');

test('Global safety net default-deny rule exists', () => {
  assert.match(rulesText, /match \/\{document=\*\*\}\s*\{\s*allow read, write: if false;\s*\}/);
});

test('Dirty Dozen #1: Admin email check mandates email_verified == true', () => {
  assert.match(rulesText, /function isVerifiedUser\(\)[\s\S]*email_verified == true/);
  assert.match(rulesText, /function isAdmin\(\)[\s\S]*isVerifiedUser\(\)/);
});

test('Dirty Dozen #2: Client writes to /admins/{uid} are completely denied', () => {
  assert.match(rulesText, /match \/admins\/\{uid\}[\s\S]*allow list, create, update, delete: if false;/);
});

test('Dirty Dozen #3: Strict hasAll + hasOnly validation blueprints on every entity', () => {
  for (const fn of [
    'isValidOtaRelease',
    'isValidGameCatalogItem',
    'isValidMpRoom',
    'isValidChatMessage',
    'isValidLibraryItem',
  ]) {
    assert.match(rulesText, new RegExp(`function ${fn}\\(data\\)[\\s\\S]*?hasAll\\([\\s\\S]*?hasOnly\\(`));
  }
});

test('Dirty Dozen #4 & #5: Catalog updates allow non-admin only +1 downloadsCount', () => {
  assert.match(rulesText, /incoming\(\)\.downloadsCount == existing\(\)\.downloadsCount \+ 1/);
  assert.match(rulesText, /affectedKeys\(\)\.hasOnly\(\['downloadsCount', 'updatedAt'\]\)/);
});

test('Dirty Dozen #6: Path variables validated via isValidId or isValidRoomCode', () => {
  assert.match(rulesText, /function isValidRoomCode\(code\)[\s\S]*\^\[A-Z0-9\]\{4,6\}\$/);
  assert.match(rulesText, /match \/ota_releases\/\{releaseId\}[\s\S]*isValidId\(releaseId\)/);
  assert.match(rulesText, /match \/mp_rooms\/\{roomCode\}[\s\S]*isValidRoomCode\(roomCode\)/);
});

test('Dirty Dozen #7: Server timestamps enforced with request.time', () => {
  assert.match(rulesText, /incoming\(\)\.createdAt == request\.time/);
  assert.match(rulesText, /incoming\(\)\.updatedAt == request\.time/);
  assert.match(rulesText, /incoming\(\)\.downloadedAt == request\.time/);
});

test('Dirty Dozen #8-#10: Multiplayer turn lock, terminal lock, and bounded board size', () => {
  assert.match(rulesText, /game == 'tictactoe' && board\.size\(\) == 9/);
  assert.match(rulesText, /game == 'connect4' && board\.size\(\) == 42/);
  assert.match(rulesText, /existing\(\)\.status == 'playing'/);
  assert.match(rulesText, /existing\(\)\.turn == 1 && request\.auth\.uid == existing\(\)\.seat1Uid/);
  assert.match(rulesText, /existing\(\)\.turn == 2 && request\.auth\.uid == existing\(\)\.seat2Uid/);
  assert.match(rulesText, /existing\(\)\.status == 'finished'/);
});

test('Dirty Dozen #11: Chat subcollection enforces Master Gate via parent room lookup', () => {
  assert.match(rulesText, /function isRoomParticipant\(\)[\s\S]*exists\(\/databases\/\$\(database\)\/documents\/mp_rooms\/\$\(roomCode\)\)/);
  assert.match(rulesText, /match \/messages\/\{msgId\}[\s\S]*allow update: if false;/);
});

test('Dirty Dozen #12: Private library strictly isolated to isOwner(userId)', () => {
  assert.match(rulesText, /match \/users\/\{userId\}\/library\/\{gameId\}[\s\S]*allow list: if isValidId\(userId\) && \(isOwner\(userId\) \|\| isAdmin\(\)\)/);
});
