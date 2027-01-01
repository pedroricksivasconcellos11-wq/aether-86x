import { useEffect, useMemo, useRef, useState } from 'react';
import {
  ChevronDown,
  ChevronRight,
  Download,
  FileCode2,
  Play,
  RotateCcw,
  Save,
  Search,
  X,
} from 'lucide-react';
import type { FileCategory, SearchMatch, SourceFileMeta } from '../types';
import { formatBytes } from '../utils/aether';
import { DownloadHelperBanner, type ActiveDownloadTarget } from './DownloadHelperBanner';

interface SourceStudioViewProps {
  files: SourceFileMeta[];
  selectedFile: string;
  onSelectFile: (name: string) => void;
  onBuildAndBoot: () => void;
  isBuilding: boolean;
}

const CATEGORY_ORDER: FileCategory[] = [
  'Boot & Núcleo',
  'Interface & Apps',
  'Drivers',
  'Rede & TLS',
  'Armazenamento',
  'Build',
];

export function SourceStudioView({
  files,
  selectedFile,
  onSelectFile,
  onBuildAndBoot,
  isBuilding,
}: SourceStudioViewProps) {
  const [content, setContent] = useState('');
  const [originalContent, setOriginalContent] = useState('');
  const [loadingFile, setLoadingFile] = useState(false);
  const [saving, setSaving] = useState(false);
  const [saveFeedback, setSaveFeedback] = useState<string | null>(null);
  const [fileError, setFileError] = useState<string | null>(null);
  const [dlTarget, setDlTarget] = useState<ActiveDownloadTarget | null>(null);

  const [collapsed, setCollapsed] = useState<Record<string, boolean>>({});
  const [query, setQuery] = useState('');
  const [searchResults, setSearchResults] = useState<SearchMatch[] | null>(null);
  const [searching, setSearching] = useState(false);

  const textareaRef = useRef<HTMLTextAreaElement | null>(null);
  const gutterRef = useRef<HTMLDivElement | null>(null);

  const isDirty = content !== originalContent;

  const grouped = useMemo(() => {
    const map = new Map<FileCategory, SourceFileMeta[]>();
    for (const cat of CATEGORY_ORDER) map.set(cat, []);
    for (const f of files) {
      const bucket = map.get(f.category) ?? [];
      bucket.push(f);
      map.set(f.category, bucket);
    }
    return map;
  }, [files]);

  useEffect(() => {
    let cancelled = false;
    if (!selectedFile) return;

    async function load() {
      setLoadingFile(true);
      setFileError(null);
      setSaveFeedback(null);
      try {
        const res = await fetch(`/api/file?name=${encodeURIComponent(selectedFile)}`);
        if (!res.ok) {
          const body = await res.json().catch(() => ({}));
          throw new Error(body.error || 'Falha ao carregar arquivo');
        }
        const data = await res.json();
        if (cancelled) return;
        setContent(data.content);
        setOriginalContent(data.content);
      } catch (err) {
        if (cancelled) return;
        setFileError(err instanceof Error ? err.message : String(err));
      } finally {
        if (!cancelled) setLoadingFile(false);
      }
    }

    void load();
    return () => {
      cancelled = true;
    };
  }, [selectedFile]);

  useEffect(() => {
    const trimmed = query.trim();
    if (trimmed.length < 2) {
      setSearchResults(null);
      setSearching(false);
      return;
    }

    const handle = window.setTimeout(async () => {
      setSearching(true);
      try {
        const res = await fetch(`/api/search?q=${encodeURIComponent(trimmed)}`);
        const data = await res.json();
        setSearchResults(Array.isArray(data.matches) ? data.matches : []);
      } catch {
        setSearchResults([]);
      } finally {
        setSearching(false);
      }
    }, 220);

    return () => window.clearTimeout(handle);
  }, [query]);

  const handleSave = async () => {
    if (!selectedFile || !isDirty || saving) return;
    setSaving(true);
    setSaveFeedback(null);
    setFileError(null);
    try {
      const res = await fetch('/api/file', {
        method: 'PUT',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ name: selectedFile, content }),
      });
      if (!res.ok) {
        const body = await res.json().catch(() => ({}));
        throw new Error(body.error || 'Falha ao salvar arquivo');
      }
      setOriginalContent(content);
      setSaveFeedback('Salvo');
      window.setTimeout(() => setSaveFeedback(null), 2200);
    } catch (err) {
      setFileError(err instanceof Error ? err.message : String(err));
    } finally {
      setSaving(false);
    }
  };

  const handleKeyDown = (e: React.KeyboardEvent<HTMLTextAreaElement>) => {
    if ((e.metaKey || e.ctrlKey) && e.key.toLowerCase() === 's') {
      e.preventDefault();
      void handleSave();
      return;
    }
    if (e.key === 'Tab') {
      e.preventDefault();
      const el = e.currentTarget;
      const start = el.selectionStart;
      const end = el.selectionEnd;
      const next = content.slice(0, start) + '    ' + content.slice(end);
      setContent(next);
      window.requestAnimationFrame(() => {
        el.selectionStart = el.selectionEnd = start + 4;
      });
    }
  };

  const handleScroll = () => {
    if (textareaRef.current && gutterRef.current) {
      gutterRef.current.scrollTop = textareaRef.current.scrollTop;
    }
  };

  const lineCount = useMemo(() => {
    if (content.length === 0) return 1;
    let count = 1;
    for (let i = 0; i < content.length; i++) {
      if (content.charCodeAt(i) === 10) count++;
    }
    return count;
  }, [content]);

  const activeMeta = files.find((f) => f.name === selectedFile);

  const toggleCategory = (cat: string) => {
    setCollapsed((prev) => ({ ...prev, [cat]: !prev[cat] }));
  };

  return (
    <div className="grid grid-cols-1 lg:grid-cols-[280px_1fr] gap-4 items-stretch min-h-[640px] h-[calc(100vh-148px)]">
      {/* File Explorer + Search */}
      <aside className="flex flex-col bg-[#121721] border border-[#1e2633] rounded-xl overflow-hidden min-h-0">
        <div className="p-3 border-b border-[#1e2633]">
          <div className="relative">
            <Search className="w-3.5 h-3.5 text-[#64748b] absolute left-2.5 top-1/2 -translate-y-1/2 pointer-events-none" />
            <input
              type="text"
              value={query}
              onChange={(e) => setQuery(e.target.value)}
              placeholder="Buscar no código..."
              aria-label="Buscar no código-fonte"
              className="w-full pl-8 pr-7 py-1.5 text-xs bg-[#0b0e14] border border-[#1e2633] rounded-md text-[#e6edf3] placeholder-[#64748b] focus:outline-none focus:border-[#3b82f6]"
            />
            {query && (
              <button
                type="button"
                onClick={() => setQuery('')}
                aria-label="Limpar busca"
                className="absolute right-2 top-1/2 -translate-y-1/2 text-[#64748b] hover:text-[#e6edf3] cursor-pointer"
              >
                <X className="w-3.5 h-3.5" />
              </button>
            )}
          </div>
        </div>

        <div className="flex-1 overflow-y-auto p-2">
          {searchResults !== null ? (
            <div className="flex flex-col gap-1">
              <div className="px-2 py-1 text-xs text-[#94a3b8]">
                {searching
                  ? 'Buscando...'
                  : `${searchResults.length} resultado${searchResults.length === 1 ? '' : 's'}`}
              </div>
              {searchResults.length === 0 && !searching && (
                <p className="px-2 py-4 text-xs text-[#64748b]">Nenhuma ocorrência encontrada.</p>
              )}
              {searchResults.map((m, idx) => (
                <button
                  key={`${m.file}-${m.line}-${idx}`}
                  type="button"
                  onClick={() => {
                    onSelectFile(m.file);
                    setQuery('');
                  }}
                  className="w-full text-left px-2 py-1.5 rounded-md hover:bg-[#1a2230] transition-colors cursor-pointer"
                >
                  <div className="flex items-center justify-between gap-2 text-xs">
                    <span className="font-mono text-[#e6edf3] truncate">{m.file}</span>
                    <span className="font-mono tabular-nums text-[#64748b] shrink-0">:{m.line}</span>
                  </div>
                  <p className="font-mono text-[11px] text-[#94a3b8] truncate mt-0.5">{m.text}</p>
                </button>
              ))}
            </div>
          ) : (
            <div className="flex flex-col gap-1">
              {CATEGORY_ORDER.map((cat) => {
                const list = grouped.get(cat) ?? [];
                if (list.length === 0) return null;
                const isClosed = Boolean(collapsed[cat]);
                return (
                  <div key={cat} className="flex flex-col">
                    <button
                      type="button"
                      onClick={() => toggleCategory(cat)}
                      className="flex items-center justify-between px-2 py-1.5 text-xs font-medium text-[#94a3b8] hover:text-[#e6edf3] rounded-md cursor-pointer"
                    >
                      <span className="flex items-center gap-1.5">
                        {isClosed ? (
                          <ChevronRight className="w-3.5 h-3.5" />
                        ) : (
                          <ChevronDown className="w-3.5 h-3.5" />
                        )}
                        {cat}
                      </span>
                      <span className="font-mono tabular-nums text-[11px] text-[#64748b]">
                        {list.length}
                      </span>
                    </button>
                    {!isClosed && (
                      <div className="flex flex-col pl-2">
                        {list.map((f) => {
                          const active = f.name === selectedFile;
                          return (
                            <button
                              key={f.name}
                              type="button"
                              onClick={() => onSelectFile(f.name)}
                              className={`flex items-center justify-between gap-2 px-2 py-1.5 text-xs rounded-md transition-colors cursor-pointer ${
                                active
                                  ? 'bg-[#1e293b] text-white font-medium'
                                  : 'text-[#cbd5e1] hover:bg-[#1a2230]'
                              }`}
                            >
                              <span className="flex items-center gap-1.5 min-w-0">
                                <FileCode2 className="w-3.5 h-3.5 text-[#64748b] shrink-0" />
                                <span className="font-mono truncate">{f.name}</span>
                              </span>
                              <span className="font-mono tabular-nums text-[11px] text-[#64748b] shrink-0">
                                {f.lines}
                              </span>
                            </button>
                          );
                        })}
                      </div>
                    )}
                  </div>
                );
              })}
            </div>
          )}
        </div>

        <div className="p-3 border-t border-[#1e2633] space-y-2">
          <DownloadHelperBanner
            compact
            target={dlTarget}
            onDismiss={() => setDlTarget(null)}
          />
          <a
            href="/api/source/download"
            target="_blank"
            rel="noopener noreferrer"
            onClick={() =>
              setDlTarget({
                url: '/api/source/download',
                fileName: 'aether-x86-source.zip',
              })
            }
            className="w-full inline-flex items-center justify-center gap-2 px-3 py-2 text-xs font-medium rounded-lg bg-[#1a2230] border border-[#2a3446] text-[#e6edf3] hover:bg-[#232d3f] transition-colors cursor-pointer"
          >
            <Download className="w-3.5 h-3.5" />
            {`Baixar tudo (.zip · ${files.length} arq.)`}
          </a>
        </div>
      </aside>

      {/* Code Editor */}
      <section className="flex flex-col bg-[#121721] border border-[#1e2633] rounded-xl overflow-hidden min-h-0">
        <div className="flex flex-wrap items-center justify-between gap-3 px-4 py-2.5 border-b border-[#1e2633]">
          <div className="flex items-center gap-2 min-w-0">
            <span className="font-mono text-sm font-medium text-[#e6edf3] truncate">
              {selectedFile}
            </span>
            {activeMeta && (
              <span className="text-xs text-[#94a3b8] whitespace-nowrap">
                {activeMeta.category} · <span className="tabular-nums">{lineCount} linhas</span> ·{' '}
                <span className="tabular-nums">{formatBytes(Buffer_byteLength(content))}</span>
              </span>
            )}
            {isDirty && <span className="text-xs text-[#fbbf24] font-medium">· Alterado</span>}
            {saveFeedback && (
              <span className="text-xs text-[#4ade80] font-medium">· {saveFeedback}</span>
            )}
          </div>

          <div className="flex items-center gap-2">
            {isDirty && (
              <button
                type="button"
                onClick={() => setContent(originalContent)}
                className="inline-flex items-center gap-1.5 px-2.5 py-1.5 text-xs font-medium rounded-md border border-[#1e2633] text-[#94a3b8] hover:text-[#e6edf3] hover:bg-[#1a2230] transition-colors cursor-pointer whitespace-nowrap"
              >
                <RotateCcw className="w-3.5 h-3.5" />
                Descartar
              </button>
            )}
            <button
              type="button"
              onClick={() => void handleSave()}
              disabled={!isDirty || saving}
              className="inline-flex items-center gap-1.5 px-3 py-1.5 text-xs font-medium rounded-md bg-[#1a2230] border border-[#2a3446] text-[#e6edf3] hover:bg-[#232d3f] transition-colors disabled:opacity-40 cursor-pointer whitespace-nowrap"
            >
              <Save className="w-3.5 h-3.5" />
              {saving ? 'Salvando...' : 'Salvar'}
            </button>
            <button
              type="button"
              onClick={onBuildAndBoot}
              disabled={isBuilding}
              className="inline-flex items-center gap-1.5 px-3 py-1.5 text-xs font-medium rounded-md bg-[#2563eb] text-white hover:bg-[#1d4ed8] transition-colors disabled:opacity-50 cursor-pointer whitespace-nowrap"
            >
              <Play className="w-3.5 h-3.5" />
              Compilar e iniciar
            </button>
          </div>
        </div>

        {fileError && (
          <div className="px-4 py-2 text-xs text-[#fca5a5] bg-[#450a0a]/40 border-b border-[#7f1d1d]/40">
            {fileError}
          </div>
        )}

        <div className="relative flex flex-1 min-h-0 bg-[#0b0e14]">
          {loadingFile ? (
            <div className="p-6 text-xs text-[#94a3b8]">Carregando {selectedFile}...</div>
          ) : (
            <>
              <div
                ref={gutterRef}
                aria-hidden="true"
                className="w-14 shrink-0 overflow-hidden select-none bg-[#0d1118] border-r border-[#1e2633] py-3 pr-2.5 text-right font-mono text-[12px] leading-[1.6] text-[#475569] tabular-nums"
              >
                {Array.from({ length: lineCount }, (_, i) => (
                  <div key={i}>{i + 1}</div>
                ))}
              </div>
              <textarea
                ref={textareaRef}
                value={content}
                onChange={(e) => setContent(e.target.value)}
                onKeyDown={handleKeyDown}
                onScroll={handleScroll}
                spellCheck={false}
                aria-label={`Editor de código para ${selectedFile}`}
                className="flex-1 w-full h-full resize-none bg-transparent py-3 px-4 font-mono text-[12.5px] leading-[1.6] text-[#e6edf3] focus:outline-none whitespace-pre overflow-auto"
              />
            </>
          )}
        </div>
      </section>
    </div>
  );
}

function Buffer_byteLength(str: string): number {
  return new TextEncoder().encode(str).length;
}
