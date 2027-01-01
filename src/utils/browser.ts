export type BrowserInputKind = 'youtube-video' | 'youtube-search' | 'url' | 'web-search';

export interface ClassifiedBrowserInput {
  kind: BrowserInputKind;
  value: string;
  displayUrl: string;
}

export interface BrowserLinkItem {
  label: string;
  href: string;
}

export interface BrowserBlock {
  kind: 'h1' | 'h2' | 'h3' | 'p' | 'li' | 'quote';
  text: string;
}

export interface ReaderPageData {
  url: string;
  finalUrl: string;
  status: number;
  title: string;
  description: string;
  contentType: string;
  xFrameBlocked: boolean;
  blocks: BrowserBlock[];
  links: BrowserLinkItem[];
  images: string[];
}

export interface WebSearchResult {
  title: string;
  url: string;
  snippet: string;
  domain: string;
}

export interface BrowserBookmark {
  id: string;
  title: string;
  url: string;
}

export const DEFAULT_BOOKMARKS: BrowserBookmark[] = [
  { id: 'yt', title: 'YouTube', url: 'https://www.youtube.com' },
  { id: 'wiki', title: 'Wikipedia', url: 'https://pt.wikipedia.org/wiki/Sistema_operacional' },
  { id: 'gh', title: 'GitHub', url: 'https://github.com/torvalds/linux' },
  {
    id: 'ds',
    title: 'DriverScape C700',
    url: 'https://www.driverscape.com/manufacturers/hp/laptops-desktops/compaq-presario-c700',
  },
  { id: 'ddg', title: 'DuckDuckGo Lite', url: 'https://lite.duckduckgo.com/lite/' },
];

export function isPrivateOrLocalHostname(hostname: string): boolean {
  const h = hostname.trim().toLowerCase().replace(/^\[|\]$/g, '');
  if (!h) return true;
  if (h === 'localhost' || h.endsWith('.localhost') || h.endsWith('.local')) return true;
  if (h === '::1' || h.startsWith('fe80:') || h.startsWith('fc') || h.startsWith('fd')) return true;

  // Check IPv4 literals
  const m = h.match(/^(\d{1,3})\.(\d{1,3})\.(\d{1,3})\.(\d{1,3})$/);
  if (m) {
    const a = Number(m[1]);
    const b = Number(m[2]);
    if (a > 255 || b > 255 || Number(m[3]) > 255 || Number(m[4]) > 255) return true;
    if (a === 0 || a === 10 || a === 127) return true;
    if (a === 169 && b === 254) return true;
    if (a === 172 && b >= 16 && b <= 31) return true;
    if (a === 192 && b === 168) return true;
    if (a === 100 && b >= 64 && b <= 127) return true;
    if (a >= 224) return true;
  }
  return false;
}

export function isSafePublicHttpUrl(rawUrl: string): boolean {
  try {
    const u = new URL(rawUrl.trim());
    if (u.protocol !== 'http:' && u.protocol !== 'https:') return false;
    if (!u.hostname || isPrivateOrLocalHostname(u.hostname)) return false;
    return true;
  } catch {
    return false;
  }
}

export function extractYouTubeVideoIdSafe(raw: string): string | null {
  const s = raw.trim();
  if (/^[a-zA-Z0-9_-]{11}$/.test(s)) return s;
  try {
    const u = new URL(s.startsWith('http') ? s : `https://${s}`);
    const host = u.hostname.replace(/^www\./, '').toLowerCase();
    if (host === 'youtu.be') {
      const id = u.pathname.replace(/^\/+/, '').split('/')[0];
      return /^[a-zA-Z0-9_-]{11}$/.test(id) ? id : null;
    }
    if (host === 'youtube.com' || host === 'm.youtube.com' || host === 'youtube-nocookie.com') {
      const v = u.searchParams.get('v');
      if (v && /^[a-zA-Z0-9_-]{11}$/.test(v)) return v;
      const m = u.pathname.match(/^\/(?:embed|shorts|live|v)\/([a-zA-Z0-9_-]{11})/);
      if (m) return m[1];
    }
  } catch {
    // not a URL
  }
  return null;
}

export function classifyBrowserInput(
  raw: string,
  defaultSearchEngine: 'web' | 'youtube' = 'web'
): ClassifiedBrowserInput {
  const trimmed = raw.trim();
  if (!trimmed) {
    return { kind: 'web-search', value: '', displayUrl: 'about:newtab' };
  }

  const ytId = extractYouTubeVideoIdSafe(trimmed);
  if (ytId && /youtu/i.test(trimmed)) {
    return {
      kind: 'youtube-video',
      value: ytId,
      displayUrl: `https://www.youtube.com/watch?v=${ytId}`,
    };
  }

  if (/^https?:\/\/(?:www\.|m\.)?youtube\.com\/results\?search_query=/i.test(trimmed)) {
    try {
      const u = new URL(trimmed);
      const q = (u.searchParams.get('search_query') || '').trim();
      return {
        kind: 'youtube-search',
        value: q,
        displayUrl: `https://www.youtube.com/results?search_query=${encodeURIComponent(q)}`,
      };
    } catch {
      // fall through
    }
  }

  if (/^(?:https?:\/\/)?(?:www\.|m\.)?youtube\.com\/?$/i.test(trimmed)) {
    return {
      kind: 'youtube-search',
      value: 'synthwave radio',
      displayUrl: 'https://www.youtube.com',
    };
  }

  if (/^https?:\/\//i.test(trimmed)) {
    return { kind: 'url', value: trimmed, displayUrl: trimmed };
  }

  // Raw IPv4 (with optional port) stays http:// so LAN servers work without bogus https://
  if (/^\d{1,3}(?:\.\d{1,3}){3}(?::\d{1,5})?(?:\/.*)?$/.test(trimmed) || /^localhost(?::\d{1,5})?(?:\/.*)?$/i.test(trimmed)) {
    const full = `http://${trimmed}`;
    return { kind: 'url', value: full, displayUrl: full };
  }

  // Bare domain like wikipedia.org, github.com/foo, driverscape.com
  if (!/\s/.test(trimmed) && /^[a-zA-Z0-9-]+(?:\.[a-zA-Z0-9-]+)+(?:\/.*)?$/.test(trimmed)) {
    const full = `https://${trimmed}`;
    return { kind: 'url', value: full, displayUrl: full };
  }

  if (defaultSearchEngine === 'youtube') {
    return {
      kind: 'youtube-search',
      value: trimmed,
      displayUrl: `https://www.youtube.com/results?search_query=${encodeURIComponent(trimmed)}`,
    };
  }

  return {
    kind: 'web-search',
    value: trimmed,
    displayUrl: `search://${encodeURIComponent(trimmed)}`,
  };
}

export function decodeHtmlEntities(input: string): string {
  return input
    .replace(/&nbsp;/gi, ' ')
    .replace(/&amp;/gi, '&')
    .replace(/&lt;/gi, '<')
    .replace(/&gt;/gi, '>')
    .replace(/&quot;/gi, '"')
    .replace(/&#39;|&apos;/gi, "'")
    .replace(/&#x([0-9a-fA-F]+);/g, (_m, hex) => {
      const code = parseInt(hex, 16);
      return Number.isFinite(code) && code > 0 && code < 0x10ffff ? String.fromCodePoint(code) : '';
    })
    .replace(/&#(\d+);/g, (_m, dec) => {
      const code = Number(dec);
      return Number.isFinite(code) && code > 0 && code < 0x10ffff ? String.fromCodePoint(code) : '';
    });
}

function stripTags(html: string): string {
  return decodeHtmlEntities(html.replace(/<[^>]+>/g, ' '))
    .replace(/\s+/g, ' ')
    .trim();
}

export function resolveSafeUrl(href: string, baseUrl: string): string | null {
  const clean = href.trim();
  if (!clean || clean.startsWith('#') || /^(javascript|mailto|tel|data):/i.test(clean)) {
    return null;
  }
  try {
    const resolved = new URL(clean, baseUrl);
    if (resolved.protocol !== 'http:' && resolved.protocol !== 'https:') return null;
    return resolved.toString();
  } catch {
    return null;
  }
}

export function extractReaderPage(
  rawHtml: string,
  baseUrl: string,
  opts?: { finalUrl?: string; status?: number; contentType?: string; xFrameBlocked?: boolean }
): ReaderPageData {
  const titleMatch = rawHtml.match(/<title[^>]*>([\s\S]*?)<\/title>/i);
  const title = titleMatch ? stripTags(titleMatch[1]).slice(0, 140) : baseUrl;

  const descMatch =
    rawHtml.match(/<meta[^>]+name=["']description["'][^>]+content=["']([^"']*)["']/i) ||
    rawHtml.match(/<meta[^>]+content=["']([^"']*)["'][^>]+name=["']description["']/i);
  const description = descMatch ? decodeHtmlEntities(descMatch[1]).trim().slice(0, 260) : '';

  const cleaned = rawHtml
    .replace(/<script[\s\S]*?<\/script>/gi, ' ')
    .replace(/<style[\s\S]*?<\/style>/gi, ' ')
    .replace(/<noscript[\s\S]*?<\/noscript>/gi, ' ')
    .replace(/<svg[\s\S]*?<\/svg>/gi, ' ')
    .replace(/<!--[\s\S]*?-->/g, ' ');

  const blocks: BrowserBlock[] = [];
  const blockRe = /<(h1|h2|h3|p|li|blockquote)\b[^>]*>([\s\S]*?)<\/\1>/gi;
  let bm: RegExpExecArray | null;
  while ((bm = blockRe.exec(cleaned)) !== null && blocks.length < 80) {
    const tag = bm[1].toLowerCase();
    const text = stripTags(bm[2]);
    if (text.length < 3) continue;
    const prev = blocks[blocks.length - 1];
    if (prev && prev.text === text) continue;
    const kind: BrowserBlock['kind'] =
      tag === 'h1' ? 'h1' : tag === 'h2' ? 'h2' : tag === 'h3' ? 'h3' : tag === 'li' ? 'li' : tag === 'blockquote' ? 'quote' : 'p';
    blocks.push({ kind, text: text.slice(0, 600) });
  }

  const links: BrowserLinkItem[] = [];
  const seenHref = new Set<string>();
  const linkRe = /<a\b[^>]*href=["']([^"']+)["'][^>]*>([\s\S]*?)<\/a>/gi;
  let lm: RegExpExecArray | null;
  while ((lm = linkRe.exec(cleaned)) !== null && links.length < 40) {
    const resolved = resolveSafeUrl(decodeHtmlEntities(lm[1]), baseUrl);
    if (!resolved || seenHref.has(resolved)) continue;
    const label = stripTags(lm[2]).slice(0, 90);
    if (label.length < 2) continue;
    seenHref.add(resolved);
    links.push({ label, href: resolved });
  }

  const images: string[] = [];
  const seenImg = new Set<string>();
  const imgRe = /<img\b[^>]*src=["']([^"']+)["'][^>]*>/gi;
  let im: RegExpExecArray | null;
  while ((im = imgRe.exec(cleaned)) !== null && images.length < 8) {
    const resolved = resolveSafeUrl(decodeHtmlEntities(im[1]), baseUrl);
    if (!resolved || seenImg.has(resolved) || !isSafePublicHttpUrl(resolved)) continue;
    if (/pixel|spacer|1x1|favicon|icon/i.test(resolved)) continue;
    seenImg.add(resolved);
    images.push(resolved);
  }

  return {
    url: baseUrl,
    finalUrl: opts?.finalUrl ?? baseUrl,
    status: opts?.status ?? 200,
    title: title || baseUrl,
    description,
    contentType: opts?.contentType ?? 'text/html',
    xFrameBlocked: Boolean(opts?.xFrameBlocked),
    blocks,
    links,
    images,
  };
}

export function isFramingBlocked(xFrameOptions: string | null, csp: string | null): boolean {
  if (xFrameOptions && /\b(deny|sameorigin)\b/i.test(xFrameOptions)) {
    return true;
  }
  if (csp && /frame-ancestors\s+([^;]+)/i.test(csp)) {
    const match = csp.match(/frame-ancestors\s+([^;]+)/i);
    if (match && !/\*/.test(match[1])) {
      return true;
    }
  }
  return false;
}

export function parseDuckDuckGoHtml(html: string, limit = 12): WebSearchResult[] {
  const results: WebSearchResult[] = [];
  const seen = new Set<string>();
  const re = /<a\b[^>]*class=["'][^"']*result__a[^"']*["'][^>]*href=["']([^"']+)["'][^>]*>([\s\S]*?)<\/a>/gi;
  let m: RegExpExecArray | null;
  while ((m = re.exec(html)) !== null && results.length < limit) {
    let href = decodeHtmlEntities(m[1]).trim();
    if (href.startsWith('//')) href = `https:${href}`;
    try {
      const u = new URL(href);
      const uddg = u.searchParams.get('uddg');
      if (uddg) href = decodeURIComponent(uddg);
    } catch {
      continue;
    }
    if (!isSafePublicHttpUrl(href) || seen.has(href)) continue;
    const title = stripTags(m[2]).slice(0, 120);
    if (!title) continue;
    seen.add(href);

    // Grab nearby snippet if present
    const tail = html.slice(m.index, m.index + 900);
    const snMatch = tail.match(/class=["'][^"']*result__snippet[^"']*["'][^>]*>([\s\S]*?)<\/(?:a|div)>/i);
    const snippet = snMatch ? stripTags(snMatch[1]).slice(0, 220) : '';
    let domain = '';
    try {
      domain = new URL(href).hostname.replace(/^www\./, '');
    } catch {
      domain = '';
    }
    results.push({ title, url: href, snippet, domain });
  }
  return results;
}
