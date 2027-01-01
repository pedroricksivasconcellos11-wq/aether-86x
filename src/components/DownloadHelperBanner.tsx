import { useEffect, useState } from 'react';
import { Check, Copy, ExternalLink, X } from 'lucide-react';
import { copyTextReliable, isEmbeddedIframe, toAbsoluteUrl } from '../utils/download';
import { formatBytes } from '../utils/aether';

export interface ActiveDownloadTarget {
  fileName: string;
  url: string;
}

interface DownloadHelperBannerProps {
  target: ActiveDownloadTarget | null;
  error?: string | null;
  onDismiss: () => void;
  compact?: boolean;
}

export function DownloadHelperBanner({
  target,
  error,
  onDismiss,
  compact = false,
}: DownloadHelperBannerProps) {
  const [copied, setCopied] = useState(false);
  const [probe, setProbe] = useState<string | null>(null);
  const [probeErr, setProbeErr] = useState<string | null>(null);

  const absUrl = target ? toAbsoluteUrl(target.url) : '';
  const embedded = isEmbeddedIframe();

  useEffect(() => {
    if (!target || !absUrl) {
      setProbe(null);
      setProbeErr(null);
      return;
    }
    let cancelled = false;
    setProbe('Verificando arquivo...');
    setProbeErr(null);

    fetch(absUrl, { method: 'HEAD', cache: 'no-store' })
      .then((res) => {
        if (cancelled) return;
        const ct = (res.headers.get('content-type') || '').toLowerCase();
        const len = Number(res.headers.get('content-length') || 0);
        if (!res.ok) {
          setProbe(null);
          setProbeErr(`Servidor retornou HTTP ${res.status} para ${target.fileName}.`);
          return;
        }
        if (ct.includes('text/html')) {
          setProbe(null);
          setProbeErr('O endereço respondeu HTML (sessão/login). Abra o app fora da prévia.');
          return;
        }
        setProbe(len > 0 ? `Arquivo OK no servidor (${formatBytes(len)}).` : 'Arquivo OK no servidor.');
      })
      .catch(() => {
        if (cancelled) return;
        setProbe(null);
        setProbeErr('Não foi possível consultar o servidor pela prévia. Use Abrir link ou copie no navegador.');
      });

    return () => {
      cancelled = true;
    };
  }, [target, absUrl]);

  if (!target && !error) return null;

  if (error) {
    return (
      <div
        role="alert"
        className="rounded-lg border border-[#7f1d1d]/70 bg-[#450a0a]/60 px-3 py-2 text-xs text-[#fca5a5] flex items-center justify-between gap-2"
      >
        <span>{error}</span>
        <button
          type="button"
          onClick={onDismiss}
          aria-label="Fechar aviso"
          className="text-[#fca5a5] hover:text-white cursor-pointer shrink-0"
        >
          <X className="w-3.5 h-3.5" />
        </button>
      </div>
    );
  }

  if (!target) return null;

  const handleCopy = async () => {
    const ok = await copyTextReliable(absUrl);
    if (ok) {
      setCopied(true);
      window.setTimeout(() => setCopied(false), 1800);
    }
  };

  return (
    <div
      role="status"
      className={`rounded-lg border border-[#1d4ed8]/60 bg-[#0b1628] text-xs text-[#dbeafe] ${
        compact ? 'p-2.5 space-y-2' : 'p-3.5 space-y-2.5'
      }`}
    >
      <div className="flex items-start justify-between gap-2">
        <div className="min-w-0">
          <div className="font-medium text-[#e6edf3] truncate">{target.fileName}</div>
          {probeErr ? (
            <p className="text-[11px] text-[#fca5a5] leading-snug mt-0.5">{probeErr}</p>
          ) : probe ? (
            <p className="text-[11px] text-[#86efac] leading-snug mt-0.5">{probe}</p>
          ) : null}
          <p className="text-[11px] text-[#94a3b8] leading-snug mt-0.5">
            {embedded
              ? 'A prévia embutida pode bloquear downloads. Toque em Abrir link ou copie e cole no Chrome.'
              : 'Se não baixou sozinho, toque em Abrir link ou copie e cole no navegador.'}
          </p>
        </div>
        <button
          type="button"
          onClick={onDismiss}
          aria-label="Fechar"
          className="text-[#94a3b8] hover:text-[#e6edf3] cursor-pointer shrink-0 p-0.5"
        >
          <X className="w-3.5 h-3.5" />
        </button>
      </div>

      <div className={compact ? 'space-y-2' : 'flex flex-wrap items-center gap-2'}>
        <input
          type="text"
          readOnly
          value={absUrl}
          onFocus={(e) => e.currentTarget.select()}
          aria-label={`Link direto para ${target.fileName}`}
          className={`${
            compact ? 'w-full' : 'flex-1 min-w-[140px]'
          } px-2.5 py-1.5 rounded-md border border-[#1e3a8a]/60 bg-[#060b14] font-mono text-[11px] text-[#93c5fd]`}
        />
        <div className={compact ? 'grid grid-cols-2 gap-2' : 'flex items-center gap-2 shrink-0'}>
          <button
            type="button"
            onClick={() => void handleCopy()}
            className="inline-flex items-center justify-center gap-1 px-2.5 py-1.5 rounded-md border border-[#2a3447] bg-[#1e293b] hover:bg-[#334155] text-[11px] font-medium text-[#e6edf3] cursor-pointer shrink-0"
          >
            {copied ? <Check className="w-3 h-3 text-[#4ade80]" /> : <Copy className="w-3 h-3" />}
            {copied ? 'Copiado' : 'Copiar link'}
          </button>
          <a
            href={absUrl}
            target="_blank"
            rel="noopener noreferrer"
            className="inline-flex items-center justify-center gap-1 px-2.5 py-1.5 rounded-md bg-[#2563eb] hover:bg-[#1d4ed8] text-[11px] font-medium text-white shrink-0"
          >
            <ExternalLink className="w-3 h-3" />
            Abrir link
          </a>
        </div>
      </div>
    </div>
  );
}
