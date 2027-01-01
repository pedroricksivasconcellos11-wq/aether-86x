import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import {
  AlertTriangle,
  CheckCircle2,
  FolderOpen,
  Maximize2,
  Play,
  Square,
  Terminal,
  Upload,
} from 'lucide-react';

interface StagedFile {
  relPath: string;
  file: File;
}

interface RequirementCheck {
  label: string;
  match: (p: string) => boolean;
  required: boolean;
}

const CS16_CHECKS: RequirementCheck[] = [
  {
    label: 'valve/halflife.wad',
    match: (p) => p.endsWith('valve/halflife.wad'),
    required: true,
  },
  {
    label: 'valve/pak0.pak (ou pasta valve/ completa)',
    match: (p) => p.endsWith('valve/pak0.pak') || p.includes('/valve/'),
    required: true,
  },
  {
    label: 'cstrike/cstrike.wad',
    match: (p) => p.endsWith('cstrike/cstrike.wad'),
    required: true,
  },
  {
    label: 'cstrike/maps/*.bsp (ex: de_dust2.bsp)',
    match: (p) => p.includes('cstrike/maps/') && p.endsWith('.bsp'),
    required: true,
  },
  {
    label: 'cstrike/models/',
    match: (p) => p.includes('cstrike/models/'),
    required: false,
  },
  {
    label: 'cstrike/sound/',
    match: (p) => p.includes('cstrike/sound/'),
    required: false,
  },
];

function normalizeRelPath(file: File): string {
  const raw = (file as File & { webkitRelativePath?: string }).webkitRelativePath || file.name;
  return raw.replace(/\\/g, '/').toLowerCase().replace(/^\/+/, '');
}

function formatBytes(bytes: number): string {
  if (bytes < 1024) return `${bytes} B`;
  if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(1)} KB`;
  return `${(bytes / (1024 * 1024)).toFixed(1)} MB`;
}

function ensureDir(fs: { mkdirTree?: (p: string) => void; mkdir: (p: string) => void }, dir: string) {
  if (fs.mkdirTree) {
    fs.mkdirTree(dir);
    return;
  }
  const parts = dir.split('/').filter(Boolean);
  let cur = '';
  for (const part of parts) {
    cur += '/' + part;
    try {
      fs.mkdir(cur);
    } catch {
      // already exists
    }
  }
}

export function Cs16RunnerView() {
  const canvasRef = useRef<HTMLCanvasElement | null>(null);
  const logEndRef = useRef<HTMLDivElement | null>(null);
  const scriptRef = useRef<HTMLScriptElement | null>(null);

  const [gameFiles, setGameFiles] = useState<StagedFile[]>([]);
  const [xashJsFile, setXashJsFile] = useState<File | null>(null);
  const [xashWasmFile, setXashWasmFile] = useState<File | null>(null);
  const [xashUrl, setXashUrl] = useState('');
  const [launchArgs, setLaunchArgs] = useState('-game cstrike -console +map de_dust2');
  const [running, setRunning] = useState(false);
  const [status, setStatus] = useState('Aguardando arquivos reais (valve/ + cstrike/) e runtime Xash3D FWGS WASM.');
  const [logs, setLogs] = useState<string[]>([
    '[Xash3D] Runner real preparado — nenhum asset ou clone feito por IA é carregado.',
  ]);

  const appendLog = useCallback((line: string) => {
    setLogs((prev) => [...prev.slice(-149), line]);
  }, []);

  useEffect(() => {
    logEndRef.current?.scrollIntoView({ behavior: 'smooth' });
  }, [logs]);

  useEffect(() => {
    return () => {
      if (scriptRef.current) {
        scriptRef.current.remove();
        scriptRef.current = null;
      }
    };
  }, []);

  const totalBytes = useMemo(
    () => gameFiles.reduce((acc, entry) => acc + entry.file.size, 0),
    [gameFiles],
  );

  const checks = useMemo(() => {
    const paths = gameFiles.map((f) => f.relPath);
    return CS16_CHECKS.map((chk) => ({
      ...chk,
      ok: paths.some(chk.match),
    }));
  }, [gameFiles]);

  const requiredOk = checks.filter((c) => c.required).every((c) => c.ok);
  const hasRuntime = Boolean((xashJsFile && xashWasmFile) || xashUrl.trim().length > 0);

  const handleSelectGameFolder = (e: React.ChangeEvent<HTMLInputElement>) => {
    const list = e.target.files;
    if (!list || list.length === 0) return;
    const next: StagedFile[] = [];
    for (let i = 0; i < list.length; i++) {
      const f = list[i];
      next.push({ relPath: normalizeRelPath(f), file: f });
    }
    setGameFiles((prev) => {
      const map = new Map<string, StagedFile>();
      for (const item of prev) map.set(item.relPath, item);
      for (const item of next) map.set(item.relPath, item);
      return Array.from(map.values());
    });
    appendLog(`[FS] ${next.length} arquivo(s) adicionado(s) do disco local.`);
    e.target.value = '';
  };

  const handleStop = () => {
    if (scriptRef.current) {
      scriptRef.current.remove();
      scriptRef.current = null;
    }
    setRunning(false);
    setStatus('Sessão encerrada.');
    appendLog('[Xash3D] Runtime interrompido pelo usuário.');
  };

  const handleLaunch = async () => {
    if (!hasRuntime) {
      setStatus('Informe a URL ou selecione os arquivos xash.js e xash.wasm (Xash3D FWGS).');
      return;
    }
    const canvas = canvasRef.current;
    if (!canvas) return;

    setRunning(true);
    setStatus('Inicializando engine Xash3D FWGS (WebAssembly)...');
    appendLog('[Xash3D] Preparando filesystem virtual Emscripten (/rodir)...');

    const objectUrls: string[] = [];
    let jsSrc = xashUrl.trim();
    let wasmUrl: string | null = null;

    if (xashJsFile && xashWasmFile) {
      jsSrc = URL.createObjectURL(xashJsFile);
      wasmUrl = URL.createObjectURL(xashWasmFile);
      objectUrls.push(jsSrc, wasmUrl);
    }

    const args = launchArgs
      .trim()
      .split(/\s+/)
      .filter(Boolean);

    const win = window as unknown as {
      Module?: Record<string, unknown>;
    };

    win.Module = {
      canvas,
      arguments: args,
      locateFile: (file: string) => {
        if (wasmUrl && file.endsWith('.wasm')) return wasmUrl;
        if (xashUrl.trim()) {
          const base = xashUrl.trim().replace(/[^/]+$/, '');
          return `${base}${file}`;
        }
        return file;
      },
      print: (txt: string) => appendLog(String(txt)),
      printErr: (txt: string) => appendLog(`[ERR] ${String(txt)}`),
      preRun: [
        async () => {
          const mod = win.Module as {
            FS?: {
              mkdirTree?: (p: string) => void;
              mkdir: (p: string) => void;
              writeFile: (p: string, data: Uint8Array) => void;
              chdir?: (p: string) => void;
            };
            addRunDependency?: (id: string) => void;
            removeRunDependency?: (id: string) => void;
          };
          const fs = mod.FS;
          if (!fs) return;
          const depId = 'aether-cs16-assets';
          mod.addRunDependency?.(depId);
          try {
            ensureDir(fs, '/rodir/valve');
            ensureDir(fs, '/rodir/cstrike');
            let copied = 0;
            for (const entry of gameFiles) {
              const p = entry.relPath;
              const vIdx = p.indexOf('valve/');
              const cIdx = p.indexOf('cstrike/');
              const sub = vIdx >= 0 ? p.slice(vIdx) : cIdx >= 0 ? p.slice(cIdx) : `cstrike/${p}`;
              const dest = `/rodir/${sub}`;
              const slash = dest.lastIndexOf('/');
              if (slash > 0) ensureDir(fs, dest.slice(0, slash));
              const buf = new Uint8Array(await entry.file.arrayBuffer());
              fs.writeFile(dest, buf);
              copied++;
              if (copied % 100 === 0) {
                appendLog(`[FS] Montados ${copied}/${gameFiles.length} arquivos...`);
              }
            }
            fs.chdir?.('/rodir');
            appendLog(`[FS] ${copied} arquivo(s) montado(s) em /rodir.`);
          } catch (err) {
            appendLog(`[ERR] Falha ao montar arquivos: ${err instanceof Error ? err.message : String(err)}`);
          } finally {
            mod.removeRunDependency?.(depId);
          }
        },
      ],
      onRuntimeInitialized: () => {
        setStatus('Xash3D FWGS em execução. Clique no canvas para travar o mouse (Pointer Lock).');
        appendLog('[Xash3D] Runtime inicializado com sucesso.');
      },
      onAbort: (reason: unknown) => {
        setRunning(false);
        setStatus('Runtime abortado. Confira o log do console abaixo.');
        appendLog(`[ABORT] ${String(reason)}`);
      },
    };

    const script = document.createElement('script');
    script.src = jsSrc;
    script.async = true;
    script.onload = () => {
      appendLog(`[Xash3D] Script carregado (${xashJsFile ? xashJsFile.name : jsSrc}).`);
    };
    script.onerror = () => {
      setRunning(false);
      setStatus('Não foi possível carregar o script xash.js. Verifique a URL ou selecione os arquivos locais.');
      appendLog('[ERR] Falha ao carregar xash.js.');
      for (const u of objectUrls) URL.revokeObjectURL(u);
    };
    scriptRef.current = script;
    document.body.appendChild(script);
  };

  const handleFullscreen = () => {
    const canvas = canvasRef.current;
    if (canvas && canvas.requestFullscreen) {
      void canvas.requestFullscreen();
    }
  };

  const handleCanvasClick = () => {
    const canvas = canvasRef.current;
    if (running && canvas && canvas.requestPointerLock) {
      canvas.requestPointerLock();
    }
  };

  return (
    <div className="space-y-6">
      <div className="rounded-xl border border-[#1e2633] bg-[#111622] p-5">
        <div className="flex flex-col md:flex-row md:items-center md:justify-between gap-4">
          <div>
            <h1 className="text-lg font-semibold text-[#e6edf3]">
              Counter-Strike 1.6 Real (Xash3D FWGS WebAssembly)
            </h1>
            <p className="text-sm text-[#94a3b8] mt-1">
              Executa a engine open-source <span className="text-[#e6edf3] font-medium">Xash3D FWGS</span> no navegador com os seus próprios arquivos originais <code className="text-[#7dd3fc]">valve/</code> e <code className="text-[#7dd3fc]">cstrike/</code> da Steam — sem clone feito por IA.
            </p>
          </div>
          <div className="flex items-center gap-2 shrink-0">
            {!running ? (
              <button
                type="button"
                onClick={() => void handleLaunch()}
                disabled={!hasRuntime}
                className="inline-flex items-center gap-2 px-4 py-2 rounded-lg text-sm font-medium bg-[#2563eb] text-white hover:bg-[#1d4ed8] disabled:opacity-40 cursor-pointer"
              >
                <Play className="w-4 h-4" />
                Iniciar CS 1.6
              </button>
            ) : (
              <button
                type="button"
                onClick={handleStop}
                className="inline-flex items-center gap-2 px-4 py-2 rounded-lg text-sm font-medium bg-[#dc2626] text-white hover:bg-[#b91c1c] cursor-pointer"
              >
                <Square className="w-4 h-4" />
                Parar
              </button>
            )}
            <button
              type="button"
              onClick={handleFullscreen}
              className="inline-flex items-center gap-1.5 px-3 py-2 rounded-lg text-sm border border-[#2a3447] bg-[#0b0e14] text-[#cbd5e1] hover:border-[#475569] cursor-pointer"
              title="Tela cheia"
            >
              <Maximize2 className="w-4 h-4" />
            </button>
          </div>
        </div>
      </div>

      <div className="grid grid-cols-1 lg:grid-cols-3 gap-6">
        <div className="space-y-4">
          <div className="rounded-xl border border-[#1e2633] bg-[#111622] p-4 space-y-3">
            <h2 className="text-sm font-semibold text-[#e6edf3]">1. Arquivos originais do jogo</h2>
            <p className="text-xs text-[#94a3b8]">
              Selecione as pastas <code className="text-[#7dd3fc]">valve</code> e <code className="text-[#7dd3fc]">cstrike</code> da sua instalação legal de Half-Life / Counter-Strike 1.6. Os arquivos ficam apenas na memória local do navegador.
            </p>
            <label className="flex items-center justify-center gap-2 px-3 py-2.5 rounded-lg border border-dashed border-[#3b82f6]/60 bg-[#0b0e14] text-xs font-medium text-[#93c5fd] hover:bg-[#172033] cursor-pointer">
              <FolderOpen className="w-4 h-4" />
              Selecionar pasta valve/ ou cstrike/
              <input
                type="file"
                multiple
                webkitdirectory=""
                className="hidden"
                onChange={handleSelectGameFolder}
              />
            </label>
            <div className="flex items-center justify-between text-xs text-[#94a3b8]">
              <span>{gameFiles.length} arquivo(s)</span>
              <span>{formatBytes(totalBytes)}</span>
            </div>
            <ul className="space-y-1.5 pt-1">
              {checks.map((chk) => (
                <li key={chk.label} className="flex items-center gap-2 text-xs">
                  {chk.ok ? (
                    <CheckCircle2 className="w-3.5 h-3.5 text-[#22c55e] shrink-0" />
                  ) : (
                    <AlertTriangle
                      className={`w-3.5 h-3.5 shrink-0 ${chk.required ? 'text-[#f59e0b]' : 'text-[#64748b]'}`}
                    />
                  )}
                  <span className={chk.ok ? 'text-[#cbd5e1]' : 'text-[#94a3b8]'}>{chk.label}</span>
                </li>
              ))}
            </ul>
            {gameFiles.length > 0 && !requiredOk && (
              <p className="text-[11px] text-[#fbbf24]">
                Alguns arquivos obrigatórios ainda não foram selecionados (você pode clicar novamente para adicionar a outra pasta).
              </p>
            )}
          </div>

          <div className="rounded-xl border border-[#1e2633] bg-[#111622] p-4 space-y-3">
            <h2 className="text-sm font-semibold text-[#e6edf3]">2. Runtime Xash3D FWGS (WASM)</h2>
            <p className="text-xs text-[#94a3b8]">
              Forneça o build oficial WebAssembly do <a href="https://github.com/FWGS/xash3d-fwgs" target="_blank" rel="noreferrer" className="text-[#60a5fa] underline">xash3d-fwgs</a> (<code className="text-[#7dd3fc]">xash.js</code> + <code className="text-[#7dd3fc]">xash.wasm</code>) ou a URL onde ele está hospedado.
            </p>
            <div className="grid grid-cols-2 gap-2">
              <label className="flex items-center justify-center gap-1.5 px-2.5 py-2 rounded-lg border border-[#2a3447] bg-[#0b0e14] text-xs text-[#cbd5e1] hover:border-[#3b82f6] cursor-pointer">
                <Upload className="w-3.5 h-3.5" />
                <span className="truncate">{xashJsFile ? xashJsFile.name : 'xash.js'}</span>
                <input
                  type="file"
                  accept=".js"
                  className="hidden"
                  onChange={(e) => setXashJsFile(e.target.files?.[0] ?? null)}
                />
              </label>
              <label className="flex items-center justify-center gap-1.5 px-2.5 py-2 rounded-lg border border-[#2a3447] bg-[#0b0e14] text-xs text-[#cbd5e1] hover:border-[#3b82f6] cursor-pointer">
                <Upload className="w-3.5 h-3.5" />
                <span className="truncate">{xashWasmFile ? xashWasmFile.name : 'xash.wasm'}</span>
                <input
                  type="file"
                  accept=".wasm"
                  className="hidden"
                  onChange={(e) => setXashWasmFile(e.target.files?.[0] ?? null)}
                />
              </label>
            </div>
            <input
              type="text"
              value={xashUrl}
              onChange={(e) => setXashUrl(e.target.value)}
              placeholder="Ou URL direta: https://seu-servidor/xash.js"
              className="w-full px-3 py-2 rounded-lg border border-[#2a3447] bg-[#0b0e14] text-xs text-[#e6edf3] placeholder:text-[#64748b] focus:outline-none focus:border-[#3b82f6]"
            />
            <div className="space-y-1">
              <label className="text-[11px] text-[#94a3b8]">Argumentos de inicialização</label>
              <input
                type="text"
                value={launchArgs}
                onChange={(e) => setLaunchArgs(e.target.value)}
                className="w-full px-3 py-1.5 rounded-lg border border-[#2a3447] bg-[#0b0e14] text-xs font-mono text-[#e6edf3] focus:outline-none focus:border-[#3b82f6]"
              />
            </div>
          </div>
        </div>

        <div className="lg:col-span-2 flex flex-col gap-4">
          <div className="rounded-xl border border-[#1e2633] bg-[#070a0f] overflow-hidden flex flex-col">
            <div className="px-4 py-2 border-b border-[#1e2633] bg-[#111622] flex items-center justify-between text-xs">
              <span className="text-[#94a3b8] truncate">{status}</span>
              <span className={`px-2 py-0.5 rounded font-medium ${running ? 'bg-[#14532d] text-[#86efac]' : 'bg-[#1e293b] text-[#94a3b8]'}`}>
                {running ? 'Ativo' : 'Parado'}
              </span>
            </div>
            <canvas
              ref={canvasRef}
              width={800}
              height={600}
              onClick={handleCanvasClick}
              className="w-full aspect-[4/3] bg-black cursor-crosshair block"
            />
          </div>

          <div className="rounded-xl border border-[#1e2633] bg-[#0b0e14] p-3">
            <div className="flex items-center gap-2 text-xs font-medium text-[#94a3b8] mb-2">
              <Terminal className="w-3.5 h-3.5" />
              Console Xash3D
            </div>
            <div className="h-36 overflow-y-auto font-mono text-[11px] leading-5 text-[#cbd5e1] space-y-0.5">
              {logs.map((line, i) => (
                <div key={i} className={line.startsWith('[ERR]') || line.startsWith('[ABORT]') ? 'text-[#fca5a5]' : ''}>
                  {line}
                </div>
              ))}
              <div ref={logEndRef} />
            </div>
          </div>
        </div>
      </div>
    </div>
  );
}
