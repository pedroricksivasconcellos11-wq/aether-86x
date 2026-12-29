import test from 'node:test';
import assert from 'node:assert/strict';
import {
  isValidSourceFilename,
  categorizeSourceFile,
  computeBudgetStatus,
  parseBuildDiagnostics,
  formatBytes,
} from './aether';

test('isValidSourceFilename accepts allowed OS source files and blocks traversal', () => {
  assert.equal(isValidSourceFilename('main.c'), true);
  assert.equal(isValidSourceFilename('Makefile'), true);
  assert.equal(isValidSourceFilename('boot.s'), true);
  assert.equal(isValidSourceFilename('linker.ld'), true);
  assert.equal(isValidSourceFilename('mkfat32.py'), true);
  assert.equal(isValidSourceFilename('../package.json'), false);
  assert.equal(isValidSourceFilename('dir/main.c'), false);
  assert.equal(isValidSourceFilename('kernel.bin'), false);
  assert.equal(isValidSourceFilename(''), false);
});

test('categorizeSourceFile groups Aether-x86 modules accurately', () => {
  assert.equal(categorizeSourceFile('boot.s'), 'Boot & Núcleo');
  assert.equal(categorizeSourceFile('main.c'), 'Boot & Núcleo');
  assert.equal(categorizeSourceFile('gui.c'), 'Interface & Apps');
  assert.equal(categorizeSourceFile('minicraft.c'), 'Interface & Apps');
  assert.equal(categorizeSourceFile('hda.c'), 'Drivers');
  assert.equal(categorizeSourceFile('tls.c'), 'Rede & TLS');
  assert.equal(categorizeSourceFile('fat32.c'), 'Armazenamento');
  assert.equal(categorizeSourceFile('Makefile'), 'Build');
});

test('computeBudgetStatus flags kernel near limit and exact MBR as nominal', () => {
  const kernel = computeBudgetStatus({
    id: 'kernel',
    name: 'kernel.bin',
    bytes: 384596,
    maxBytes: 393216,
    sectors: 752,
    maxSectors: 768,
    location: 'LBA 1..768',
  });
  assert.equal(kernel.state, 'warning');
  assert.equal(kernel.remainingBytes, 8620);

  const mbr = computeBudgetStatus({
    id: 'boot',
    name: 'boot.bin',
    bytes: 512,
    maxBytes: 512,
    sectors: 1,
    maxSectors: 1,
    location: 'LBA 0',
  });
  assert.equal(mbr.state, 'nominal');
  assert.equal(mbr.label, 'MBR exato');
});

test('parseBuildDiagnostics counts compiler warnings and errors', () => {
  const sample = [
    'gcc -c main.c',
    'main.c:12:5: warning: unused variable',
    'ld: warning: kernel.elf has a LOAD segment with RWX permissions',
    'ERRO: kernel.bin excedeu 768 setores!',
    'foo.c:3: error: expected semicolon',
  ].join('\n');
  const diag = parseBuildDiagnostics(sample);
  assert.equal(diag.warnings, 2);
  assert.equal(diag.errors, 2);
});

test('formatBytes formats B, KB, and MB cleanly', () => {
  assert.equal(formatBytes(512), '512 B');
  assert.equal(formatBytes(8620), '8.4 KB');
  assert.equal(formatBytes(35651584), '34.00 MB');
});
