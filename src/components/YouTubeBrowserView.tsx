import { useCallback, useEffect, useRef, useState } from 'react';
import {
  ArrowLeft,
  ArrowRight,
  Download,
  Film,
  Home,
  Loader2,
  Play,
  RefreshCw,
  Search,
  Sparkles,
  Trash2,
  Upload,
} from 'lucide-react';
import type { DiskVideoMeta } from '../types';
import {
  buildYouTubeEmbedUrl,
  extractYouTubeVideoId,
  type YouTubeSearchResult,
} from '../utils/youtube';
import { formatBytes } from '../utils/aether';

interface YouTubeBrowserViewProps {
  onBootEmulator: () => void;
}

interface HistoryEntry {
  kind: 'home' | 'search' | 'watch';
  value: string;
  label: string;
}

const STARTER_TOPICS = [
  'synthwave radio',
  'lofi hip hop',
  'retro x86 os',
  'compaq presario c700',
];

export function YouTubeBrowserView({ onBootEmulator }: YouTubeBrowserViewProps) {
  const [address, setAddress] = useState('https://www.youtube.com');
  const [history, setHistory] = useState<HistoryEntry[]>([
    { kind: 'home', value: 'synthwave radio', label: 'YouTube' },
  ]);
  const [histIdx, setHistIdx] = useState(0);

  const [activeVideo, setActiveVideo] = useState<YouTubeSearchResult | null>(null);
  const [iframeKey, setIframeKey] = useState(0);
  const [results, setResults] = useState<YouTubeSearchResult[]>([]);
  const [searchLoading, setSearchLoading] = useState(false);
  const [searchError, setSearchError] = useState<string | null>(null);

  const [diskVideos, setDiskVideos] = useState<DiskVideoMeta[]>([]);
  const [videosLoading, setVideosLoading] = useState(false);
  const [converting, setConverting] = useState(false);
  const [convertSeconds, setConvertSeconds] = useState(15);
  const [videoNotice, setVideoNotice] = useState<{ ok: boolean; text: string } | null>(null);

  const fileInputRef = useRef<HTMLInputElement | null>(null);
  const currentEntry = history[histIdx] ?? history[0];

  const loadDiskVideos = useCallback(async () => {
    setVideosLoading(true);
    try {
      const res = await fetch('/api/videos');
      if (res.ok) {
        const data = await res.json();
        setDiskVideos(Array.isArray(data.videos) ? data.videos : []);
      }
    } catch {
      // keep existing state
    } finally {
      setVideosLoading(false);
    }
  }, []);

  const runSearch = useCallback(async (query: string) => {
    const trimmed = query.trim();
    if (!trimmed) return;
    setSearchLoading(true);
    setSearchError(null);
    try {
      const res = await fetch(`/api/youtube/search?q=${encodeURIComponent(trimmed)}`);
      const data = await res.json();
      if (!res.ok) {
        setSearchError(data.error || `Erro HTTP ${res.status} ao buscar no YouTube.`);
        setResults([]);
        return;
      }
      setResults(Array.isArray(data.results) ? data.results : []);
    } catch (err) {
      setSearchError(err instanceof Error ? err.message : 'Falha de rede ao pesquisar no YouTube.');
      setResults([]);
    } finally {
      setSearchLoading(false);
    }
  }, []);

  useEffect(() => {
    void loadDiskVideos();
    void runSearch('synthwave radio');
  }, [loadDiskVideos, runSearch]);

  const pushHistory = (entry: HistoryEntry) => {
    setHistory((prev) => {
      const sliced = prev.slice(0, histIdx + 1);
      return [...sliced, entry];
    });
    setHistIdx((i) => i + 1);
  };

  const openVideo = (video: YouTubeSearchResult, record = true) => {
    setActiveVideo(video);
    setAddress(`https://www.youtube.com/watch?v=${video.id}`);
    setIframeKey((k) => k + 1);
    if (record) {
      pushHistory({ kind: 'watch', value: video.id, label: video.title });
    }
  };

  const handleNavigate = (rawInput: string) => {
    const trimmed = rawInput.trim();
    if (!trimmed) return;

    const vid = extractYouTubeVideoId(trimmed);
    if (vid) {
      const match = results.find((r) => r.id === vid);
      openVideo(
        match ?? {
          id: vid,
          title: `Vídeo YouTube (${vid})`,
          channel: 'YouTube',
          duration: '',
          views: '',
          thumbnail: `https://i.ytimg.com/vi/${vid}/mqdefault.jpg`,
        },
        true
      );
      return;
    }

    const q = trimmed.replace(/^https?:\/\/(?:www\.)?youtube\.com\/results\?search_query=/i, '');
    const decoded = decodeURIComponent(q.replace(/\+/g, ' '));
    setActiveVideo(null);
    setAddress(`https://www.youtube.com/results?search_query=${encodeURIComponent(decoded)}`);
    pushHistory({ kind: 'search', value: decoded, label: decoded });
    void runSearch(decoded);
  };

  const goHistory = (delta: number) => {
    const next = histIdx + delta;
    if (next < 0 || next >= history.length) return;
    setHistIdx(next);
    const ent = history[next];
    if (ent.kind === 'home') {
      setActiveVideo(null);
      setAddress('https://www.youtube.com');
      void runSearch(ent.value);
    } else if (ent.kind === 'search') {
      setActiveVideo(null);
      setAddress(`https://www.youtube.com/results?search_query=${encodeURIComponent(ent.value)}`);
      void runSearch(ent.value);
    } else if (ent.kind === 'watch') {
      const found = results.find((r) => r.id === ent.value);
      setActiveVideo(
        found ?? {
          id: ent.value,
          title: ent.label,
          channel: 'YouTube',
          duration: '',
          views: '',
          thumbnail: `https://i.ytimg.com/vi/${ent.value}/mqdefault.jpg`,
        }
      );
      setAddress(`https://www.youtube.com/watch?v=${ent.value}`);
      setIframeKey((k) => k + 1);
    }
  };

  const handleHome = () => {
    setActiveVideo(null);
    setAddress('https://www.youtube.com');
    pushHistory({ kind: 'home', value: 'synthwave radio', label: 'YouTube' });
    void runSearch('synthwave radio');
  };

  const handleReload = () => {
    if (activeVideo) {
      setIframeKey((k) => k + 1);
    } else {
      void runSearch(currentEntry?.kind === 'search' ? currentEntry.value : 'synthwave radio');
    }
  };

  const handleUploadVideo = async (file: File) => {
    setConverting(true);
    setVideoNotice(null);
    try {
      const res = await fetch(
        `/api/videos/convert?name=${encodeURIComponent(file.name)}&seconds=${convertSeconds}`,
        {
          method: 'POST',
          headers: { 'Content-Type': file.type || 'application/octet-stream' },
          body: file,
        }
      );
      const data = await res.json();
      if (!res.ok) {
        setVideoNotice({ ok: false, text: data.error || 'Erro ao converter vídeo.' });
        return;
      }
      setDiskVideos(Array.isArray(data.videos) ? data.videos : []);
      setVideoNotice({
        ok: true,
        text: `${data.name} convertido com ffmpeg e gravado em /VIDEOS na imagem FAT32.`,
      });
    } catch (err) {
      setVideoNotice({
        ok: false,
        text: err instanceof Error ? err.message : 'Erro ao enviar vídeo.',
      });
    } finally {
      setConverting(false);
      if (fileInputRef.current) fileInputRef.current.value = '';
    }
  };

  const handleGenerateDemo = async () => {
    setConverting(true);
    setVideoNotice(null);
    try {
      const res = await fetch('/api/videos/demo', { method: 'POST' });
      const data = await res.json();
      if (!res.ok) {
        setVideoNotice({ ok: false, text: data.error || 'Erro ao gerar demo.' });
        return;
      }
      setDiskVideos(Array.isArray(data.videos) ? data.videos : []);
      setVideoNotice({
        ok: true,
        text: 'AETHER.AEV gerado com ffmpeg e gravado em /VIDEOS na imagem FAT32.',
      });
    } catch (err) {
      setVideoNotice({
        ok: false,
        text: err instanceof Error ? err.message : 'Erro ao gerar demo.',
      });
    } finally {
      setConverting(false);
    }
  };

  const handleDeleteVideo = async (name: string) => {
    try {
      const res = await fetch(`/api/videos/${encodeURIComponent(name)}`, { method: 'DELETE' });
      const data = await res.json();
      if (res.ok) {
        setDiskVideos(Array.isArray(data.videos) ? data.videos : []);
        setVideoNotice({ ok: true, text: `${name} removido do disco FAT32.` });
      }
    } catch {
      // ignore
    }
  };

  const embedUrl = activeVideo ? buildYouTubeEmbedUrl(activeVideo.id, true) : '';

  return (
    <div className="grid grid-cols-1 xl:grid-cols-[1fr_340px] gap-6 items-start">
      {/* Main Browser Window */}
      <section className="flex flex-col bg-[#121721] border border-[#1e2633] rounded-xl overflow-hidden min-w-0">
        {/* Browser Navigation Bar */}
        <div className="flex flex-wrap items-center gap-2 px-3 py-2.5 bg-[#0f141d] border-b border-[#1e2633]">
          <div className="flex items-center gap-1">
            <button
              type="button"
              onClick={() => goHistory(-1)}
              disabled={histIdx <= 0}
              aria-label="Voltar"
              className="p-1.5 rounded-md text-[#94a3b8] hover:text-[#e6edf3] hover:bg-[#1a2230] disabled:opacity-35 cursor-pointer"
            >
              <ArrowLeft className="w-4 h-4" />
            </button>
            <button
              type="button"
              onClick={() => goHistory(1)}
              disabled={histIdx >= history.length - 1}
              aria-label="Avançar"
              className="p-1.5 rounded-md text-[#94a3b8] hover:text-[#e6edf3] hover:bg-[#1a2230] disabled:opacity-35 cursor-pointer"
            >
              <ArrowRight className="w-4 h-4" />
            </button>
            <button
              type="button"
              onClick={handleReload}
              aria-label="Recarregar"
              className="p-1.5 rounded-md text-[#94a3b8] hover:text-[#e6edf3] hover:bg-[#1a2230] cursor-pointer"
            >
              <RefreshCw className="w-4 h-4" />
            </button>
            <button
              type="button"
              onClick={handleHome}
              aria-label="Início do YouTube"
              className="p-1.5 rounded-md text-[#94a3b8] hover:text-[#e6edf3] hover:bg-[#1a2230] cursor-pointer"
            >
              <Home className="w-4 h-4" />
            </button>
          </div>

          <form
            className="flex-1 min-w-[220px] flex items-center gap-2"
            onSubmit={(e) => {
              e.preventDefault();
              handleNavigate(address);
            }}
          >
            <div className="flex-1 flex items-center gap-2 px-3 py-1.5 rounded-lg bg-[#0b0e14] border border-[#1e2633] focus-within:border-[#3b82f6]">
              <Search className="w-3.5 h-3.5 text-[#64748b] shrink-0" />
              <input
                type="text"
                value={address}
                onChange={(e) => setAddress(e.target.value)}
                placeholder="Pesquise no YouTube ou cole um link (youtube.com/watch?v=...)"
                aria-label="Barra de endereço ou pesquisa do YouTube"
                className="w-full bg-transparent text-xs text-[#e6edf3] placeholder:text-[#64748b] focus:outline-none"
              />
            </div>
            <button
              type="submit"
              className="px-3.5 py-1.5 text-xs font-medium rounded-lg bg-[#dc2626] text-white hover:bg-[#b91c1c] transition-colors whitespace-nowrap shrink-0 cursor-pointer"
            >
              Ir
            </button>
          </form>
        </div>

        {/* Quick Topic Bar */}
        <div className="flex flex-wrap items-center gap-2 px-4 py-2 border-b border-[#1e2633] bg-[#121721]">
          <span className="text-[11px] font-medium text-[#64748b]">Sugestões:</span>
          {STARTER_TOPICS.map((topic) => (
            <button
              key={topic}
              type="button"
              onClick={() => handleNavigate(topic)}
              className="px-2.5 py-1 text-[11px] rounded-md bg-[#1a2230] text-[#cbd5e1] hover:bg-[#243044] hover:text-white transition-colors cursor-pointer"
            >
              {topic}
            </button>
          ))}
        </div>

        {/* Active Video Player */}
        {activeVideo && embedUrl && (
          <div className="bg-[#05070a] border-b border-[#1e2633]">
            <div className="aspect-video w-full max-h-[62vh] bg-black">
              <iframe
                key={iframeKey}
                src={embedUrl}
                title={activeVideo.title}
                className="w-full h-full border-0"
                allow="accelerometer; autoplay; clipboard-write; encrypted-media; gyroscope; picture-in-picture; fullscreen"
                referrerPolicy="strict-origin-when-cross-origin"
                allowFullScreen
                data-testid="youtube-embed-iframe"
              />
            </div>
            <div className="flex flex-wrap items-center justify-between gap-3 px-4 py-3 bg-[#0f141d]">
              <div className="min-w-0">
                <h2 className="text-sm font-semibold text-[#e6edf3] truncate">{activeVideo.title}</h2>
                <p className="text-xs text-[#94a3b8]">
                  {activeVideo.channel}
                  {activeVideo.views ? ` · ${activeVideo.views}` : ''}
                </p>
              </div>
              <button
                type="button"
                onClick={() => {
                  setActiveVideo(null);
                  setAddress('https://www.youtube.com');
                }}
                className="px-3 py-1.5 text-xs font-medium rounded-md border border-[#1e2633] text-[#cbd5e1] hover:bg-[#1a2230] cursor-pointer"
              >
                Fechar player
              </button>
            </div>
          </div>
        )}

        {/* Search Results Grid */}
        <div className="p-4 flex flex-col gap-3">
          <div className="flex items-center justify-between">
            <h2 className="text-sm font-semibold text-[#e6edf3]">
              {activeVideo ? 'Mais resultados' : 'Vídeos do YouTube'}
            </h2>
            {searchLoading && (
              <span className="inline-flex items-center gap-1.5 text-xs text-[#94a3b8]">
                <Loader2 className="w-3.5 h-3.5 animate-spin" />
                Buscando...
              </span>
            )}
          </div>

          {searchError && (
            <div className="px-3.5 py-2.5 rounded-lg bg-[#450a0a]/50 border border-[#7f1d1d]/60 text-xs text-[#fca5a5]">
              {searchError} Você ainda pode colar um link direto do YouTube acima.
            </div>
          )}

          {!searchLoading && results.length === 0 && !searchError && (
            <p className="text-xs text-[#94a3b8] py-8 text-center">
              Nenhum vídeo encontrado. Tente outra busca ou cole um link do YouTube na barra acima.
            </p>
          )}

          <div className="grid grid-cols-1 sm:grid-cols-2 lg:grid-cols-3 gap-3">
            {results.map((vid) => {
              const isSelected = activeVideo?.id === vid.id;
              return (
                <button
                  key={vid.id}
                  type="button"
                  onClick={() => openVideo(vid)}
                  className={`group text-left rounded-lg overflow-hidden border transition-colors cursor-pointer flex flex-col ${
                    isSelected
                      ? 'bg-[#1a2230] border-[#dc2626]'
                      : 'bg-[#0f141d] border-[#1e2633] hover:border-[#3b82f6]'
                  }`}
                >
                  <div className="relative aspect-video w-full bg-[#05070a] overflow-hidden">
                    <img
                      src={vid.thumbnail}
                      alt={vid.title}
                      loading="lazy"
                      className="w-full h-full object-cover group-hover:scale-[1.02] transition-transform"
                    />
                    <span className="absolute inset-0 flex items-center justify-center bg-black/20 opacity-0 group-hover:opacity-100 transition-opacity">
                      <span className="w-10 h-10 rounded-full bg-[#dc2626] flex items-center justify-center text-white">
                        <Play className="w-4 h-4 fill-white ml-0.5" />
                      </span>
                    </span>
                    {vid.duration && (
                      <span className="absolute right-1.5 bottom-1.5 px-1.5 py-0.5 rounded bg-black/80 text-[10px] font-mono text-white">
                        {vid.duration}
                      </span>
                    )}
                  </div>
                  <div className="p-2.5 flex flex-col gap-1">
                    <span className="text-xs font-medium text-[#e6edf3] line-clamp-2 leading-snug">
                      {vid.title}
                    </span>
                    <span className="text-[11px] text-[#94a3b8] truncate">
                      {vid.channel}
                      {vid.views ? ` · ${vid.views}` : ''}
                    </span>
                  </div>
                </button>
              );
            })}
          </div>
        </div>
      </section>

      {/* Right Rail: FAT32 Video Bridge for Aether-x86 OS */}
      <aside className="flex flex-col divide-y divide-[#1e2633] bg-[#121721] border border-[#1e2633] rounded-xl">
        <div className="p-5 flex flex-col gap-2">
          <h2 className="text-sm font-semibold text-[#e6edf3]">Ponte YouTube → Aether-x86</h2>
          <p className="text-xs text-[#94a3b8] leading-relaxed">
            Mesmo com 3 GB de RAM (o Aether-x86 agora libera até 192 MB de heap), Chrome e Firefox exigem sistema POSIX/Linux ou Windows completo. Aqui você assiste YouTube e converte MP4/WebM para{' '}
            <span className="font-mono text-[#e6edf3]">.AEV1</span> (128×72) no disco FAT32.
          </p>
        </div>

        <div className="p-5 flex flex-col gap-3">
          <div className="flex items-center justify-between gap-2">
            <h3 className="text-xs font-semibold text-[#e6edf3] uppercase tracking-wide">
              Converter com ffmpeg
            </h3>
            <select
              aria-label="Duração máxima do vídeo"
              value={convertSeconds}
              onChange={(e) => setConvertSeconds(Number(e.target.value))}
              className="px-2 py-1 text-[11px] rounded bg-[#0b0e14] border border-[#1e2633] text-[#e6edf3]"
            >
              <option value={6}>6s</option>
              <option value={15}>15s</option>
              <option value={30}>30s</option>
              <option value={45}>45s</option>
            </select>
          </div>

          <input
            ref={fileInputRef}
            type="file"
            accept="video/*"
            className="hidden"
            onChange={(e) => {
              const f = e.target.files?.[0];
              if (f) void handleUploadVideo(f);
            }}
          />

          <button
            type="button"
            onClick={() => fileInputRef.current?.click()}
            disabled={converting}
            className="inline-flex items-center justify-center gap-2 px-4 py-2 text-xs font-medium rounded-lg bg-[#2563eb] text-white hover:bg-[#1d4ed8] transition-colors disabled:opacity-50 cursor-pointer"
          >
            {converting ? <Loader2 className="w-3.5 h-3.5 animate-spin" /> : <Upload className="w-3.5 h-3.5" />}
            {converting ? 'Convertendo...' : 'Enviar MP4/WebM para o OS'}
          </button>

          <button
            type="button"
            onClick={() => void handleGenerateDemo()}
            disabled={converting}
            className="inline-flex items-center justify-center gap-2 px-4 py-2 text-xs font-medium rounded-lg bg-[#1a2230] border border-[#2a3446] text-[#e6edf3] hover:bg-[#232d3f] transition-colors disabled:opacity-50 cursor-pointer"
          >
            <Sparkles className="w-3.5 h-3.5" />
            Gerar vídeo demo (AETHER.AEV)
          </button>

          {videoNotice && (
            <div
              className={`px-3 py-2 rounded-lg text-[11px] border ${
                videoNotice.ok
                  ? 'bg-[#052e16]/60 border-[#14532d]/60 text-[#86efac]'
                  : 'bg-[#450a0a]/60 border-[#7f1d1d]/60 text-[#fca5a5]'
              }`}
            >
              {videoNotice.text}
            </div>
          )}
        </div>

        <div className="p-5 flex flex-col gap-3">
          <div className="flex items-center justify-between">
            <h3 className="text-xs font-semibold text-[#e6edf3] uppercase tracking-wide">
              Disco FAT32 (/VIDEOS)
            </h3>
            <span className="text-[11px] font-mono text-[#94a3b8]">{diskVideos.length} arq</span>
          </div>

          {videosLoading ? (
            <div className="h-12 rounded bg-[#0b0e14]/60 animate-pulse" />
          ) : diskVideos.length === 0 ? (
            <p className="text-xs text-[#94a3b8]">Nenhum vídeo em /VIDEOS ainda.</p>
          ) : (
            <ul className="flex flex-col gap-2">
              {diskVideos.map((v) => (
                <li
                  key={v.name}
                  className="p-2.5 rounded-lg bg-[#0b0e14] border border-[#1e2633] flex items-center justify-between gap-2"
                >
                  <div className="min-w-0 flex items-center gap-2">
                    <Film className="w-4 h-4 text-[#dc2626] shrink-0" />
                    <div className="min-w-0">
                      <p className="text-xs font-mono font-medium text-[#e6edf3] truncate">{v.name}</p>
                      <p className="text-[10px] text-[#94a3b8]">
                        {v.width}×{v.height} · {v.fps}fps · {v.durationSec}s · {formatBytes(v.size)}
                      </p>
                    </div>
                  </div>
                  <div className="flex items-center gap-1 shrink-0">
                    <a
                      href={`/api/videos/${encodeURIComponent(v.name)}`}
                      aria-label={`Baixar ${v.name}`}
                      className="p-1.5 rounded text-[#94a3b8] hover:text-[#e6edf3] hover:bg-[#1a2230]"
                    >
                      <Download className="w-3.5 h-3.5" />
                    </a>
                    <button
                      type="button"
                      onClick={() => void handleDeleteVideo(v.name)}
                      aria-label={`Excluir ${v.name}`}
                      className="p-1.5 rounded text-[#94a3b8] hover:text-[#f87171] hover:bg-[#1a2230] cursor-pointer"
                    >
                      <Trash2 className="w-3.5 h-3.5" />
                    </button>
                  </div>
                </li>
              ))}
            </ul>
          )}

          <button
            type="button"
            onClick={onBootEmulator}
            className="inline-flex items-center justify-center gap-2 px-4 py-2 text-xs font-medium rounded-lg border border-[#2a3446] text-[#e6edf3] hover:bg-[#1a2230] transition-colors cursor-pointer"
          >
            <Play className="w-3.5 h-3.5" />
            Abrir no Emulador (AetherTube)
          </button>
        </div>
      </aside>
    </div>
  );
}
