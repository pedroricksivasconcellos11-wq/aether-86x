import { describe, it } from 'node:test';
import assert from 'node:assert/strict';
import {
  getPointerLockUiState,
  isPointerLockedToElement,
  requestHostPointerLock,
} from './pointerLock.ts';

describe('pointerLock helpers', () => {
  it('detects pointer lock on host or child canvas element', () => {
    const canvas = { id: 'v86-canvas' };
    const host = {
      contains: (node: unknown) => node === canvas,
    };
    assert.equal(isPointerLockedToElement(null, host), false);
    assert.equal(isPointerLockedToElement(host, host), true);
    assert.equal(isPointerLockedToElement(canvas, host), true);
    assert.equal(isPointerLockedToElement({ id: 'other' }, host), false);
  });

  it('prefers v86 emuLockFn and falls back gracefully on rejection', async () => {
    let fallbackCalled = false;
    const host = {
      querySelector: () => ({
        requestPointerLock: () => {
          fallbackCalled = true;
        },
      }),
    };

    const res1 = await requestHostPointerLock(host, () => undefined);
    assert.equal(res1.ok, true);
    assert.equal(fallbackCalled, false);

    const res2 = await requestHostPointerLock(host, () => {
      throw new Error('emu fail');
    });
    assert.equal(res2.ok, true);
    assert.equal(fallbackCalled, true);

    const res3 = await requestHostPointerLock(null, null);
    assert.equal(res3.ok, false);
  });

  it('formats active and idle UI states accurately', () => {
    const idle = getPointerLockUiState(false, 'running');
    assert.equal(idle.active, false);
    assert.equal(idle.buttonLabel, 'Travar Mouse');

    const active = getPointerLockUiState(true, 'running');
    assert.equal(active.active, true);
    assert.equal(active.buttonLabel, 'Mouse Travado');
    assert.match(active.captionHint, /Mouse travado/i);

    const paused = getPointerLockUiState(true, 'paused');
    assert.equal(paused.active, false);
  });
});
