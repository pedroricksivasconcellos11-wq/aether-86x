import test from 'node:test';
import assert from 'node:assert/strict';
import {
  buildYouTubeEmbedUrl,
  extractYouTubeVideoId,
  parseAevHeader,
  parseYouTubeSearchHtml,
  sanitizeAevBasename,
} from './youtube';

test('extractYouTubeVideoId parses standard, short, embed, shorts, and bare IDs', () => {
  assert.equal(extractYouTubeVideoId('https://www.youtube.com/watch?v=dQw4w9WgXcQ'), 'dQw4w9WgXcQ');
  assert.equal(extractYouTubeVideoId('https://youtu.be/4xDzrJKXOOY?t=12'), '4xDzrJKXOOY');
  assert.equal(extractYouTubeVideoId('youtube.com/shorts/6aouLxiL4Cw'), '6aouLxiL4Cw');
  assert.equal(extractYouTubeVideoId('https://www.youtube-nocookie.com/embed/E8CaKFh52CU'), 'E8CaKFh52CU');
  assert.equal(extractYouTubeVideoId('QqjVD-qPZ3M'), 'QqjVD-qPZ3M');
  assert.equal(extractYouTubeVideoId('synthwave lofi beats'), null);
  assert.equal(extractYouTubeVideoId('https://example.com/watch?v=dQw4w9WgXcQ'), null);
});

test('buildYouTubeEmbedUrl produces nocookie embed URL and rejects invalid IDs', () => {
  assert.equal(
    buildYouTubeEmbedUrl('4xDzrJKXOOY', true),
    'https://www.youtube-nocookie.com/embed/4xDzrJKXOOY?rel=0&modestbranding=1&autoplay=1'
  );
  assert.equal(buildYouTubeEmbedUrl('bad-id'), '');
});

test('sanitizeAevBasename creates FAT32 8.3 safe uppercase names', () => {
  assert.equal(sanitizeAevBasename('Meu Vídeo Legal!.mp4'), 'MEUVIDEO');
  assert.equal(sanitizeAevBasename('demo.webm'), 'DEMO');
  assert.equal(sanitizeAevBasename('---.mp4'), 'VIDEO');
});

test('parseAevHeader reads magic, geometry, fps, frameCount, and duration', () => {
  const buf = new Uint8Array(16);
  buf.set([65, 69, 86, 49]); // "AEV1"
  const dv = new DataView(buf.buffer);
  dv.setUint16(4, 80, true);
  dv.setUint16(6, 45, true);
  dv.setUint16(8, 10, true);
  dv.setUint16(10, 60, true);

  const info = parseAevHeader(buf);
  assert.deepEqual(info, {
    valid: true,
    width: 80,
    height: 45,
    fps: 10,
    frameCount: 60,
    durationSec: 6,
  });
  assert.equal(parseAevHeader(new Uint8Array(8)).valid, false);
});

test('parseYouTubeSearchHtml parses ytInitialData renderers and deduplicates IDs', () => {
  const fakeJson = JSON.stringify({
    contents: {
      sectionListRenderer: {
        contents: [
          {
            videoRenderer: {
              videoId: '4xDzrJKXOOY',
              title: { runs: [{ text: 'Synthwave Radio' }] },
              ownerText: { runs: [{ text: 'Lofi Girl' }] },
              lengthText: { simpleText: 'LIVE' },
              shortViewCountText: { simpleText: '12K watching' },
            },
          },
          {
            videoRenderer: {
              videoId: '4xDzrJKXOOY',
              title: { runs: [{ text: 'Duplicate Entry' }] },
            },
          },
          {
            videoRenderer: {
              videoId: '6aouLxiL4Cw',
              title: { simpleText: 'Retro x86 OS Demo' },
              ownerText: { simpleText: 'Aether Channel' },
              lengthText: { simpleText: '4:20' },
            },
          },
        ],
      },
    },
  });
  const html = `<script>var ytInitialData = ${fakeJson};</script>`;
  const results = parseYouTubeSearchHtml(html, 10);
  assert.equal(results.length, 2);
  assert.equal(results[0].title, 'Synthwave Radio');
  assert.equal(results[0].channel, 'Lofi Girl');
  assert.equal(results[0].duration, 'LIVE');
  assert.equal(results[1].id, '6aouLxiL4Cw');
  assert.equal(results[1].duration, '4:20');
});
