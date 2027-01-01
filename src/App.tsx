import { useCallback, useEffect, useState } from 'react';
import { Hammer, LogIn, LogOut } from 'lucide-react';
import type {
  AuditFinding,
  BuildResult,
  ImageVariant,
  SourceFileMeta,
  StudioTab,
  SystemInfo,
} from './types';
import { EmulatorView } from './components/EmulatorView';
import { Cs16RunnerView } from './components/Cs16RunnerView';
import { OtaGamesView } from './components/OtaGamesView';
import { MultiplayerView } from './components/MultiplayerView';
import { YouTubeBrowserView } from './components/YouTubeBrowserView';
import { SourceStudioView } from './components/SourceStudioView';
import { BuildView } from './components/BuildView';
import { AuditView } from './components/AuditView';
import { useFirebase } from './components/FirebaseProvider';

const NAV_ITEMS: { id: StudioTab; label: string }[] = [
  { id: 'emulator', label: 'Emulador' },
  { id: 'cs16', label: 'CS 1.6 Real' },
  { id: 'ota', label: 'OTA & Jogos' },
  { id: 'multiplayer', label: 'Multiplayer' },
  { id: 'youtube', label: 'Navegador' },
  { id: 'code', label: 'Código-fonte' },
  { id: 'build', label: 'Compilação' },
  { id: 'audit', label: 'Auditoria' },
];

export default function App() {
  const { user, authBusy, authError, clearAuthError, signInWithGoogle, signOutUser } = useFirebase();
  const [tab, setTab] = useState<StudioTab>('emulator');
  const [info, setInfo] = useState<SystemInfo | null>(null);
  const [files, setFiles] = useState<SourceFileMeta[]>([]);
  const [selectedFile, setSelectedFile] = useState('main.c');
  const [findings, setFindings] = useState<AuditFinding[]>([]);
  const [auditLoading, setAuditLoading] = useState(false);

  const [variant, setVariant] = useState<ImageVariant>('built');
  const [bootNonce, setBootNonce] = useState(0);

  const [isBuilding, setIsBuilding] = useState(false);
  const [lastBuild, setLastBuild] = useState<BuildResult | null>(null);
  const [buildBanner, setBuildBanner] = useState<{ ok: boolean; text: string } | null>(null);

  const loadMetadata = useCallback(async () => {
    try {
      const [infoRes, filesRes] = await Promise.all([
        fetch('/api/info'),
        fetch('/api/files'),
      ]);
      if (infoRes.ok) {
        const infoData: SystemInfo = await infoRes.json();
        setInfo(infoData);
        if (!infoData.hasBuiltImage && infoData.hasOrigImage) {
          setVariant('orig');
        }
      }
      if (filesRes.ok) {
        const filesData = await filesRes.json();
        const list: SourceFileMeta[] = Array.isArray(filesData.files) ? filesData.files : [];
        setFiles(list);
      }
    } catch {
      // keep existing UI state on transient error
    }
  }, []);

  const loadAudit = useCallback(async () => {
    setAuditLoading(true);
    try {
      const res = await fetch('/api/audit');
      if (res.ok) {
        const data = await res.json();
        setFindings(Array.isArray(data.findings) ? data.findings : []);
      }
    } finally {
      setAuditLoading(false);
    }
  }, []);

  useEffect(() => {
    void loadMetadata();
    void loadAudit();
  }, [loadMetadata, loadAudit]);

  const handleBuild = async (clean = false, switchToEmulator = false) => {
    if (isBuilding) return;
    setIsBuilding(true);
    setBuildBanner(null);
    try {
      const res = await fetch('/api/build', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ clean }),
      });
      const data: BuildResult = await res.json();
      setLastBuild(data);
      if (data.info) {
        setInfo(data.info);
      }
      void loadAudit();

      if (data.ok) {
        setBuildBanner({
          ok: true,
          text: `Compilação concluída em ${(data.durationMs / 1000).toFixed(1)}s (${data.warnings} aviso${data.warnings === 1 ? '' : 's'}).`,
        });
        if (switchToEmulator) {
          setVariant('built');
          setBootNonce((n) => n + 1);
          setTab('emulator');
        }
      } else {
        setBuildBanner({
          ok: false,
          text: `Falha na compilação (código ${data.exitCode}). Confira os erros na aba Compilação.`,
        });
        setTab('build');
      }
    } catch (err) {
      setBuildBanner({
        ok: false,
        text: err instanceof Error ? err.message : 'Erro ao executar compilação.',
      });
    } finally {
      setIsBuilding(false);
    }
  };

  const handleOpenFileFromAudit = (name: string) => {
    setSelectedFile(name);
    setTab('code');
  };

  return (
    <div className="min-h-screen flex flex-col bg-[#0b0e14] text-[#e6edf3]">
      {/* Strict 3-zone Top Bar Contract */}
      <header className="sticky top-0 z-20 h-14 px-6 border-b border-[#1e2633] bg-[#0b0e14]/95 backdrop-blur flex items-center justify-between gap-8">
        <button
          type="button"
          onClick={() => setTab('emulator')}
          className="text-base font-semibold tracking-tight text-[#e6edf3] whitespace-nowrap shrink-0 cursor-pointer"
        >
          Aether-x86 Studio
        </button>

        <nav className="flex items-center gap-6 overflow-x-auto" aria-label="Navegação principal">
          {NAV_ITEMS.map((item) => {
            const active = tab === item.id;
            return (
              <button
                key={item.id}
                type="button"
                onClick={() => setTab(item.id)}
                className={`relative py-4 text-sm font-medium transition-colors whitespace-nowrap shrink-0 cursor-pointer ${
                  active ? 'text-[#e6edf3]' : 'text-[#94a3b8] hover:text-[#e6edf3]'
                }`}
              >
                {item.label}
                {active && (
                  <span className="absolute left-0 right-0 bottom-0 h-0.5 bg-[#3b82f6]" />
                )}
              </button>
            );
          })}
        </nav>

        <div className="flex items-center gap-2 shrink-0">
          {user ? (
            <button
              type="button"
              disabled={authBusy}
              onClick={() => void signOutUser()}
              title={`Sair de ${user.email ?? 'conta'}`}
              className="inline-flex items-center gap-1.5 px-3 py-2 text-xs font-medium rounded-lg border border-[#2a3447] bg-[#111622] text-[#cbd5e1] hover:border-[#475569] transition-colors whitespace-nowrap shrink-0 cursor-pointer disabled:opacity-50"
            >
              <LogOut className="w-3.5 h-3.5" />
              <span className="hidden sm:inline max-w-[110px] truncate">
                {user.displayName?.split(' ')[0] || 'Conta'}
              </span>
            </button>
          ) : (
            <button
              type="button"
              disabled={authBusy}
              onClick={() => void signInWithGoogle()}
              className="inline-flex items-center gap-1.5 px-3 py-2 text-xs font-medium rounded-lg border border-[#2a3447] bg-[#111622] text-[#e6edf3] hover:border-[#3b82f6] transition-colors whitespace-nowrap shrink-0 cursor-pointer disabled:opacity-50"
            >
              <LogIn className="w-3.5 h-3.5" />
              <span className="hidden sm:inline">Entrar</span>
            </button>
          )}
          <button
            type="button"
            onClick={() => void handleBuild(false, tab === 'emulator')}
            disabled={isBuilding}
            className="inline-flex items-center gap-1.5 px-4 py-2 text-xs font-medium rounded-lg bg-[#2563eb] text-white hover:bg-[#1d4ed8] transition-colors disabled:opacity-50 whitespace-nowrap shrink-0 cursor-pointer"
          >
            <Hammer className="w-3.5 h-3.5" />
            {isBuilding ? 'Compilando...' : 'Compilar'}
          </button>
        </div>
      </header>

      {authError && (
        <div className="px-6 py-2 text-xs flex items-center justify-between border-b bg-[#450a0a]/60 border-[#7f1d1d]/60 text-[#fca5a5]">
          <span>Falha no login Google: {authError}</span>
          <button
            type="button"
            onClick={clearAuthError}
            className="underline hover:opacity-80 cursor-pointer whitespace-nowrap"
          >
            Fechar
          </button>
        </div>
      )}

      {buildBanner && (
        <div
          className={`px-6 py-2 text-xs flex items-center justify-between border-b ${
            buildBanner.ok
              ? 'bg-[#052e16]/60 border-[#14532d]/60 text-[#86efac]'
              : 'bg-[#450a0a]/60 border-[#7f1d1d]/60 text-[#fca5a5]'
          }`}
        >
          <span>{buildBanner.text}</span>
          <button
            type="button"
            onClick={() => setBuildBanner(null)}
            className="underline hover:opacity-80 cursor-pointer whitespace-nowrap"
          >
            Fechar
          </button>
        </div>
      )}

      <main className="flex-1 w-full max-w-[1440px] mx-auto px-6 py-6">
        {tab === 'emulator' && (
          <EmulatorView
            info={info}
            variant={variant}
            onChangeVariant={(v) => setVariant(v)}
            bootNonce={bootNonce}
            onOpenBuild={() => setTab('build')}
            onOpenAudit={() => setTab('audit')}
          />
        )}

        {tab === 'cs16' && <Cs16RunnerView />}

        {tab === 'ota' && <OtaGamesView />}

        {tab === 'multiplayer' && <MultiplayerView />}

        {tab === 'youtube' && (
          <YouTubeBrowserView
            onBootEmulator={() => {
              setVariant('built');
              setBootNonce((n) => n + 1);
              setTab('emulator');
            }}
          />
        )}

        {tab === 'code' && (
          <SourceStudioView
            files={files}
            selectedFile={selectedFile}
            onSelectFile={(name) => setSelectedFile(name)}
            onBuildAndBoot={() => void handleBuild(false, true)}
            isBuilding={isBuilding}
          />
        )}

        {tab === 'build' && (
          <BuildView
            info={info}
            lastBuild={lastBuild}
            isBuilding={isBuilding}
            onBuild={(clean) => void handleBuild(clean, false)}
            onBootBuilt={() => {
              setVariant('built');
              setBootNonce((n) => n + 1);
              setTab('emulator');
            }}
          />
        )}

        {tab === 'audit' && (
          <AuditView
            findings={findings}
            loading={auditLoading}
            onOpenFile={handleOpenFileFromAudit}
          />
        )}
      </main>
    </div>
  );
}
