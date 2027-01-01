/**
 * Reliable download helpers that work across normal tabs, mobile browsers,
 * and sandboxed preview iframes (where `<a download>` on blob URLs may be
 * silently blocked by missing `allow-downloads`).
 */

export function isEmbeddedIframe(): boolean {
  if (typeof window === 'undefined') return false;
  try {
    return window.self !== window.top;
  } catch {
    return true;
  }
}

export function toAbsoluteUrl(url: string): string {
  if (!url) return '';
  if (/^https?:\/\//i.test(url)) return url;
  if (typeof window === 'undefined') return url;
  try {
    return new URL(url, window.location.origin).toString();
  } catch {
    return url;
  }
}

export function ensureDownloadParam(url: string): string {
  if (!url) return url;
  if (/[?&]download=1(&|$)/.test(url)) return url;
  return `${url}${url.includes('?') ? '&' : '?'}download=1`;
}

export async function copyTextReliable(text: string): Promise<boolean> {
  if (!text) return false;
  if (typeof navigator !== 'undefined' && navigator.clipboard?.writeText) {
    try {
      await navigator.clipboard.writeText(text);
      return true;
    } catch {
      // Fallback below for sandboxed iframes where Clipboard API is denied
    }
  }
  if (typeof document === 'undefined') return false;
  try {
    const ta = document.createElement('textarea');
    ta.value = text;
    ta.setAttribute('readonly', 'true');
    ta.style.position = 'fixed';
    ta.style.left = '-9999px';
    ta.style.top = '0';
    document.body.appendChild(ta);
    ta.focus();
    ta.select();
    const ok = document.execCommand('copy');
    document.body.removeChild(ta);
    return ok;
  } catch {
    return false;
  }
}

export async function triggerBlobDownload(
  url: string,
  fileName: string
): Promise<{ ok: boolean; error?: string }> {
  try {
    const res = await fetch(url, { cache: 'no-store' });
    if (!res.ok) {
      let msg = `Falha ao baixar ${fileName} (HTTP ${res.status}).`;
      try {
        const text = await res.text();
        if (text) {
          try {
            const parsed = JSON.parse(text) as { error?: string };
            if (parsed.error) msg = parsed.error;
          } catch {
            if (text.length < 180) msg = text;
          }
        }
      } catch {
        // Keep default message
      }
      return { ok: false, error: msg };
    }

    const blob = await res.blob();
    if (blob.size === 0) {
      return { ok: false, error: `O arquivo ${fileName} veio vazio do servidor.` };
    }

    const objUrl = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = objUrl;
    a.download = fileName;
    a.rel = 'noopener';
    a.style.display = 'none';
    document.body.appendChild(a);
    a.click();
    document.body.removeChild(a);
    window.setTimeout(() => URL.revokeObjectURL(objUrl), 60_000);
    return { ok: true };
  } catch (err) {
    return {
      ok: false,
      error:
        err instanceof Error
          ? `Erro de rede ao baixar ${fileName}: ${err.message}`
          : `Erro de rede ao baixar ${fileName}.`,
    };
  }
}
