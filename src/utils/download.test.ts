import assert from 'node:assert/strict';
import test from 'node:test';
import { ensureDownloadParam, isEmbeddedIframe, toAbsoluteUrl } from './download';

test('ensureDownloadParam appends download=1 without duplicating existing param', () => {
  assert.equal(ensureDownloadParam('/ota/kernel.bin'), '/ota/kernel.bin?download=1');
  assert.equal(ensureDownloadParam('/ota/kernel.bin?v=2'), '/ota/kernel.bin?v=2&download=1');
  assert.equal(ensureDownloadParam('/ota/kernel.bin?download=1'), '/ota/kernel.bin?download=1');
  assert.equal(
    ensureDownloadParam('/api/image?variant=built&download=1&gz=1'),
    '/api/image?variant=built&download=1&gz=1'
  );
  assert.equal(ensureDownloadParam(''), '');
});

test('toAbsoluteUrl preserves full URLs and handles non-browser env cleanly', () => {
  assert.equal(toAbsoluteUrl('https://example.com/file.bin'), 'https://example.com/file.bin');
  assert.equal(toAbsoluteUrl('http://localhost:3000/ota/apkg.bin'), 'http://localhost:3000/ota/apkg.bin');
  assert.equal(toAbsoluteUrl('/ota/manifest.txt'), '/ota/manifest.txt');
  assert.equal(toAbsoluteUrl(''), '');
});

test('isEmbeddedIframe safely returns false outside browser', () => {
  assert.equal(isEmbeddedIframe(), false);
});
