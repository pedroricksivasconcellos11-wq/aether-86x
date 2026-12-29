export interface YouTubeSearchResult {
  id: string;
  title: string;
  channel: string;
  duration: string;
  thumbnail: string;
  views: string;
}

export interface AevHeaderInfo {
  valid: boolean;
  width: number;
  height: number;
  fps: number;
  frameCount: number;
  durationSec: number;
}

const YT_ID_RE = /^[A-Za-z0-9_-]{11}$/;

/**
 * Extracts an 11-character YouTube video ID from URLs (watch, youtu.be, shorts,
 * embed, live) or a bare 11-char ID. Returns null when input is a search query
 * or invalid URL.
 */
export function extractYouTubeVideoId(input: string): string | null {
  const trimmed = input.trim();
  if (!trimmed) return null;
  if (YT_ID_RE.test(trimmed)) return trimmed;

  let normalized = trimmed;
  if (!/^https?:\/\//i.test(normalized) && /(?:youtube\.com|youtu\.be)/i.test(normalized)) {
    normalized = `https://${normalized}`;
  }

  try {
    const u = new URL(normalized);
    const host = u.hostname.replace(/^www\.|^m\./i, '').toLowerCase();

    if (host === 'youtu.be') {
      const seg = u.pathname.replace(/^\/+/, '').split('/')[0] ?? '';
      return YT_ID_RE.test(seg) ? seg : null;
    }

    if (host === 'youtube.com' || host === 'youtube-nocookie.com' || host === 'music.youtube.com') {
      const v = u.searchParams.get('v');
      if (v && YT_ID_RE.test(v)) return v;

      const parts = u.pathname.replace(/^\/+/, '').split('/');
      if (['embed', 'shorts', 'live', 'v'].includes(parts[0] ?? '') && parts[1]) {
        return YT_ID_RE.test(parts[1]) ? parts[1] : null;
      }
    }
  } catch {
    return null;
  }

  return null;
}

export function buildYouTubeEmbedUrl(videoId: string, autoplay = true): string {
  if (!YT_ID_RE.test(videoId)) return '';
  const params = new URLSearchParams({
    rel: '0',
    modestbranding: '1',
    autoplay: autoplay ? '1' : '0',
  });
  return `https://www.youtube-nocookie.com/embed/${videoId}?${params.toString()}`;
}

export function sanitizeAevBasename(input: string): string {
  const noExt = input.replace(/\.[^.]+$/, '');
  const cleaned = noExt
    .normalize('NFD')
    .replace(/[\u0300-\u036f]/g, '')
    .toUpperCase()
    .replace(/[^A-Z0-9]/g, '')
    .slice(0, 8);
  return cleaned || 'VIDEO';
}

export function parseAevHeader(buf: Uint8Array): AevHeaderInfo {
  if (buf.length < 16) {
    return { valid: false, width: 0, height: 0, fps: 0, frameCount: 0, durationSec: 0 };
  }
  const magic = String.fromCharCode(buf[0], buf[1], buf[2], buf[3]);
  if (magic !== 'AEV1') {
    return { valid: false, width: 0, height: 0, fps: 0, frameCount: 0, durationSec: 0 };
  }
  const view = new DataView(buf.buffer, buf.byteOffset, buf.byteLength);
  const width = view.getUint16(4, true);
  const height = view.getUint16(6, true);
  const fps = view.getUint16(8, true);
  const frameCount = view.getUint16(10, true);
  const durationSec = fps > 0 ? Math.round((frameCount / fps) * 10) / 10 : 0;
  return {
    valid: width > 0 && height > 0 && frameCount > 0,
    width,
    height,
    fps,
    frameCount,
    durationSec,
  };
}

function collectVideoRenderers(node: unknown, out: Record<string, unknown>[], limit: number): void {
  if (out.length >= limit || !node || typeof node !== 'object') return;
  if (Array.isArray(node)) {
    for (const item of node) {
      collectVideoRenderers(item, out, limit);
      if (out.length >= limit) return;
    }
    return;
  }
  const obj = node as Record<string, unknown>;
  if (obj.videoRenderer && typeof obj.videoRenderer === 'object') {
    out.push(obj.videoRenderer as Record<string, unknown>);
    if (out.length >= limit) return;
  }
  for (const key of Object.keys(obj)) {
    collectVideoRenderers(obj[key], out, limit);
    if (out.length >= limit) return;
  }
}

function readYtText(field: unknown): string {
  if (!field || typeof field !== 'object') return '';
  const f = field as Record<string, unknown>;
  if (typeof f.simpleText === 'string') return f.simpleText;
  if (Array.isArray(f.runs)) {
    return f.runs
      .map((r) => (r && typeof r === 'object' && typeof (r as Record<string, unknown>).text === 'string' ? (r as Record<string, unknown>).text : ''))
      .join('');
  }
  return '';
}

/**
 * Extracts real YouTube video entries from ytInitialData JSON inside a
 * youtube.com/results HTML response. Falls back to videoId regex if JSON
 * structure changes.
 */
export function parseYouTubeSearchHtml(html: string, limit = 12): YouTubeSearchResult[] {
  const results: YouTubeSearchResult[] = [];
  const seen = new Set<string>();

  const match = html.match(/var\s+ytInitialData\s*=\s*(\{[\s\S]*?\});\s*<\/script>/);
  if (match && match[1]) {
    try {
      const data = JSON.parse(match[1]);
      const renderers: Record<string, unknown>[] = [];
      collectVideoRenderers(data, renderers, limit * 2);

      for (const vr of renderers) {
        const id = typeof vr.videoId === 'string' ? vr.videoId : '';
        if (!YT_ID_RE.test(id) || seen.has(id)) continue;
        seen.add(id);

        const title = readYtText(vr.title) || `Vídeo ${id}`;
        const channel = readYtText(vr.ownerText) || readYtText(vr.shortBylineText) || 'YouTube';
        const duration = readYtText(vr.lengthText) || 'AO VIVO';
        const views = readYtText(vr.shortViewCountText) || '';

        results.push({
          id,
          title,
          channel,
          duration,
          views,
          thumbnail: `https://i.ytimg.com/vi/${id}/mqdefault.jpg`,
        });
        if (results.length >= limit) break;
      }
    } catch {
      // fall through to regex fallback
    }
  }

  if (results.length === 0) {
    const idRe = /"videoId":"([A-Za-z0-9_-]{11})"/g;
    let m: RegExpExecArray | null;
    while ((m = idRe.exec(html)) !== null && results.length < limit) {
      const id = m[1];
      if (seen.has(id)) continue;
      seen.add(id);
      results.push({
        id,
        title: `Vídeo YouTube (${id})`,
        channel: 'YouTube',
        duration: '',
        views: '',
        thumbnail: `https://i.ytimg.com/vi/${id}/mqdefault.jpg`,
      });
    }
  }

  return results;
}
