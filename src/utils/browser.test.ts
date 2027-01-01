import test from 'node:test';
import assert from 'node:assert/strict';
import {
  classifyBrowserInput,
  extractReaderPage,
  isFramingBlocked,
  isPrivateOrLocalHostname,
  isSafePublicHttpUrl,
  parseDuckDuckGoHtml,
} from './browser';

test('classifyBrowserInput routes YouTube, URLs, LAN IPs, and searches properly', () => {
  const yt = classifyBrowserInput('https://youtu.be/dQw4w9WgXcQ');
  assert.equal(yt.kind, 'youtube-video');
  assert.equal(yt.value, 'dQw4w9WgXcQ');

  const lan = classifyBrowserInput('192.168.1.50:8080/files');
  assert.equal(lan.kind, 'url');
  assert.equal(lan.value, 'http://192.168.1.50:8080/files');

  const dom = classifyBrowserInput('wikipedia.org/wiki/Linux');
  assert.equal(dom.kind, 'url');
  assert.equal(dom.value, 'https://wikipedia.org/wiki/Linux');

  const qWeb = classifyBrowserInput('drivers compaq c700', 'web');
  assert.equal(qWeb.kind, 'web-search');

  const qYt = classifyBrowserInput('lofi beats', 'youtube');
  assert.equal(qYt.kind, 'youtube-search');
});

test('SSRF guards block loopback, private RFC1918, metadata, and non-HTTP schemes', () => {
  assert.equal(isPrivateOrLocalHostname('localhost'), true);
  assert.equal(isPrivateOrLocalHostname('127.0.0.1'), true);
  assert.equal(isPrivateOrLocalHostname('169.254.169.254'), true);
  assert.equal(isPrivateOrLocalHostname('192.168.0.10'), true);
  assert.equal(isPrivateOrLocalHostname('10.0.0.1'), true);
  assert.equal(isPrivateOrLocalHostname('172.16.5.4'), true);
  assert.equal(isPrivateOrLocalHostname('example.com'), false);

  assert.equal(isSafePublicHttpUrl('https://pt.wikipedia.org/wiki/Linux'), true);
  assert.equal(isSafePublicHttpUrl('http://127.0.0.1:3000/api/info'), false);
  assert.equal(isSafePublicHttpUrl('javascript:alert(1)'), false);
  assert.equal(isSafePublicHttpUrl('file:///etc/passwd'), false);
});

test('extractReaderPage strips scripts, decodes entities, and resolves relative links', () => {
  const html = `
    <html>
      <head>
        <title>Compaq &amp; Linux</title>
        <meta name="description" content="Guia de drivers &amp; dicas">
      </head>
      <body>
        <script>evil();</script>
        <h1>Presario C700</h1>
        <p>Kernel 64-bit &amp; navegador.</p>
        <a href="/wiki/UEFI">UEFI Spec</a>
        <a href="javascript:void(0)">Ignore</a>
        <img src="/assets/logo_banner.png" />
      </body>
    </html>`;
  const page = extractReaderPage(html, 'https://example.org/docs/c700', { xFrameBlocked: true });
  assert.equal(page.title, 'Compaq & Linux');
  assert.equal(page.description, 'Guia de drivers & dicas');
  assert.equal(page.xFrameBlocked, true);
  assert.equal(page.blocks.length, 2);
  assert.equal(page.blocks[0].kind, 'h1');
  assert.equal(page.blocks[1].text, 'Kernel 64-bit & navegador.');
  assert.equal(page.links.length, 1);
  assert.equal(page.links[0].href, 'https://example.org/wiki/UEFI');
  assert.equal(page.images[0], 'https://example.org/assets/logo_banner.png');
});

test('isFramingBlocked and parseDuckDuckGoHtml handle headers and search markup', () => {
  assert.equal(isFramingBlocked('SAMEORIGIN', null), true);
  assert.equal(isFramingBlocked(null, "frame-ancestors 'self'"), true);
  assert.equal(isFramingBlocked(null, 'frame-ancestors *'), false);

  const ddg = `<a class="result__a" href="//duckduckgo.com/l/?uddg=https%3A%2F%2Fexample.com%2Fpage">Example &amp; Docs</a>
               <a class="result__snippet">Snippet <b>clean</b> text</a>`;
  const res = parseDuckDuckGoHtml(ddg);
  assert.equal(res.length, 1);
  assert.equal(res[0].url, 'https://example.com/page');
  assert.equal(res[0].title, 'Example & Docs');
  assert.equal(res[0].snippet, 'Snippet clean text');
  assert.equal(res[0].domain, 'example.com');
});
