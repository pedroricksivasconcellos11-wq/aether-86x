import { useCallback, useEffect, useRef, useState } from 'react';
import {
  ArrowLeft,
  ArrowRight,
  Bookmark,
  Download,
  ExternalLink,
  Film,
  Globe,
  Home,
  Loader2,
  Play,
  Plus,
  RefreshCw,
  Search,
  Sparkles,
  Star,
  Trash2,
  Upload,
  X,
} from 'lucide-react';
import type { DiskVideoMeta } from '../types';
import {
  buildYouTubeEmbedUrl,
  type YouTubeSearchResult,
} from '../utils/youtube';
import {
  DEFAULT_BOOKMARKS,
  classifyBrowserInput,
  type BrowserBookmark,
  type ReaderPageData,
  type WebSearchResult,
} from '../utils/browser';
import { formatBytes } from '../utils/aether';

interface YouTubeBrowserViewProps {
  onBootEmulator: () => void;
}

type SearchEngine = 'web' | 'youtube';
type TabKind = 'newtab' | 'youtube-search' | 'youtube-watch' | 'web-search' | 'web-page';

interface TabHistoryItem {
  kind: TabKind;
  value: string;
  url: string;
  title: string;
}

interface BrowserTab {
  id: string;
  title: string;
  address: string;
  kind: TabKind;
  history: TabHistoryItem[];
  histIdx: number;
  loading: boolean;
  error: string | null;
  searchEngine: SearchEngine;
  // YouTube data
  ytResults: YouTubeSearchResult[];
  activeVideo: YouTubeSearchResult | null;
  iframeKey: number;
  // Web data
  webResults: WebSearchResult[];
  readerPage: ReaderPageData | null;
  viewMode: 'reader' | 'iframe';
}

const BOOKMARKS_KEY = 'aether-browser-bookmarks-v1';

const STARTER_YT_TOPICS = [
  'synthwave radio',
  'lofi hip hop',
  'retro x86 os',
  'compaq presario c700',
];

const STARTER_WEB_TOPICS = [
  'Compaq Presario C700 drivers DriverScape',
  'x86-64 UEFI bootloader tutorial',
  'Linux kernel latest release',
];

function loadBookmarks(): BrowserBookmark[] {
  try {
    const raw = localStorage.getItem(BOOKMARKS_KEY);
    if (!raw) return DEFAULT_BOOKMARKS;
    const parsed = JSON.parse(raw);
    if (Array.isArray(parsed) && parsed.length > 0) {
      return parsed.filter(
        (b): b is BrowserBookmark =>
          Boolean(b && typeof b.id === 'string' && typeof b.title === 'string' && typeof b.url === 'string')
      );
    }
  } catch {
    // ignore storage errors
  }
  return DEFAULT_BOOKMARKS;
}

function makeTabId(): string {
  return `tab-${Date.now()}-${Math.random().toString(36).slice(2, 7)}`;
}

function createTab(initial?: Partial<BrowserTab>): BrowserTab {
  const baseItem: TabHistoryItem = {
    kind: 'newtab',
    value: '',
    url: 'about:newtab',
    title: 'Nova Aba',
  };
  return {
    id: makeTabId(),
    title: 'Nova Aba',
    address: '',
    kind: 'newtab',
    history: [baseItem],
    histIdx: 0,
    loading: false,
    error: null,
    searchEngine: 'web',
    ytResults: [],
    activeVideo: null,
    iframeKey: 0,
    webResults: [],
    readerPage: null,
    viewMode: 'reader',
    ...initial,
  };
}

function getHostnameLabel(url: string): string {
  try {
    return new URL(url).hostname.replace(/^www\./, '');
  } catch {
    return url.slice(0, 28);
  }
}

export function YouTubeBrowserView({ onBootEmulator }: YouTubeBrowserViewProps) {
  const initialTabRef = useRef<BrowserTab | null>(null);
  if (!initialTabRef.current) {
    initialTabRef.current = createTab({
      title: 'YouTube',
      address: 'https://www.youtube.com',
      kind: 'youtube-search',
      searchEngine: 'youtube',
      history: [
        {
          kind: 'youtube-search',
          value: 'synthwave radio',
          url: 'https://www.youtube.com',
          title: 'YouTube',
        },
      ],
    });
  }

  const [tabs, setTabs] = useState<BrowserTab[]>(() => [initialTabRef.current!]);
  const [activeTabId, setActiveTabId] = useState<string>(() => initialTabRef.current!.id);
  const [bookmarks, setBookmarks] = useState<BrowserBookmark[]>(loadBookmarks);

  // FAT32 video bridge state
  const [diskVideos, setDiskVideos] = useState<DiskVideoMeta[]>([]);
  const [videosLoading, setVideosLoading] = useState(false);
  const [converting, setConverting] = useState(false);
  const [convertSeconds, setConvertSeconds] = useState(15);
  const [videoNotice, setVideoNotice] = useState<{ ok: boolean; text: string } | null>(null);
  const fileInputRef = useRef<HTMLInputElement | null>(null);
  const bootstrappedRef = useRef(false);

  const activeTab = tabs.find((t) => t.id === activeTabId) ?? tabs[0];

  useEffect(() => {
    try {
      localStorage.setItem(BOOKMARKS_KEY, JSON.stringify(bookmarks));
    } catch {
      // ignore quota errors
    }
  }, [bookmarks]);

  const updateTab = useCallback((tabId: string, updater: (tab: BrowserTab) => BrowserTab) => {
    setTabs((prev) => prev.map((t) => (t.id === tabId ? updater(t) : t)));
  }, []);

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

  const executeYouTubeSearch = useCallback(
    async (tabId: string, query: string) => {
      const trimmed = query.trim() || 'synthwave radio';
      updateTab(tabId, (t) => ({ ...t, loading: true, error: null }));
      try {
        const res = await fetch(`/api/youtube/search?q=${encodeURIComponent(trimmed)}`);
        const data = await res.json();
        if (!res.ok) {
          updateTab(tabId, (t) => ({
            ...t,
            loading: false,
            error: data.error || `Erro HTTP ${res.status} ao buscar no YouTube.`,
            ytResults: [],
          }));
          return;
        }
        updateTab(tabId, (t) => ({
          ...t,
          loading: false,
          error: null,
          ytResults: Array.isArray(data.results) ? data.results : [],
        }));
      } catch (err) {
        updateTab(tabId, (t) => ({
          ...t,
          loading: false,
          error: err instanceof Error ? err.message : 'Falha de rede ao pesquisar no YouTube.',
          ytResults: [],
        }));
      }
    },
    [updateTab]
  );

  const executeWebSearch = useCallback(
    async (tabId: string, query: string) => {
      const trimmed = query.trim();
      if (!trimmed) return;
      updateTab(tabId, (t) => ({ ...t, loading: true, error: null }));
      try {
        const res = await fetch(`/api/web/search?q=${encodeURIComponent(trimmed)}`);
        const data = await res.json();
        if (!res.ok) {
          updateTab(tabId, (t) => ({
            ...t,
            loading: false,
            error: data.error || `Erro HTTP ${res.status} na busca web.`,
            webResults: [],
          }));
          return;
        }
        updateTab(tabId, (t) => ({
          ...t,
          loading: false,
          error: null,
          webResults: Array.isArray(data.results) ? data.results : [],
        }));
      } catch (err) {
        updateTab(tabId, (t) => ({
          ...t,
          loading: false,
          error: err instanceof Error ? err.message : 'Falha de rede na busca web.',
          webResults: [],
        }));
      }
    },
    [updateTab]
  );

  const executeWebFetch = useCallback(
    async (tabId: string, targetUrl: string) => {
      updateTab(tabId, (t) => ({ ...t, loading: true, error: null, readerPage: null }));
      try {
        const res = await fetch(`/api/web/fetch?url=${encodeURIComponent(targetUrl)}`);
        const data = await res.json();
        if (!res.ok) {
          updateTab(tabId, (t) => ({
            ...t,
            loading: false,
            error: data.error || `Não foi possível carregar (${res.status}).`,
            readerPage: null,
            title: getHostnameLabel(targetUrl),
          }));
          return;
        }
        const page = (data.page ?? data) as ReaderPageData;
        updateTab(tabId, (t) => ({
          ...t,
          loading: false,
          error: null,
          readerPage: page,
          title: (page.title || getHostnameLabel(page.finalUrl || targetUrl)).slice(0, 32),
          address: page.finalUrl || targetUrl,
          viewMode: 'reader',
        }));
      } catch (err) {
        updateTab(tabId, (t) => ({
          ...t,
          loading: false,
          error: err instanceof Error ? err.message : 'Falha de rede ao abrir página.',
          readerPage: null,
        }));
      }
    },
    [updateTab]
  );

  useEffect(() => {
    if (bootstrappedRef.current) return;
    bootstrappedRef.current = true;
    void loadDiskVideos();
    void executeYouTubeSearch(initialTabRef.current!.id, 'synthwave radio');
  }, [loadDiskVideos, executeYouTubeSearch]);

  const navigateTab = useCallback(
    (tabId: string, rawInput: string, opts?: { engine?: SearchEngine; record?: boolean }) => {
      const targetTab = tabs.find((t) => t.id === tabId);
      const engine = opts?.engine ?? targetTab?.searchEngine ?? 'web';
      const record = opts?.record ?? true;
      const trimmed = rawInput.trim();

      if (!trimmed || trimmed === 'about:newtab') {
        updateTab(tabId, (t) => {
          const entry: TabHistoryItem = {
            kind: 'newtab',
            value: '',
            url: 'about:newtab',
            title: 'Nova Aba',
          };
          return {
            ...t,
            kind: 'newtab',
            title: 'Nova Aba',
            address: '',
            error: null,
            loading: false,
            activeVideo: null,
            readerPage: null,
            history: record ? [...t.history.slice(0, t.histIdx + 1), entry] : t.history,
            histIdx: record ? t.histIdx + 1 : t.histIdx,
          };
        });
        return;
      }

      const classified = classifyBrowserInput(trimmed, engine);

      if (classified.kind === 'youtube-video') {
        const vid = classified.value;
        const known = targetTab?.ytResults.find((r) => r.id === vid);
        const video: YouTubeSearchResult = known ?? {
          id: vid,
          title: `Vídeo YouTube (${vid})`,
          channel: 'YouTube',
          duration: '',
          views: '',
          thumbnail: `https://i.ytimg.com/vi/${vid}/mqdefault.jpg`,
        };
        const entry: TabHistoryItem = {
          kind: 'youtube-watch',
          value: vid,
          url: classified.displayUrl,
          title: video.title,
        };
        updateTab(tabId, (t) => ({
          ...t,
          kind: 'youtube-watch',
          activeVideo: video,
          address: classified.displayUrl,
          title: video.title.slice(0, 32),
          iframeKey: t.iframeKey + 1,
          error: null,
          loading: false,
          searchEngine: 'youtube',
          history: record ? [...t.history.slice(0, t.histIdx + 1), entry] : t.history,
          histIdx: record ? t.histIdx + 1 : t.histIdx,
        }));
        return;
      }

      if (classified.kind === 'youtube-search') {
        const q = classified.value || 'synthwave radio';
        const title = classified.displayUrl === 'https://www.youtube.com' ? 'YouTube' : `YT: ${q}`;
        const entry: TabHistoryItem = {
          kind: 'youtube-search',
          value: q,
          url: classified.displayUrl,
          title,
        };
        updateTab(tabId, (t) => ({
          ...t,
          kind: 'youtube-search',
          activeVideo: null,
          address: classified.displayUrl,
          title: title.slice(0, 32),
          searchEngine: 'youtube',
          history: record ? [...t.history.slice(0, t.histIdx + 1), entry] : t.history,
          histIdx: record ? t.histIdx + 1 : t.histIdx,
        }));
        void executeYouTubeSearch(tabId, q);
        return;
      }

      if (classified.kind === 'web-search') {
        const q = classified.value;
        const entry: TabHistoryItem = {
          kind: 'web-search',
          value: q,
          url: q,
          title: `Busca: ${q}`,
        };
        updateTab(tabId, (t) => ({
          ...t,
          kind: 'web-search',
          activeVideo: null,
          address: q,
          title: `Busca: ${q}`.slice(0, 32),
          searchEngine: 'web',
          history: record ? [...t.history.slice(0, t.histIdx + 1), entry] : t.history,
          histIdx: record ? t.histIdx + 1 : t.histIdx,
        }));
        void executeWebSearch(tabId, q);
        return;
      }

      // Public/LAN URL
      const targetUrl = classified.value;
      const entry: TabHistoryItem = {
        kind: 'web-page',
        value: targetUrl,
        url: targetUrl,
        title: getHostnameLabel(targetUrl),
      };
      updateTab(tabId, (t) => ({
        ...t,
        kind: 'web-page',
        activeVideo: null,
        address: targetUrl,
        title: getHostnameLabel(targetUrl).slice(0, 32),
        searchEngine: 'web',
        viewMode: 'reader',
        history: record ? [...t.history.slice(0, t.histIdx + 1), entry] : t.history,
        histIdx: record ? t.histIdx + 1 : t.histIdx,
      }));
      void executeWebFetch(tabId, targetUrl);
    },
    [tabs, updateTab, executeYouTubeSearch, executeWebSearch, executeWebFetch]
  );

  const openVideoInTab = (tabId: string, video: YouTubeSearchResult) => {
    const url = `https://www.youtube.com/watch?v=${video.id}`;
    const entry: TabHistoryItem = {
      kind: 'youtube-watch',
      value: video.id,
      url,
      title: video.title,
    };
    updateTab(tabId, (t) => ({
      ...t,
      kind: 'youtube-watch',
      activeVideo: video,
      address: url,
      title: video.title.slice(0, 32),
      iframeKey: t.iframeKey + 1,
      error: null,
      loading: false,
      searchEngine: 'youtube',
      history: [...t.history.slice(0, t.histIdx + 1), entry],
      histIdx: t.histIdx + 1,
    }));
  };

  const goHistory = (tabId: string, delta: number) => {
    const t = tabs.find((x) => x.id === tabId);
    if (!t) return;
    const nextIdx = t.histIdx + delta;
    if (nextIdx < 0 || nextIdx >= t.history.length) return;
    const ent = t.history[nextIdx];
    updateTab(tabId, (cur) => ({ ...cur, histIdx: nextIdx, error: null }));

    if (ent.kind === 'newtab') {
      updateTab(tabId, (cur) => ({
        ...cur,
        kind: 'newtab',
        title: 'Nova Aba',
        address: '',
        activeVideo: null,
        readerPage: null,
        loading: false,
      }));
    } else if (ent.kind === 'youtube-search') {
      updateTab(tabId, (cur) => ({
        ...cur,
        kind: 'youtube-search',
        title: ent.title.slice(0, 32),
        address: ent.url,
        activeVideo: null,
        searchEngine: 'youtube',
      }));
      void executeYouTubeSearch(tabId, ent.value);
    } else if (ent.kind === 'youtube-watch') {
      const found = t.ytResults.find((r) => r.id === ent.value);
      updateTab(tabId, (cur) => ({
        ...cur,
        kind: 'youtube-watch',
        activeVideo: found ?? {
          id: ent.value,
          title: ent.title,
          channel: 'YouTube',
          duration: '',
          views: '',
          thumbnail: `https://i.ytimg.com/vi/${ent.value}/mqdefault.jpg`,
        },
        address: ent.url,
        title: ent.title.slice(0, 32),
        iframeKey: cur.iframeKey + 1,
        searchEngine: 'youtube',
      }));
    } else if (ent.kind === 'web-search') {
      updateTab(tabId, (cur) => ({
        ...cur,
        kind: 'web-search',
        title: ent.title.slice(0, 32),
        address: ent.value,
        activeVideo: null,
        searchEngine: 'web',
      }));
      void executeWebSearch(tabId, ent.value);
    } else if (ent.kind === 'web-page') {
      updateTab(tabId, (cur) => ({
        ...cur,
        kind: 'web-page',
        title: ent.title.slice(0, 32),
        address: ent.url,
        activeVideo: null,
        searchEngine: 'web',
      }));
      void executeWebFetch(tabId, ent.url);
    }
  };

  const handleReload = () => {
    const ent = activeTab.history[activeTab.histIdx];
    if (!ent) return;
    if (activeTab.kind === 'youtube-watch') {
      updateTab(activeTab.id, (t) => ({ ...t, iframeKey: t.iframeKey + 1 }));
    } else if (activeTab.kind === 'youtube-search') {
      void executeYouTubeSearch(activeTab.id, ent.value || 'synthwave radio');
    } else if (activeTab.kind === 'web-search') {
      void executeWebSearch(activeTab.id, ent.value);
    } else if (activeTab.kind === 'web-page') {
      if (activeTab.viewMode === 'iframe') {
        updateTab(activeTab.id, (t) => ({ ...t, iframeKey: t.iframeKey + 1 }));
      } else {
        void executeWebFetch(activeTab.id, ent.value || activeTab.address);
      }
    }
  };

  const addNewTab = () => {
    const fresh = createTab();
    setTabs((prev) => [...prev, fresh]);
    setActiveTabId(fresh.id);
  };

  const closeTab = (tabId: string) => {
    setTabs((prev) => {
      if (prev.length === 1) {
        const replacement = createTab();
        setActiveTabId(replacement.id);
        return [replacement];
      }
      const idx = prev.findIndex((t) => t.id === tabId);
      const next = prev.filter((t) => t.id !== tabId);
      if (activeTabId === tabId) {
        const pick = next[Math.max(0, idx - 1)] ?? next[0];
        setActiveTabId(pick.id);
      }
      return next;
    });
  };

  const currentBookmarkUrl = activeTab.history[activeTab.histIdx]?.url || activeTab.address;
  const isBookmarkable = /^https?:\/\//i.test(currentBookmarkUrl);
  const isBookmarked =
    isBookmarkable && bookmarks.some((b) => b.url.toLowerCase() === currentBookmarkUrl.toLowerCase());

  const toggleBookmark = () => {
    if (!isBookmarkable) return;
    if (isBookmarked) {
      setBookmarks((prev) => prev.filter((b) => b.url.toLowerCase() !== currentBookmarkUrl.toLowerCase()));
    } else {
      setBookmarks((prev) => [
        ...prev,
        {
          id: `bm-${Date.now()}`,
          title: (activeTab.title || getHostnameLabel(currentBookmarkUrl)).slice(0, 26),
          url: currentBookmarkUrl,
        },
      ]);
    }
  };

  const removeBookmark = (id: string) => {
    setBookmarks((prev) => prev.filter((b) => b.id !== id));
  };

  // FAT32 video bridge handlers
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

  const embedUrl =
    activeTab.kind === 'youtube-watch' && activeTab.activeVideo
      ? buildYouTubeEmbedUrl(activeTab.activeVideo.id, true)
      : '';

  return (
    <div className="grid grid-cols-1 xl:grid-cols-[1fr_340px] gap-6 items-start">
      {/* Main Multi-Tab Web Browser */}
      <section className="flex flex-col bg-[#121721] border border-[#1e2633] rounded-xl overflow-hidden min-w-0">
        {/* Tab Strip */}
        <div
          className="flex items-center gap-1 px-2 pt-2 bg-[#0b0e14] border-b border-[#1e2633] overflow-x-auto"
          role="tablist"
          aria-label="Abas do navegador"
        >
          {tabs.map((tab) => {
            const isActive = tab.id === activeTab.id;
            const isYt = tab.kind === 'youtube-search' || tab.kind === 'youtube-watch';
            return (
              <div
                key={tab.id}
                role="tab"
                aria-selected={isActive}
                className={`group flex items-center gap-2 min-w-[130px] max-w-[200px] px-3 py-1.5 rounded-t-lg text-xs border-x border-t transition-colors shrink-0 ${
                  isActive
                    ? 'bg-[#0f141d] border-[#1e2633] text-[#e6edf3]'
                    : 'bg-transparent border-transparent text-[#94a3b8] hover:text-[#e6edf3] hover:bg-[#121721]'
                }`}
              >
                <button
                  type="button"
                  onClick={() => setActiveTabId(tab.id)}
                  className="flex items-center gap-1.5 min-w-0 flex-1 text-left cursor-pointer"
                >
                  {tab.loading ? (
                    <Loader2 className="w-3 h-3 animate-spin text-[#60a5fa] shrink-0" />
                  ) : isYt ? (
                    <Play className="w-3 h-3 text-[#ef4444] shrink-0" />
                  ) : (
                    <Globe className="w-3 h-3 text-[#60a5fa] shrink-0" />
                  )}
                  <span className="truncate font-medium">{tab.title}</span>
                </button>
                <button
                  type="button"
                  onClick={() => closeTab(tab.id)}
                  aria-label={`Fechar aba ${tab.title}`}
                  className="p-0.5 rounded hover:bg-[#243044] text-[#64748b] hover:text-[#e6edf3] cursor-pointer"
                >
                  <X className="w-3 h-3" />
                </button>
              </div>
            );
          })}
          <button
            type="button"
            onClick={addNewTab}
            aria-label="Nova aba"
            title="Nova aba"
            className="p-1.5 mb-0.5 rounded-md text-[#94a3b8] hover:text-[#e6edf3] hover:bg-[#1a2230] shrink-0 cursor-pointer"
          >
            <Plus className="w-4 h-4" />
          </button>
        </div>

        {/* Navigation Toolbar */}
        <div className="flex flex-wrap items-center gap-2 px-3 py-2.5 bg-[#0f141d] border-b border-[#1e2633]">
          <div className="flex items-center gap-1">
            <button
              type="button"
              onClick={() => goHistory(activeTab.id, -1)}
              disabled={activeTab.histIdx <= 0}
              aria-label="Voltar"
              className="p-1.5 rounded-md text-[#94a3b8] hover:text-[#e6edf3] hover:bg-[#1a2230] disabled:opacity-35 cursor-pointer"
            >
              <ArrowLeft className="w-4 h-4" />
            </button>
            <button
              type="button"
              onClick={() => goHistory(activeTab.id, 1)}
              disabled={activeTab.histIdx >= activeTab.history.length - 1}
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
              onClick={() => navigateTab(activeTab.id, 'about:newtab')}
              aria-label="Nova Aba"
              className="p-1.5 rounded-md text-[#94a3b8] hover:text-[#e6edf3] hover:bg-[#1a2230] cursor-pointer"
            >
              <Home className="w-4 h-4" />
            </button>
          </div>

          <form
            className="flex-1 min-w-[240px] flex items-center gap-2"
            onSubmit={(e) => {
              e.preventDefault();
              navigateTab(activeTab.id, activeTab.address);
            }}
          >
            <div className="flex-1 flex items-center gap-2 pl-2 pr-2 py-1 rounded-lg bg-[#0b0e14] border border-[#1e2633] focus-within:border-[#3b82f6]">
              <button
                type="button"
                onClick={() =>
                  updateTab(activeTab.id, (t) => ({
                    ...t,
                    searchEngine: t.searchEngine === 'web' ? 'youtube' : 'web',
                  }))
                }
                aria-label="Alternar motor de busca"
                title={
                  activeTab.searchEngine === 'youtube'
                    ? 'Busca padrão: YouTube (clique para Web)'
                    : 'Busca padrão: Web (clique para YouTube)'
                }
                className={`px-2 py-0.5 text-[10px] font-semibold rounded cursor-pointer shrink-0 transition-colors ${
                  activeTab.searchEngine === 'youtube'
                    ? 'bg-[#dc2626]/20 text-[#fca5a5] hover:bg-[#dc2626]/30'
                    : 'bg-[#2563eb]/20 text-[#93c5fd] hover:bg-[#2563eb]/30'
                }`}
              >
                {activeTab.searchEngine === 'youtube' ? 'YT' : 'WEB'}
              </button>
              <Search className="w-3.5 h-3.5 text-[#64748b] shrink-0" />
              <input
                type="text"
                value={activeTab.address}
                onChange={(e) =>
                  updateTab(activeTab.id, (t) => ({ ...t, address: e.target.value }))
                }
                placeholder="Digite um endereço (wikipedia.org, youtube.com) ou pesquise..."
                aria-label="Barra de endereço ou pesquisa"
                className="w-full bg-transparent text-xs text-[#e6edf3] placeholder:text-[#64748b] focus:outline-none py-0.5"
              />
              {isBookmarkable && (
                <button
                  type="button"
                  onClick={toggleBookmark}
                  aria-label={isBookmarked ? 'Remover dos favoritos' : 'Adicionar aos favoritos'}
                  className="p-1 rounded text-[#94a3b8] hover:text-[#facc15] cursor-pointer shrink-0"
                >
                  <Star
                    className={`w-3.5 h-3.5 ${isBookmarked ? 'fill-[#facc15] text-[#facc15]' : ''}`}
                  />
                </button>
              )}
            </div>
            <button
              type="submit"
              className="px-3.5 py-1.5 text-xs font-medium rounded-lg bg-[#2563eb] text-white hover:bg-[#1d4ed8] transition-colors whitespace-nowrap shrink-0 cursor-pointer"
            >
              Ir
            </button>
          </form>
        </div>

        {/* Bookmarks Bar */}
        <div className="flex flex-wrap items-center gap-1.5 px-3 py-1.5 border-b border-[#1e2633] bg-[#121721]">
          <Bookmark className="w-3 h-3 text-[#64748b] mr-0.5 shrink-0" />
          {bookmarks.map((bm) => (
            <div
              key={bm.id}
              className="group inline-flex items-center rounded-md bg-[#1a2230] hover:bg-[#243044] transition-colors"
            >
              <button
                type="button"
                onClick={() => navigateTab(activeTab.id, bm.url)}
                className="px-2 py-1 text-[11px] text-[#cbd5e1] hover:text-white cursor-pointer"
              >
                {bm.title}
              </button>
              <button
                type="button"
                onClick={() => removeBookmark(bm.id)}
                aria-label={`Remover favorito ${bm.title}`}
                className="pr-1.5 py-1 text-[#64748b] hover:text-[#f87171] opacity-0 group-hover:opacity-100 focus:opacity-100 transition-opacity cursor-pointer"
              >
                <X className="w-2.5 h-2.5" />
              </button>
            </div>
          ))}
        </div>

        {/* Active Tab Viewport */}
        {activeTab.kind === 'newtab' && (
          <div className="p-6 md:p-8 flex flex-col gap-6">
            <div className="flex flex-col gap-2 max-w-xl">
              <h2 className="text-lg font-semibold text-[#e6edf3]">Navegador Aether Web & YouTube</h2>
              <p className="text-xs text-[#94a3b8] leading-relaxed">
                Navegue por sites públicos em modo leitura seguro ou quadro live, pesquise na web,
                gerencie abas e favoritos e assista YouTube em alta definição. Sites com bloqueio de
                iframe ou LAN local podem ser abertos direto em nova janela do seu navegador.
              </p>
            </div>

            <div className="grid grid-cols-1 sm:grid-cols-2 lg:grid-cols-3 gap-3">
              {bookmarks.map((bm) => (
                <button
                  key={bm.id}
                  type="button"
                  onClick={() => navigateTab(activeTab.id, bm.url)}
                  className="p-3.5 rounded-lg bg-[#0f141d] border border-[#1e2633] hover:border-[#3b82f6] text-left flex flex-col gap-1 transition-colors cursor-pointer"
                >
                  <span className="text-xs font-semibold text-[#e6edf3]">{bm.title}</span>
                  <span className="text-[11px] font-mono text-[#64748b] truncate">
                    {getHostnameLabel(bm.url)}
                  </span>
                </button>
              ))}
            </div>

            <div className="grid grid-cols-1 md:grid-cols-2 gap-4 pt-2 border-t border-[#1e2633]">
              <div className="flex flex-col gap-2">
                <h3 className="text-xs font-semibold text-[#cbd5e1] uppercase tracking-wide">
                  Atalhos YouTube
                </h3>
                <div className="flex flex-wrap gap-2">
                  {STARTER_YT_TOPICS.map((topic) => (
                    <button
                      key={topic}
                      type="button"
                      onClick={() => navigateTab(activeTab.id, topic, { engine: 'youtube' })}
                      className="px-2.5 py-1 text-[11px] rounded-md bg-[#dc2626]/15 border border-[#dc2626]/30 text-[#fca5a5] hover:bg-[#dc2626]/25 cursor-pointer"
                    >
                      {topic}
                    </button>
                  ))}
                </div>
              </div>
              <div className="flex flex-col gap-2">
                <h3 className="text-xs font-semibold text-[#cbd5e1] uppercase tracking-wide">
                  Pesquisas rápidas na Web
                </h3>
                <div className="flex flex-wrap gap-2">
                  {STARTER_WEB_TOPICS.map((topic) => (
                    <button
                      key={topic}
                      type="button"
                      onClick={() => navigateTab(activeTab.id, topic, { engine: 'web' })}
                      className="px-2.5 py-1 text-[11px] rounded-md bg-[#1a2230] border border-[#2a3446] text-[#cbd5e1] hover:bg-[#243044] cursor-pointer"
                    >
                      {topic}
                    </button>
                  ))}
                </div>
              </div>
            </div>
          </div>
        )}

        {/* YouTube Player */}
        {activeTab.kind === 'youtube-watch' && activeTab.activeVideo && embedUrl && (
          <div className="bg-[#05070a] border-b border-[#1e2633]">
            <div className="aspect-video w-full max-h-[62vh] bg-black">
              <iframe
                key={activeTab.iframeKey}
                src={embedUrl}
                title={activeTab.activeVideo.title}
                className="w-full h-full border-0"
                allow="accelerometer; autoplay; clipboard-write; encrypted-media; gyroscope; picture-in-picture; fullscreen"
                referrerPolicy="strict-origin-when-cross-origin"
                allowFullScreen
                data-testid="youtube-embed-iframe"
              />
            </div>
            <div className="flex flex-wrap items-center justify-between gap-3 px-4 py-3 bg-[#0f141d]">
              <div className="min-w-0">
                <h2 className="text-sm font-semibold text-[#e6edf3] truncate">
                  {activeTab.activeVideo.title}
                </h2>
                <p className="text-xs text-[#94a3b8]">
                  {activeTab.activeVideo.channel}
                  {activeTab.activeVideo.views ? ` · ${activeTab.activeVideo.views}` : ''}
                </p>
              </div>
              <div className="flex items-center gap-2">
                <a
                  href={`https://www.youtube.com/watch?v=${activeTab.activeVideo.id}`}
                  target="_blank"
                  rel="noopener noreferrer"
                  className="inline-flex items-center gap-1.5 px-3 py-1.5 text-xs font-medium rounded-md border border-[#1e2633] text-[#cbd5e1] hover:bg-[#1a2230]"
                >
                  <ExternalLink className="w-3.5 h-3.5" />
                  Abrir no YouTube
                </a>
                <button
                  type="button"
                  onClick={() => navigateTab(activeTab.id, 'https://www.youtube.com', { engine: 'youtube' })}
                  className="px-3 py-1.5 text-xs font-medium rounded-md border border-[#1e2633] text-[#cbd5e1] hover:bg-[#1a2230] cursor-pointer"
                >
                  Fechar player
                </button>
              </div>
            </div>
          </div>
        )}

        {/* YouTube Search Grid */}
        {(activeTab.kind === 'youtube-search' || activeTab.kind === 'youtube-watch') && (
          <div className="p-4 flex flex-col gap-3">
            <div className="flex flex-wrap items-center justify-between gap-2">
              <h2 className="text-sm font-semibold text-[#e6edf3]">
                {activeTab.kind === 'youtube-watch' ? 'Mais resultados' : 'Vídeos do YouTube'}
              </h2>
              <div className="flex flex-wrap items-center gap-1.5">
                {STARTER_YT_TOPICS.map((topic) => (
                  <button
                    key={topic}
                    type="button"
                    onClick={() => navigateTab(activeTab.id, topic, { engine: 'youtube' })}
                    className="px-2 py-0.5 text-[10px] rounded bg-[#1a2230] text-[#cbd5e1] hover:bg-[#243044] cursor-pointer"
                  >
                    {topic}
                  </button>
                ))}
                {activeTab.loading && (
                  <span className="inline-flex items-center gap-1.5 text-xs text-[#94a3b8] ml-1">
                    <Loader2 className="w-3.5 h-3.5 animate-spin" />
                    Buscando...
                  </span>
                )}
              </div>
            </div>

            {activeTab.error && (
              <div className="px-3.5 py-2.5 rounded-lg bg-[#450a0a]/50 border border-[#7f1d1d]/60 text-xs text-[#fca5a5]">
                {activeTab.error} Você ainda pode colar um link direto do YouTube acima.
              </div>
            )}

            {!activeTab.loading && activeTab.ytResults.length === 0 && !activeTab.error && (
              <p className="text-xs text-[#94a3b8] py-8 text-center">
                Nenhum vídeo encontrado. Tente outra busca ou cole um link do YouTube acima.
              </p>
            )}

            <div className="grid grid-cols-1 sm:grid-cols-2 lg:grid-cols-3 gap-3">
              {activeTab.ytResults.map((vid) => {
                const isSelected = activeTab.activeVideo?.id === vid.id;
                return (
                  <button
                    key={vid.id}
                    type="button"
                    onClick={() => openVideoInTab(activeTab.id, vid)}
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
        )}

        {/* Web Search Results */}
        {activeTab.kind === 'web-search' && (
          <div className="p-4 flex flex-col gap-3">
            <div className="flex items-center justify-between gap-2">
              <h2 className="text-sm font-semibold text-[#e6edf3]">Resultados da Web</h2>
              {activeTab.loading && (
                <span className="inline-flex items-center gap-1.5 text-xs text-[#94a3b8]">
                  <Loader2 className="w-3.5 h-3.5 animate-spin" />
                  Pesquisando...
                </span>
              )}
            </div>

            {activeTab.error && (
              <div className="px-3.5 py-2.5 rounded-lg bg-[#450a0a]/50 border border-[#7f1d1d]/60 text-xs text-[#fca5a5]">
                {activeTab.error}
              </div>
            )}

            {!activeTab.loading && activeTab.webResults.length === 0 && !activeTab.error && (
              <p className="text-xs text-[#94a3b8] py-8 text-center">
                Nenhum resultado encontrado na busca web. Tente digitar um endereço direto (ex.: wikipedia.org).
              </p>
            )}

            <div className="flex flex-col gap-2.5">
              {activeTab.webResults.map((item) => (
                <div
                  key={item.url}
                  className="p-3.5 rounded-lg bg-[#0f141d] border border-[#1e2633] hover:border-[#3b82f6] transition-colors flex flex-col gap-1"
                >
                  <div className="flex items-center justify-between gap-2">
                    <span className="text-[11px] font-mono text-[#60a5fa] truncate">
                      {item.domain || getHostnameLabel(item.url)}
                    </span>
                    <a
                      href={item.url}
                      target="_blank"
                      rel="noopener noreferrer"
                      className="text-[11px] text-[#94a3b8] hover:text-[#e6edf3] inline-flex items-center gap-1 shrink-0"
                    >
                      Abrir fora
                      <ExternalLink className="w-3 h-3" />
                    </a>
                  </div>
                  <button
                    type="button"
                    onClick={() => navigateTab(activeTab.id, item.url)}
                    className="text-left text-sm font-semibold text-[#e6edf3] hover:text-[#93c5fd] cursor-pointer"
                  >
                    {item.title}
                  </button>
                  {item.snippet && (
                    <p className="text-xs text-[#94a3b8] leading-relaxed">{item.snippet}</p>
                  )}
                </div>
              ))}
            </div>
          </div>
        )}

        {/* Web Page Reader / Live Iframe */}
        {activeTab.kind === 'web-page' && (
          <div className="flex flex-col">
            <div className="flex flex-wrap items-center justify-between gap-2 px-4 py-2 bg-[#0f141d] border-b border-[#1e2633]">
              <div className="flex items-center gap-1.5">
                <button
                  type="button"
                  onClick={() => updateTab(activeTab.id, (t) => ({ ...t, viewMode: 'reader' }))}
                  className={`px-2.5 py-1 text-[11px] font-medium rounded-md cursor-pointer ${
                    activeTab.viewMode === 'reader'
                      ? 'bg-[#2563eb] text-white'
                      : 'bg-[#1a2230] text-[#cbd5e1] hover:bg-[#243044]'
                  }`}
                >
                  Modo Leitura
                </button>
                <button
                  type="button"
                  onClick={() => updateTab(activeTab.id, (t) => ({ ...t, viewMode: 'iframe' }))}
                  className={`px-2.5 py-1 text-[11px] font-medium rounded-md cursor-pointer ${
                    activeTab.viewMode === 'iframe'
                      ? 'bg-[#2563eb] text-white'
                      : 'bg-[#1a2230] text-[#cbd5e1] hover:bg-[#243044]'
                  }`}
                >
                  Quadro Live (iframe)
                </button>
              </div>
              {/^https?:\/\//i.test(activeTab.address) && (
                <a
                  href={activeTab.address}
                  target="_blank"
                  rel="noopener noreferrer"
                  className="inline-flex items-center gap-1.5 px-2.5 py-1 text-[11px] font-medium rounded-md border border-[#1e2633] text-[#cbd5e1] hover:bg-[#1a2230]"
                >
                  Abrir site original
                  <ExternalLink className="w-3 h-3" />
                </a>
              )}
            </div>

            {activeTab.viewMode === 'iframe' && /^https?:\/\//i.test(activeTab.address) ? (
              <div className="flex flex-col">
                {activeTab.readerPage?.xFrameBlocked && (
                  <div className="px-4 py-2 bg-[#422006]/60 border-b border-[#713f12]/70 text-xs text-[#fde68a]">
                    Este site envia cabeçalhos de segurança (X-Frame-Options/CSP) que impedem
                    exibição em iframe. Use o <strong>Modo Leitura</strong> ou clique em{' '}
                    <strong>Abrir site original</strong>.
                  </div>
                )}
                <iframe
                  key={activeTab.iframeKey}
                  src={activeTab.address}
                  title={activeTab.title}
                  className="w-full h-[64vh] bg-white border-0"
                  referrerPolicy="strict-origin-when-cross-origin"
                  sandbox="allow-scripts allow-forms allow-popups"
                />
              </div>
            ) : (
              <div className="p-5 flex flex-col gap-4 max-h-[68vh] overflow-y-auto">
                {activeTab.loading && (
                  <div className="flex items-center gap-2 text-xs text-[#94a3b8] py-6">
                    <Loader2 className="w-4 h-4 animate-spin" />
                    Carregando página...
                  </div>
                )}

                {activeTab.error && (
                  <div className="p-4 rounded-lg bg-[#450a0a]/40 border border-[#7f1d1d]/60 flex flex-col gap-2 text-xs text-[#fca5a5]">
                    <p>{activeTab.error}</p>
                    {/^https?:\/\//i.test(activeTab.address) && (
                      <a
                        href={activeTab.address}
                        target="_blank"
                        rel="noopener noreferrer"
                        className="inline-flex items-center gap-1.5 w-fit px-3 py-1.5 rounded-md bg-[#1a2230] text-[#e6edf3] hover:bg-[#243044]"
                      >
                        Abrir diretamente no navegador
                        <ExternalLink className="w-3.5 h-3.5" />
                      </a>
                    )}
                  </div>
                )}

                {!activeTab.loading && activeTab.readerPage && (
                  <>
                    <div className="flex flex-col gap-1.5 pb-3 border-b border-[#1e2633]">
                      <h2 className="text-lg font-semibold text-[#e6edf3] leading-snug">
                        {activeTab.readerPage.title}
                      </h2>
                      <p className="text-[11px] font-mono text-[#64748b] truncate">
                        {activeTab.readerPage.finalUrl} · HTTP {activeTab.readerPage.status}
                        {activeTab.readerPage.xFrameBlocked ? ' · iframe bloqueado pelo site' : ''}
                      </p>
                      {activeTab.readerPage.description && (
                        <p className="text-xs text-[#94a3b8] leading-relaxed">
                          {activeTab.readerPage.description}
                        </p>
                      )}
                    </div>

                    {activeTab.readerPage.images.length > 0 && (
                      <div className="grid grid-cols-2 sm:grid-cols-4 gap-2">
                        {activeTab.readerPage.images.slice(0, 4).map((img) => (
                          <img
                            key={img}
                            src={img}
                            alt=""
                            loading="lazy"
                            className="w-full h-24 object-cover rounded-lg bg-[#0b0e14] border border-[#1e2633]"
                          />
                        ))}
                      </div>
                    )}

                    <div className="flex flex-col gap-2.5 text-[13px] leading-relaxed text-[#cbd5e1]">
                      {activeTab.readerPage.blocks.length === 0 ? (
                        <p className="text-xs text-[#94a3b8]">
                          Página muito dinâmica (JavaScript/SPA) com pouco texto estático. Experimente{' '}
                          <strong>Quadro Live (iframe)</strong> ou <strong>Abrir site original</strong>.
                        </p>
                      ) : (
                        activeTab.readerPage.blocks.map((blk, i) => {
                          if (blk.kind === 'h1') {
                            return (
                              <h3 key={i} className="text-base font-semibold text-[#e6edf3] pt-2">
                                {blk.text}
                              </h3>
                            );
                          }
                          if (blk.kind === 'h2' || blk.kind === 'h3') {
                            return (
                              <h4 key={i} className="text-sm font-semibold text-[#e6edf3] pt-1">
                                {blk.text}
                              </h4>
                            );
                          }
                          if (blk.kind === 'quote') {
                            return (
                              <blockquote
                                key={i}
                                className="pl-3 border-l-2 border-[#3b82f6] text-[#94a3b8] italic text-xs"
                              >
                                {blk.text}
                              </blockquote>
                            );
                          }
                          if (blk.kind === 'li') {
                            return (
                              <p key={i} className="pl-4 text-xs text-[#cbd5e1]">
                                • {blk.text}
                              </p>
                            );
                          }
                          return (
                            <p key={i} className="text-xs text-[#cbd5e1]">
                              {blk.text}
                            </p>
                          );
                        })
                      )}
                    </div>

                    {activeTab.readerPage.links.length > 0 && (
                      <div className="pt-3 border-t border-[#1e2633] flex flex-col gap-2">
                        <h3 className="text-xs font-semibold text-[#94a3b8] uppercase tracking-wide">
                          Links da página
                        </h3>
                        <div className="flex flex-wrap gap-1.5">
                          {activeTab.readerPage.links.slice(0, 24).map((lnk) => (
                            <button
                              key={lnk.href}
                              type="button"
                              onClick={() => navigateTab(activeTab.id, lnk.href)}
                              title={lnk.href}
                              className="px-2.5 py-1 text-[11px] rounded-md bg-[#1a2230] text-[#93c5fd] hover:bg-[#243044] hover:text-white transition-colors truncate max-w-[260px] cursor-pointer"
                            >
                              {lnk.label}
                            </button>
                          ))}
                        </div>
                      </div>
                    )}
                  </>
                )}
              </div>
            )}
          </div>
        )}
      </section>

      {/* Right Rail: FAT32 Video Bridge for Aether-x86 OS */}
      <aside className="flex flex-col divide-y divide-[#1e2633] bg-[#121721] border border-[#1e2633] rounded-xl">
        <div className="p-5 flex flex-col gap-2">
          <h2 className="text-sm font-semibold text-[#e6edf3]">Ponte YouTube → Aether-x86</h2>
          <p className="text-xs text-[#94a3b8] leading-relaxed">
            No Studio você usa navegador completo com abas, favoritos e YouTube HD (64-bit). No OS
            bare-metal (boot 32-bit compatível com v86 + pronto para CPU 64-bit/ELF64 e UEFI64), os
            vídeos são convertidos para <span className="font-mono text-[#e6edf3]">.AEV1</span>{' '}
            (128×72) no disco FAT32.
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
                      target="_blank"
                      rel="noopener noreferrer"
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
