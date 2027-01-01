import assert from 'node:assert/strict';
import test from 'node:test';
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { createZipBuffer } from './zip';

test('createZipBuffer builds a valid ZIP readable by Python zipfile', () => {
  const buf = createZipBuffer([
    { name: 'hello/world.txt', data: Buffer.from('Aether-x86 OS!\n', 'utf8') },
    { name: 'bin/data.bin', data: Buffer.alloc(4096, 0x42) },
  ]);
  const tmp = path.join(os.tmpdir(), `aether-zip-test-${Date.now()}.zip`);
  fs.writeFileSync(tmp, buf);
  try {
    const out = execFileSync(
      'python3',
      [
        '-c',
        'import sys, zipfile; z=zipfile.ZipFile(sys.argv[1]); assert z.testzip() is None; print(",".join(z.namelist())); print(z.read("hello/world.txt").decode().strip()); print(len(z.read("bin/data.bin")))',
        tmp,
      ],
      { encoding: 'utf8' }
    ).trim().split('\n');
    assert.equal(out[0], 'hello/world.txt,bin/data.bin');
    assert.equal(out[1], 'Aether-x86 OS!');
    assert.equal(out[2], '4096');
  } finally {
    fs.unlinkSync(tmp);
  }
});
