import { useEffect, useRef, useState, useCallback } from 'react';
import {
  Camera,
  Download,
  Maximize2,
  MousePointer2,
  Pause,
  Play,
  RotateCcw,
  TerminalSquare,
  AlertTriangle,
} from 'lucide-react';
import type { ImageVariant, SystemInfo } from '../types';
import { computeBudgetStatus, formatBytes, formatInt } from '../utils/aether';
import {
  getPointerLockUiState,
  isPointerLockedToElement,
  requestHostPointerLock,
} from '../utils/pointerLock';
import { DownloadHelperBanner, type ActiveDownloadTarget } from './DownloadHelperBanner';

interface V86Instance {
  add_listener: (event: string, cb: (...args: unknown[]) => void) => void;
  remove_listener: (event: string, cb: (...args: unknown[]) => void) => void;
  run: () => void;
  stop: () => void;
  restart: () => void;
  destroy: () => void;
  lock_mouse: () => void;
  keyboard_send_scancodes: (codes: number[]) => void;
  screen_make_screenshot: () => HTMLImageElement | null;
}

declare global {
  interface Window {
    V86?: new (options: Record<string, unknown>) => V86Instance;
  }
}

interface EmulatorViewProps {
  info: SystemInfo | null;
  variant: ImageVariant;
  onChangeVariant: (v: ImageVariant) => void;
  bootNonce: number;
  onOpenBuild: () => void;
  onOpenAudit: () => void;
}

let libV86LoadPromise: Promise<void> | null = null;

function ensureV86Loaded(): Promise<void> {
  if (window.V86) return Promise.resolve();
  if (libV86LoadPromise) return libV86LoadPromise;

  libV86LoadPromise = new Promise<void>((resolve, reject) => {
    const existing = document.querySelector('script[data-v86="1"]') as HTMLScriptElement | null;
    if (existing) {
      existing.addEventListener('load', () => resolve(), { once: true });
      existing.addEventListener('error', () => reject(new Error('Falha ao carregar libv86.js')), {
        once: true,
      });
      return;
    }
    const script = document.createElement('script');
    script.src = '/v86/libv86.js';
    script.async = true;
    script.dataset.v86 = '1';
    script.onload = () => {
      if (window.V86) resolve();
      else reject(new Error('libv86.js carregado sem window.V86'));
    };
    script.onerror = () => reject(new Error('Não foi possível carregar /v86/libv86.js'));
    document.head.appendChild(script);
  });

  return libV86LoadPromise;
}

function checkIsMobile(): boolean {
  if (typeof window === 'undefined') return false;
  return (
    window.innerWidth < 768 ||
    /Android|webOS|iPhone|iPad|iPod|BlackBerry|IEMobile|Opera Mini/i.test(
      navigator.userAgent
    )
  );
}

export function EmulatorView({
  info,
  variant,
  onChangeVariant,
  bootNonce,
  onOpenBuild,
  onOpenAudit,
}: EmulatorViewProps) {
  const screenRef = useRef<HTMLDivElement | null>(null);
  const frameRef = useRef<HTMLDivElement | null>(null);
  const emuRef = useRef<V86Instance | null>(null);

  const [mobileOptIn, setMobileOptIn] = useState(false);
  const [isMobile, setIsMobile] = useState(() => checkIsMobile());
  const [phase, setPhase] = useState<'loading' | 'running' | 'paused' | 'error' | 'standby'>(() =>
    checkIsMobile() ? 'standby' : 'loading'
  );
  const [statusMessage, setStatusMessage] = useState('Preparando emulador x86...');
  const [errorMessage, setErrorMessage] = useState<string | null>(null);
  const [resolution, setResolution] = useState('80×25 texto');
  const [isFullscreen, setIsFullscreen] = useState(false);
  const [isPointerLocked, setIsPointerLocked] = useState(false);
  const [dlTarget, setDlTarget] = useState<ActiveDownloadTarget | null>(null);

  const markDownload = useCallback((url: string, fileName: string) => {
    setDlTarget({ url, fileName });
  }, []);

  useEffect(() => {
    const handleResize = () => {
      const mob = checkIsMobile();
      setIsMobile(mob);
    };
    window.addEventListener('resize', handleResize);
    return () => window.removeEventListener('resize', handleResize);
  }, []);

  const destroyEmulator = useCallback(() => {
    if (emuRef.current) {
      try {
        emuRef.current.destroy();
      } catch {
        // ignore teardown errors
      }
      emuRef.current = null;
    }
  }, []);

  useEffect(() => {
    let cancelled = false;

    async function boot() {
      destroyEmulator();
      if (isMobile && !mobileOptIn) {
        setPhase('standby');
        return;
      }
      setPhase('loading');
      setErrorMessage(null);
      setStatusMessage('Carregando motor x86 WebAssembly...');

      try {
        await ensureV86Loaded();
        if (cancelled) return;

        setStatusMessage(
          variant === 'orig'
            ? 'Baixando imagem original do Drive...'
            : 'Carregando imagem compilada do código-fonte...'
        );

        const res = await fetch(`/api/image?variant=${variant}&t=${Date.now()}`);
        if (!res.ok) {
          const body = await res.json().catch(() => ({}));
          throw new Error(body.error || `Erro HTTP ${res.status} ao carregar imagem`);
        }
        const diskBuffer = await res.arrayBuffer();
        if (cancelled) return;

        const container = screenRef.current;
        if (!container) return;

        // Reset screen container inner DOM required by v86
        container.innerHTML =
          '<div style="white-space: pre; font: 14px monospace; line-height: 14px"></div><canvas style="display: none"></canvas>';

        setStatusMessage('Iniciando BIOS e bootloader...');

        const V86Ctor = window.V86;
        if (!V86Ctor) throw new Error('Emulador v86 indisponível');

        const emulator = new V86Ctor({
          wasm_path: '/v86/v86.wasm',
          memory_size: isMobile ? 64 * 1024 * 1024 : 128 * 1024 * 1024,
          vga_memory_size: isMobile ? 8 * 1024 * 1024 : 16 * 1024 * 1024,
          screen_container: container,
          bios: { url: '/v86/seabios.bin' },
          vga_bios: { url: '/v86/vgabios.bin' },
          hda: { buffer: diskBuffer },
          boot_order: 0x123, // HDD first
          autostart: true,
        });

        emuRef.current = emulator;

        emulator.add_listener('screen-set-size', (sizes: unknown) => {
          if (cancelled || !Array.isArray(sizes) || sizes.length < 2) return;
          const [w, h] = sizes as [number, number];
          if (w > 200 && h > 100) {
            setResolution(`${w}×${h} VESA`);
          } else {
            setResolution(`${w}×${h} texto`);
          }
        });

        emulator.add_listener('emulator-ready', () => {
          if (cancelled) return;
          setPhase('running');
        });

        emulator.add_listener('emulator-started', () => {
          if (cancelled) return;
          const c = screenRef.current?.querySelector('canvas');
          if (c) c.style.imageRendering = 'auto';
          setPhase('running');
        });

        // Fallback in case emulator-ready fires before listener registration
        window.setTimeout(() => {
          if (!cancelled && emuRef.current === emulator) {
            const c = screenRef.current?.querySelector('canvas');
            if (c) c.style.imageRendering = 'auto';
            setPhase((prev) => (prev === 'loading' ? 'running' : prev));
          }
        }, 400);
      } catch (err) {
        if (cancelled) return;
        setPhase('error');
        setErrorMessage(err instanceof Error ? err.message : String(err));
      }
    }

    void boot();

    return () => {
      cancelled = true;
      destroyEmulator();
    };
  }, [variant, bootNonce, isMobile, mobileOptIn, destroyEmulator]);

  useEffect(() => {
    const onFsChange = () => {
      setIsFullscreen(Boolean(document.fullscreenElement));
    };
    const onPointerLockChange = () => {
      const host = screenRef.current || frameRef.current;
      setIsPointerLocked(isPointerLockedToElement(document.pointerLockElement, host));
    };
    const onPointerLockError = () => {
      setIsPointerLocked(false);
    };
    document.addEventListener('fullscreenchange', onFsChange);
    document.addEventListener('pointerlockchange', onPointerLockChange);
    document.addEventListener('pointerlockerror', onPointerLockError);
    return () => {
      document.removeEventListener('fullscreenchange', onFsChange);
      document.removeEventListener('pointerlockchange', onPointerLockChange);
      document.removeEventListener('pointerlockerror', onPointerLockError);
    };
  }, []);

  const handleTogglePause = () => {
    if (phase === 'standby') {
      setMobileOptIn(true);
      return;
    }
    const emu = emuRef.current;
    if (!emu) return;
    if (phase === 'running') {
      emu.stop();
      setPhase('paused');
    } else if (phase === 'paused') {
      emu.run();
      setPhase('running');
    }
  };

  const handleRestart = () => {
    if (phase === 'standby') {
      setMobileOptIn(true);
      return;
    }
    const emu = emuRef.current;
    if (!emu) return;
    emu.restart();
    setPhase('running');
  };

  const handleCtrlAltDel = () => {
    const emu = emuRef.current;
    if (!emu) return;
    // Ctrl (0x1D), Alt (0x38), Del (0xE0 0x53), releases
    emu.keyboard_send_scancodes([0x1d, 0x38, 0xe0, 0x53, 0xe0, 0xd3, 0xb8, 0x9d]);
  };

  const handleLockMouse = () => {
    if (isPointerLocked && typeof document.exitPointerLock === 'function') {
      try {
        document.exitPointerLock();
      } catch {
        // ignore exit errors
      }
      return;
    }
    const emu = emuRef.current;
    void requestHostPointerLock(
      screenRef.current,
      emu ? () => emu.lock_mouse() : null
    );
  };

  const handleScreenshot = () => {
    const emu = emuRef.current;
    if (!emu) return;
    try {
      const img = emu.screen_make_screenshot();
      if (!img) return;
      const a = document.createElement('a');
      a.href = img.src;
      a.download = `aether-x86-${variant}.png`;
      a.click();
    } catch {
      // fallback to canvas directly
      const canvas = screenRef.current?.querySelector('canvas');
      if (!canvas) return;
      const a = document.createElement('a');
      a.href = canvas.toDataURL('image/png');
      a.download = `aether-x86-${variant}.png`;
      a.click();
    }
  };

  const handleFullscreen = () => {
    const el = frameRef.current;
    if (!el) return;
    if (document.fullscreenElement) {
      void document.exitFullscreen();
    } else {
      void el.requestFullscreen().catch(() => {
        // ignore fullscreen rejection in sandbox
      });
    }
  };

  const kernelBudget = info?.budgets.find((b) => b.id === 'kernel');
  const kernelStatus = kernelBudget ? computeBudgetStatus(kernelBudget) : null;

  return (
    <div className="grid grid-cols-1 xl:grid-cols-[1fr_320px] gap-6 items-start">
      {/* Main emulator viewport */}
      <section className="flex flex-col gap-3 min-w-0">
        {/* Toolbar */}
        <div className="flex flex-wrap items-center justify-between gap-3">
          <div className="flex items-center gap-1 p-1 rounded-lg bg-[#121721] border border-[#1e2633]">
            <button
              type="button"
              onClick={() => onChangeVariant('built')}
              className={`px-3 py-1.5 text-xs font-medium rounded-md transition-colors whitespace-nowrap shrink-0 cursor-pointer ${
                variant === 'built'
                  ? 'bg-[#2563eb] text-white'
                  : 'text-[#94a3b8] hover:text-[#e6edf3]'
              }`}
            >
              Compilada
            </button>
            <button
              type="button"
              onClick={() => onChangeVariant('orig')}
              disabled={info ? !info.hasOrigImage : false}
              className={`px-3 py-1.5 text-xs font-medium rounded-md transition-colors whitespace-nowrap shrink-0 cursor-pointer disabled:opacity-40 ${
                variant === 'orig'
                  ? 'bg-[#2563eb] text-white'
                  : 'text-[#94a3b8] hover:text-[#e6edf3]'
              }`}
            >
              Original do Drive
            </button>
          </div>

          <div className="flex flex-wrap items-center gap-2">
            <button
              type="button"
              onClick={handleTogglePause}
              disabled={phase === 'loading' || phase === 'error'}
              className="inline-flex items-center gap-1.5 px-3 py-1.5 text-xs font-medium rounded-md bg-[#121721] border border-[#1e2633] text-[#e6edf3] hover:bg-[#1a2230] transition-colors disabled:opacity-40 whitespace-nowrap shrink-0 cursor-pointer"
            >
              {phase === 'paused' ? <Play className="w-3.5 h-3.5" /> : <Pause className="w-3.5 h-3.5" />}
              {phase === 'paused' ? 'Retomar' : 'Pausar'}
            </button>
            <button
              type="button"
              onClick={handleRestart}
              disabled={phase === 'loading' || phase === 'error'}
              className="inline-flex items-center gap-1.5 px-3 py-1.5 text-xs font-medium rounded-md bg-[#121721] border border-[#1e2633] text-[#e6edf3] hover:bg-[#1a2230] transition-colors disabled:opacity-40 whitespace-nowrap shrink-0 cursor-pointer"
            >
              <RotateCcw className="w-3.5 h-3.5" />
              Reiniciar
            </button>
            <button
              type="button"
              onClick={handleCtrlAltDel}
              disabled={phase !== 'running'}
              className="inline-flex items-center gap-1.5 px-3 py-1.5 text-xs font-medium rounded-md bg-[#121721] border border-[#1e2633] text-[#e6edf3] hover:bg-[#1a2230] transition-colors disabled:opacity-40 whitespace-nowrap shrink-0 cursor-pointer"
            >
              Ctrl+Alt+Del
            </button>
            {(() => {
              const plUi = getPointerLockUiState(isPointerLocked, phase);
              return (
                <button
                  type="button"
                  onClick={handleLockMouse}
                  disabled={phase !== 'running'}
                  aria-label={plUi.ariaLabel}
                  aria-pressed={plUi.active}
                  className={`inline-flex items-center gap-1.5 px-3 py-1.5 text-xs font-medium rounded-md border transition-colors disabled:opacity-40 whitespace-nowrap shrink-0 cursor-pointer ${
                    plUi.active
                      ? 'bg-[#16a34a] border-[#15803d] text-white hover:bg-[#15803d]'
                      : 'bg-[#121721] border-[#1e2633] text-[#e6edf3] hover:bg-[#1a2230]'
                  }`}
                >
                  <MousePointer2 className="w-3.5 h-3.5" />
                  {plUi.buttonLabel}
                </button>
              );
            })()}
            <button
              type="button"
              onClick={handleScreenshot}
              disabled={phase === 'loading' || phase === 'error'}
              aria-label="Capturar tela do emulador"
              className="inline-flex items-center gap-1.5 px-2.5 py-1.5 text-xs font-medium rounded-md bg-[#121721] border border-[#1e2633] text-[#e6edf3] hover:bg-[#1a2230] transition-colors disabled:opacity-40 whitespace-nowrap shrink-0 cursor-pointer"
            >
              <Camera className="w-3.5 h-3.5" />
            </button>
            <button
              type="button"
              onClick={handleFullscreen}
              aria-label={isFullscreen ? 'Sair da tela cheia' : 'Abrir tela cheia'}
              className="inline-flex items-center gap-1.5 px-2.5 py-1.5 text-xs font-medium rounded-md bg-[#121721] border border-[#1e2633] text-[#e6edf3] hover:bg-[#1a2230] transition-colors whitespace-nowrap shrink-0 cursor-pointer"
            >
              <Maximize2 className="w-3.5 h-3.5" />
            </button>
          </div>
        </div>

        {/* Screen bezel */}
        <div
          ref={frameRef}
          className="relative w-full bg-[#05070a] border border-[#1e2633] rounded-xl overflow-hidden flex items-center justify-center aspect-[4/3] max-h-[78vh]"
          data-testid="emulator-frame"
          data-state={phase}
        >
          <div
            ref={screenRef}
            className="v86-screen-host w-full h-full flex items-center justify-center select-none"
            tabIndex={0}
            aria-label="Tela do sistema operacional Aether-x86"
          />

          {phase === 'standby' && (
            <div className="absolute inset-0 bg-[#05070a]/95 flex flex-col items-center justify-center gap-3 px-6 text-center">
              <div className="w-12 h-12 rounded-xl bg-[#121721] border border-[#1e2633] flex items-center justify-center text-[#38bdf8]">
                <Play className="w-6 h-6 ml-0.5" />
              </div>
              <h3 className="text-sm font-semibold text-[#e6edf3]">Aether-x86 OS (Presario C700)</h3>
              <p className="text-xs text-[#94a3b8] max-w-xs leading-relaxed">
                Emulador x86 pausado para poupar bateria e evitar travamento de memória no celular.
              </p>
              <div className="flex flex-col sm:flex-row items-center gap-2 mt-2">
                <button
                  type="button"
                  onClick={() => setMobileOptIn(true)}
                  className="inline-flex items-center gap-1.5 px-4 py-2 text-xs font-semibold rounded-lg bg-[#2563eb] text-white hover:bg-[#1d4ed8] transition-colors cursor-pointer"
                >
                  <Play className="w-3.5 h-3.5" />
                  Ligar emulador no celular
                </button>
                <a
                  href="/api/image?variant=built&download=1"
                  target="_blank"
                  rel="noopener noreferrer"
                  onClick={() =>
                    markDownload('/api/image?variant=built&download=1', 'aether-x86-c700.img')
                  }
                  className="inline-flex items-center gap-1.5 px-4 py-2 text-xs font-medium rounded-lg bg-[#121721] border border-[#1e2633] text-[#e6edf3] hover:bg-[#1a2230] transition-colors cursor-pointer"
                >
                  <Download className="w-3.5 h-3.5" />
                  Baixar .img (34 MB)
                </a>
              </div>
            </div>
          )}

          {phase === 'loading' && (
            <div className="absolute inset-0 bg-[#05070a]/95 flex flex-col items-center justify-center gap-3 px-6 text-center">
              <div className="w-7 h-7 rounded-full border-2 border-[#1e2633] border-t-[#3b82f6] animate-spin" />
              <p className="text-sm font-medium text-[#e6edf3]">{statusMessage}</p>
              <p className="text-xs text-[#94a3b8]">
                Emulação x86 real via WebAssembly (128 MB RAM · disco 34 MB FAT32)
              </p>
            </div>
          )}

          {phase === 'paused' && (
            <div className="absolute inset-0 bg-[#05070a]/65 flex flex-col items-center justify-center gap-3">
              <p className="text-sm font-medium text-[#e6edf3]">Execução pausada</p>
              <button
                type="button"
                onClick={handleTogglePause}
                className="inline-flex items-center gap-1.5 px-4 py-2 text-xs font-medium rounded-lg bg-[#2563eb] text-white hover:bg-[#1d4ed8] transition-colors cursor-pointer"
              >
                <Play className="w-3.5 h-3.5" />
                Retomar execução
              </button>
            </div>
          )}

          {phase === 'error' && (
            <div className="absolute inset-0 bg-[#05070a]/95 flex flex-col items-center justify-center gap-3 px-6 text-center">
              <AlertTriangle className="w-6 h-6 text-[#dc2626]" />
              <p className="text-sm font-medium text-[#e6edf3]">Falha ao iniciar o emulador</p>
              <p className="text-xs text-[#94a3b8] max-w-md">{errorMessage}</p>
              <button
                type="button"
                onClick={() => onChangeVariant(variant)}
                className="inline-flex items-center gap-1.5 px-4 py-2 text-xs font-medium rounded-lg bg-[#2563eb] text-white hover:bg-[#1d4ed8] transition-colors cursor-pointer"
              >
                <RotateCcw className="w-3.5 h-3.5" />
                Tentar novamente
              </button>
            </div>
          )}
        </div>

        {/* Quiet caption line below screen */}
        <div className="flex flex-wrap items-center justify-between gap-2 text-xs text-[#94a3b8] px-1">
          <div className="flex items-center gap-2">
            <span>
              {phase === 'running'
                ? 'Em execução'
                : phase === 'paused'
                ? 'Pausado'
                : phase === 'loading'
                ? 'Inicializando'
                : phase === 'standby'
                ? 'Em espera (celular)'
                : 'Erro'}
            </span>
            <span aria-hidden="true">·</span>
            <span className="font-mono tabular-nums">{resolution}</span>
            <span aria-hidden="true">·</span>
            <span>{variant === 'orig' ? 'Imagem original (Google Drive)' : 'Imagem compilada localmente'}</span>
          </div>
          <span>{getPointerLockUiState(isPointerLocked, phase).captionHint}</span>
        </div>
      </section>

      {/* Right-hand info rail */}
      <aside className="flex flex-col divide-y divide-[#1e2633] bg-[#121721] border border-[#1e2633] rounded-xl">
        <div className="p-5 flex flex-col gap-2">
          <h2 className="text-sm font-semibold text-[#e6edf3]">Sistema baixado</h2>
          <p className="text-xs text-[#94a3b8] leading-relaxed">
            Aether-x86 OS (Presario C700 Desktop) carregado direto da pasta do Google Drive e compilado com GCC 32-bit freestanding.
          </p>
          <dl className="mt-2 grid grid-cols-2 gap-y-2 gap-x-3 text-xs">
            <dt className="text-[#94a3b8]">Versão</dt>
            <dd className="text-right font-mono tabular-nums text-[#e6edf3]">
              {info ? `v${info.version} (${info.versionCode})` : '—'}
            </dd>
            <dt className="text-[#94a3b8]">Arquivos</dt>
            <dd className="text-right font-mono tabular-nums text-[#e6edf3]">
              {info ? formatInt(info.totalFiles) : '—'}
            </dd>
            <dt className="text-[#94a3b8]">Linhas C/ASM</dt>
            <dd className="text-right font-mono tabular-nums text-[#e6edf3]">
              {info ? formatInt(info.totalLines) : '—'}
            </dd>
            <dt className="text-[#94a3b8]">Disco virtual</dt>
            <dd className="text-right font-mono tabular-nums text-[#e6edf3]">
              {info ? formatBytes(variant === 'orig' ? info.origImgBytes : info.builtImgBytes) : '—'}
            </dd>
          </dl>
        </div>

        <div className="p-5 flex flex-col gap-3">
          <div className="flex items-center justify-between">
            <h2 className="text-sm font-semibold text-[#e6edf3]">Limite do kernel</h2>
            <button
              type="button"
              onClick={onOpenBuild}
              className="text-xs font-medium text-[#60a5fa] hover:text-[#93c5fd] transition-colors cursor-pointer"
            >
              Detalhes
            </button>
          </div>
          {kernelBudget && kernelStatus ? (
            <>
              <div className="flex items-baseline justify-between text-xs">
                <span className="font-mono tabular-nums text-[#e6edf3]">
                  {formatInt(kernelBudget.bytes)} / {formatInt(kernelBudget.maxBytes)} B
                </span>
                <span
                  className={`font-medium ${
                    kernelStatus.state === 'critical'
                      ? 'text-[#f87171]'
                      : kernelStatus.state === 'warning'
                      ? 'text-[#fbbf24]'
                      : 'text-[#4ade80]'
                  }`}
                >
                  {kernelStatus.pct.toFixed(1)}%
                </span>
              </div>
              <div className="h-2 w-full rounded-full bg-[#0b0e14] overflow-hidden">
                <div
                  className={`h-full rounded-full transition-all duration-300 ${
                    kernelStatus.state === 'critical'
                      ? 'bg-[#dc2626]'
                      : kernelStatus.state === 'warning'
                      ? 'bg-[#d97706]'
                      : 'bg-[#16a34a]'
                  }`}
                  style={{ width: `${kernelStatus.pct}%` }}
                />
              </div>
              <p className="text-xs text-[#94a3b8] leading-relaxed">
                {kernelStatus.remainingBytes >= 0
                  ? `Restam ${formatBytes(kernelStatus.remainingBytes)} antes do limite de ${kernelBudget?.maxSectors ?? 1536} setores (${kernelBudget?.location ?? '0x00A00000'}).`
                  : `Excedeu o limite em ${formatBytes(Math.abs(kernelStatus.remainingBytes))}.`}
              </p>
              <button
                type="button"
                onClick={onOpenAudit}
                className="self-start text-xs font-medium text-[#fbbf24] hover:text-[#fcd34d] transition-colors cursor-pointer"
              >
                Ver auditoria técnica
              </button>
            </>
          ) : (
            <div className="h-12 rounded bg-[#0b0e14]/60 animate-pulse" />
          )}
        </div>

        <div className="p-5 flex flex-col gap-2.5">
          <h2 className="text-sm font-semibold text-[#e6edf3]">Exportar imagem</h2>
          <DownloadHelperBanner
            compact
            target={dlTarget}
            onDismiss={() => setDlTarget(null)}
          />
          <a
            href={`/api/image?variant=${variant}&download=1&zip=1`}
            target="_blank"
            rel="noopener noreferrer"
            onClick={() =>
              markDownload(
                `/api/image?variant=${variant}&download=1&zip=1`,
                variant === 'orig' ? 'aether-x86-c700-orig.img.zip' : 'aether-x86-c700.img.zip'
              )
            }
            className="inline-flex items-center justify-center gap-2 px-4 py-2 text-xs font-medium rounded-lg bg-[#2563eb] text-white hover:bg-[#1d4ed8] transition-colors cursor-pointer"
          >
            <Download className="w-3.5 h-3.5" />
            BIOS MBR .img.zip (~2.9 MB)
          </a>
          <a
            href={`/api/image?variant=${variant}&download=1&gz=1`}
            target="_blank"
            rel="noopener noreferrer"
            onClick={() =>
              markDownload(
                `/api/image?variant=${variant}&download=1&gz=1`,
                variant === 'orig' ? 'aether-x86-c700-orig.img.gz' : 'aether-x86-c700.img.gz'
              )
            }
            className="inline-flex items-center justify-center gap-2 px-4 py-2 text-xs font-medium rounded-lg bg-[#1a2230] border border-[#2a3446] text-[#e6edf3] hover:bg-[#232d3f] transition-colors cursor-pointer"
          >
            <Download className="w-3.5 h-3.5" />
            BIOS MBR .img.gz (~2.9 MB)
          </a>
          <a
            href={`/api/image?variant=${variant}&download=1`}
            target="_blank"
            rel="noopener noreferrer"
            onClick={() =>
              markDownload(
                `/api/image?variant=${variant}&download=1`,
                variant === 'orig' ? 'aether-x86-c700-orig.img' : 'aether-x86-c700.img'
              )
            }
            className="inline-flex items-center justify-center gap-2 px-4 py-2 text-xs font-medium rounded-lg border border-[#1e2633] text-[#94a3b8] hover:text-[#e6edf3] hover:bg-[#1a2230] transition-colors cursor-pointer"
          >
            <TerminalSquare className="w-3.5 h-3.5" />
            BIOS MBR .img bruto (34 MB)
          </a>
          <a
            href="/api/image?format=uefi&download=1&zip=1"
            target="_blank"
            rel="noopener noreferrer"
            onClick={() =>
              markDownload(
                '/api/image?format=uefi&download=1&zip=1',
                'aether-x86-uefi-gpt.img.zip'
              )
            }
            className="inline-flex items-center justify-center gap-2 px-4 py-2 text-xs font-medium rounded-lg bg-[#172554] border border-[#2563eb] text-[#dbeafe] hover:bg-[#1e3a8a] transition-colors cursor-pointer"
          >
            <Download className="w-3.5 h-3.5" />
            UEFI GPT .img.zip (PC / TF74W)
          </a>
          <a
            href="/api/image?format=uefi&download=1&gz=1"
            target="_blank"
            rel="noopener noreferrer"
            onClick={() =>
              markDownload(
                '/api/image?format=uefi&download=1&gz=1',
                'aether-x86-uefi-gpt.img.gz'
              )
            }
            className="inline-flex items-center justify-center gap-2 px-4 py-2 text-xs font-medium rounded-lg border border-[#1e3a8a]/60 text-[#93c5fd] hover:text-white hover:bg-[#172554] transition-colors cursor-pointer"
          >
            <Download className="w-3.5 h-3.5" />
            UEFI GPT .img.gz (~2.9 MB)
          </a>
          <a
            href="/api/image?format=uefi&download=1"
            target="_blank"
            rel="noopener noreferrer"
            onClick={() =>
              markDownload('/api/image?format=uefi&download=1', 'aether-x86-uefi-gpt.img')
            }
            className="inline-flex items-center justify-center gap-2 px-4 py-2 text-xs font-medium rounded-lg border border-[#1e3a8a]/60 text-[#93c5fd] hover:text-white hover:bg-[#172554] transition-colors cursor-pointer"
          >
            <TerminalSquare className="w-3.5 h-3.5" />
            UEFI GPT .img bruto (36 MB)
          </a>
          <a
            href="/api/source/download"
            target="_blank"
            rel="noopener noreferrer"
            onClick={() => markDownload('/api/source/download', 'aether-x86-source.zip')}
            className="inline-flex items-center justify-center gap-2 px-4 py-2 text-xs font-medium rounded-lg border border-[#1e2633] text-[#94a3b8] hover:text-[#e6edf3] hover:bg-[#1a2230] transition-colors cursor-pointer"
          >
            <Download className="w-3.5 h-3.5" />
            Baixar código-fonte (.zip)
          </a>
          <a
            href="/ota/ota-kit.zip"
            target="_blank"
            rel="noopener noreferrer"
            onClick={() => markDownload('/ota/ota-kit.zip', 'aether-ota-kit.zip')}
            className="inline-flex items-center justify-center gap-2 px-4 py-2 text-xs font-medium rounded-lg bg-[#052e16] border border-[#15803d] text-[#86efac] hover:bg-[#14532d] transition-colors cursor-pointer"
          >
            <Download className="w-3.5 h-3.5" />
            Baixar servidor OTA grátis (.zip)
          </a>
          <a
            href="/api/export/aether-linux.zip"
            target="_blank"
            rel="noopener noreferrer"
            onClick={() => markDownload('/api/export/aether-linux.zip', 'aether-custom-v4-kit.zip')}
            className="inline-flex items-center justify-center gap-2 px-4 py-2 text-xs font-medium rounded-lg bg-[#3b0764] border border-[#9333ea] text-[#e9d5ff] hover:bg-[#581c87] transition-colors cursor-pointer"
          >
            <Download className="w-3.5 h-3.5" />
            Aether Custom v4.0 (Nosso OS + Wine)
          </a>
        </div>

        <div className="p-5 flex flex-col gap-1.5 text-xs text-[#94a3b8]">
          <h2 className="text-sm font-semibold text-[#e6edf3] mb-1">Dicas rápidas</h2>
          <p>O sistema inicia em modo texto e carrega a interface gráfica VESA automaticamente.</p>
          <p>No desktop, abra Paint, Bloco de Notas, Minicraft, AetherChrome, Jogos XP ou Terminal.</p>
          <p>Para alterar o código, edite na aba Código-fonte e clique em Compilar.</p>
        </div>
      </aside>
    </div>
  );
}
