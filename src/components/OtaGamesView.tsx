import { useCallback, useEffect, useMemo, useState } from 'react';
import {
  Check,
  CloudUpload,
  Copy,
  Download,
  Gamepad2,
  HardDriveDownload,
  Library,
  LogIn,
  RefreshCw,
  Search,
  Server,
  Trash2,
} from 'lucide-react';
import {
  collection,
  deleteDoc,
  doc,
  getDocs,
  increment,
  limit,
  query,
  serverTimestamp,
  setDoc,
  updateDoc,
  where,
  writeBatch,
} from 'firebase/firestore';
import { OperationType, db, handleFirestoreError, isQuotaError } from '../firebase';
import { useFirebase } from './FirebaseProvider';
import {
  CATEGORY_LABELS,
  DEFAULT_SEED_GAMES,
  filterGames,
  formatFileSize,
  isValidCrc32,
  isValidOtaUrl,
  isValidVersion,
  toReleaseId,
  type FirestoreGameItem,
  type FirestoreOtaRelease,
  type GameCategory,
  type OtaStatusInfo,
  type ServerGameInfo,
} from '../utils/gamesCatalog';
import { copyTextReliable, ensureDownloadParam } from '../utils/download';
import { DownloadHelperBanner, type ActiveDownloadTarget } from './DownloadHelperBanner';

type SubTab = 'ota' | 'games';

interface LibraryEntry {
  id: string;
  gameId: string;
  title: string;
  fileName: string;
  downloadUrl: string;
}

export function OtaGamesView() {
  const { authReady, user, isAdmin, signInWithGoogle, authBusy } = useFirebase();
  const [subTab, setSubTab] = useState<SubTab>('ota');

  // Local server data
  const [otaStatus, setOtaStatus] = useState<OtaStatusInfo | null>(null);
  const [serverGames, setServerGames] = useState<ServerGameInfo[]>([]);
  const [loadingLocal, setLoadingLocal] = useState(true);

  // Firebase data
  const [releases, setReleases] = useState<FirestoreOtaRelease[]>([]);
  const [cloudGames, setCloudGames] = useState<FirestoreGameItem[]>([]);
  const [library, setLibrary] = useState<LibraryEntry[]>([]);
  const [loadingCloud, setLoadingCloud] = useState(false);

  // UI controls
  const [searchQuery, setSearchQuery] = useState('');
  const [selectedCategory, setSelectedCategory] = useState<GameCategory | 'todos'>('todos');
  const [copiedUrl, setCopiedUrl] = useState(false);
  const [statusMsg, setStatusMsg] = useState<{ ok: boolean; text: string } | null>(null);
  const [busyAction, setBusyAction] = useState(false);
  const [dlTarget, setDlTarget] = useState<ActiveDownloadTarget | null>(null);

  const markDownload = useCallback((url: string, fileName: string) => {
    setDlTarget({ url, fileName });
  }, []);

  // Admin publish OTA form
  const [releaseVersion, setReleaseVersion] = useState('');
  const [releaseCode, setReleaseCode] = useState('');
  const [releaseChannel, setReleaseChannel] = useState<'stable' | 'beta'>('stable');
  const [releaseChangelog, setReleaseChangelog] = useState('');

  const loadLocalData = useCallback(async () => {
    setLoadingLocal(true);
    try {
      const [otaRes, gamesRes] = await Promise.all([
        fetch('/api/ota/status'),
        fetch('/api/games'),
      ]);
      if (otaRes.ok) {
        const data = await otaRes.json();
        if (data.ok && data.ota) {
          const info: OtaStatusInfo = data.ota;
          setOtaStatus(info);
          setReleaseVersion((prev) => prev || info.version);
          setReleaseCode((prev) => prev || String(info.code));
          setReleaseChangelog((prev) => prev || info.changelog);
        }
      }
      if (gamesRes.ok) {
        const data = await gamesRes.json();
        if (data.ok && Array.isArray(data.games)) {
          setServerGames(data.games);
        }
      }
    } catch {
      setStatusMsg({ ok: false, text: 'Não foi possível carregar dados locais do servidor.' });
    } finally {
      setLoadingLocal(false);
    }
  }, []);

  const loadCloudData = useCallback(async () => {
    setLoadingCloud(true);
    try {
      const relPath = 'ota_releases';
      const relQ = query(collection(db, relPath), where('isPublic', '==', true), limit(25));
      const relSnap = await getDocs(relQ).catch((err) =>
        handleFirestoreError(err, OperationType.LIST, relPath)
      );
      const relList: FirestoreOtaRelease[] = relSnap.docs.map((d) => {
        const v = d.data();
        return {
          id: d.id,
          releaseId: String(v.releaseId ?? d.id),
          code: Number(v.code ?? 0),
          version: String(v.version ?? ''),
          channel: v.channel === 'beta' ? 'beta' : 'stable',
          changelog: String(v.changelog ?? ''),
          kernelUrl: String(v.kernelUrl ?? '/ota/kernel.bin'),
          apkgUrl: String(v.apkgUrl ?? '/ota/apkg.bin'),
          kernelCrc32: String(v.kernelCrc32 ?? '00000000'),
          apkgCrc32: String(v.apkgCrc32 ?? '00000000'),
          kernelSize: Number(v.kernelSize ?? 0),
          apkgSize: Number(v.apkgSize ?? 0),
          isPublic: Boolean(v.isPublic),
          publishedBy: String(v.publishedBy ?? ''),
        };
      });
      relList.sort((a, b) => b.code - a.code);
      setReleases(relList);

      const gamePath = 'games_catalog';
      const gameQ = query(collection(db, gamePath), where('isPublic', '==', true), limit(30));
      const gameSnap = await getDocs(gameQ).catch((err) =>
        handleFirestoreError(err, OperationType.LIST, gamePath)
      );
      const gameList: FirestoreGameItem[] = gameSnap.docs.map((d) => {
        const v = d.data();
        return {
          id: d.id,
          title: String(v.title ?? ''),
          category: (v.category as GameCategory) ?? 'pacote',
          repo: String(v.repo ?? ''),
          description: String(v.description ?? ''),
          fileName: String(v.fileName ?? ''),
          downloadUrl: String(v.downloadUrl ?? ''),
          sizeBytes: Number(v.sizeBytes ?? 0),
          version: String(v.version ?? '1.0.0'),
          downloadsCount: Number(v.downloadsCount ?? 0),
          isPublic: Boolean(v.isPublic),
          publishedBy: String(v.publishedBy ?? ''),
        };
      });
      setCloudGames(gameList);
    } catch (err) {
      if (isQuotaError(err)) {
        setStatusMsg({
          ok: false,
          text: 'Cota diária do Firestore atingida. Downloads diretos do servidor continuam funcionando.',
        });
      }
    } finally {
      setLoadingCloud(false);
    }
  }, []);

  const loadUserLibrary = useCallback(async (uid: string) => {
    const libPath = `users/${uid}/library`;
    try {
      const snap = await getDocs(query(collection(db, libPath), limit(30)));
      setLibrary(
        snap.docs.map((d) => {
          const v = d.data();
          return {
            id: d.id,
            gameId: String(v.gameId ?? d.id),
            title: String(v.title ?? ''),
            fileName: String(v.fileName ?? ''),
            downloadUrl: String(v.downloadUrl ?? ''),
          };
        })
      );
    } catch (err) {
      handleFirestoreError(err, OperationType.LIST, libPath);
    }
  }, []);

  useEffect(() => {
    void loadLocalData();
  }, [loadLocalData]);

  useEffect(() => {
    if (!authReady) return;
    void loadCloudData();
  }, [authReady, loadCloudData]);

  useEffect(() => {
    if (!authReady || !user) {
      setLibrary([]);
      return;
    }
    void loadUserLibrary(user.uid);
  }, [authReady, user, loadUserLibrary]);

  const handlePublishRelease = async () => {
    if (!user || !isAdmin || !otaStatus) return;
    const ver = releaseVersion.trim();
    const code = Number(releaseCode);
    const changelog = releaseChangelog.trim().slice(0, 240);

    if (!isValidVersion(ver)) {
      setStatusMsg({ ok: false, text: 'Versão inválida. Use formato como 3.14.0.' });
      return;
    }
    if (!Number.isInteger(code) || code < 1 || code > 999999) {
      setStatusMsg({ ok: false, text: 'Código de build deve ser um inteiro entre 1 e 999999.' });
      return;
    }
    if (!changelog) {
      setStatusMsg({ ok: false, text: 'Informe o changelog da release.' });
      return;
    }
    if (!isValidCrc32(otaStatus.kernelCrc32) || !isValidCrc32(otaStatus.apkgCrc32)) {
      setStatusMsg({ ok: false, text: 'CRC32 inválido nos binários atuais.' });
      return;
    }
    if (!isValidOtaUrl(otaStatus.kernelUrl) || !isValidOtaUrl(otaStatus.apkgUrl)) {
      setStatusMsg({ ok: false, text: 'URLs de download OTA inválidas.' });
      return;
    }

    const releaseId = toReleaseId(ver, code);
    const path = `ota_releases/${releaseId}`;
    setBusyAction(true);
    setStatusMsg(null);
    try {
      await setDoc(doc(db, 'ota_releases', releaseId), {
        releaseId,
        code,
        version: ver,
        channel: releaseChannel,
        changelog,
        kernelUrl: otaStatus.kernelUrl,
        apkgUrl: otaStatus.apkgUrl,
        kernelCrc32: otaStatus.kernelCrc32,
        apkgCrc32: otaStatus.apkgCrc32,
        kernelSize: otaStatus.kernelSize,
        apkgSize: otaStatus.apkgSize,
        isPublic: true,
        publishedBy: user.uid,
        createdAt: serverTimestamp(),
        updatedAt: serverTimestamp(),
      });
      setStatusMsg({ ok: true, text: `Release v${ver} (Build ${code}) publicada no Firebase.` });
      await loadCloudData();
    } catch (err) {
      handleFirestoreError(err, OperationType.CREATE, path);
    } finally {
      setBusyAction(false);
    }
  };

  const handleDeleteRelease = async (id: string) => {
    if (!user || !isAdmin) return;
    setBusyAction(true);
    try {
      await deleteDoc(doc(db, 'ota_releases', id));
      setReleases((prev) => prev.filter((r) => r.id !== id));
      setStatusMsg({ ok: true, text: `Release ${id} removida.` });
    } catch (err) {
      handleFirestoreError(err, OperationType.DELETE, `ota_releases/${id}`);
    } finally {
      setBusyAction(false);
    }
  };

  const handleSeedCatalog = async () => {
    if (!user || !isAdmin) return;
    setBusyAction(true);
    setStatusMsg(null);
    try {
      const batch = writeBatch(db);
      for (const spec of DEFAULT_SEED_GAMES) {
        const disk = serverGames.find((g) => g.fileName === spec.fileName);
        const sizeBytes = disk?.sizeBytes && disk.sizeBytes > 0 ? disk.sizeBytes : 1024;
        batch.set(doc(db, 'games_catalog', spec.id), {
          title: spec.title.slice(0, 60),
          category: spec.category,
          repo: spec.repo.slice(0, 120),
          description: spec.description.slice(0, 240),
          fileName: spec.fileName,
          downloadUrl: spec.downloadUrl,
          sizeBytes,
          version: spec.version.slice(0, 20),
          downloadsCount: 0,
          isPublic: true,
          publishedBy: user.uid,
          createdAt: serverTimestamp(),
          updatedAt: serverTimestamp(),
        });
      }
      await batch.commit();
      setStatusMsg({
        ok: true,
        text: `${DEFAULT_SEED_GAMES.length} jogos publicados no catálogo do Firebase.`,
      });
      await loadCloudData();
    } catch (err) {
      handleFirestoreError(err, OperationType.WRITE, 'games_catalog');
    } finally {
      setBusyAction(false);
    }
  };

  const mergedGames = useMemo(() => {
    const cloudMap = new Map<string, FirestoreGameItem>();
    for (const c of cloudGames) cloudMap.set(c.id, c);

    return serverGames.map((g) => {
      const cloud = cloudMap.get(g.id);
      return {
        ...g,
        downloadsCount: cloud?.downloadsCount ?? 0,
        inCloud: Boolean(cloud),
      };
    });
  }, [cloudGames, serverGames]);

  const filteredGames = useMemo(
    () => filterGames(mergedGames, searchQuery, selectedCategory),
    [mergedGames, searchQuery, selectedCategory]
  );

  const handleTrackDownload = async (game: {
    id: string;
    title: string;
    fileName: string;
    downloadUrl: string;
    inCloud: boolean;
  }) => {
    if (!user || !user.emailVerified) return;
    try {
      if (game.inCloud) {
        await updateDoc(doc(db, 'games_catalog', game.id), {
          downloadsCount: increment(1),
          updatedAt: serverTimestamp(),
        });
        setCloudGames((prev) =>
          prev.map((c) => (c.id === game.id ? { ...c, downloadsCount: c.downloadsCount + 1 } : c))
        );
      }
      await setDoc(doc(db, 'users', user.uid, 'library', game.id), {
        userId: user.uid,
        gameId: game.id,
        title: game.title.slice(0, 60),
        fileName: game.fileName,
        downloadUrl: game.downloadUrl,
        downloadedAt: serverTimestamp(),
      });
      setLibrary((prev) => {
        const next = prev.filter((item) => item.id !== game.id);
        return [
          {
            id: game.id,
            gameId: game.id,
            title: game.title,
            fileName: game.fileName,
            downloadUrl: game.downloadUrl,
          },
          ...next,
        ];
      });
    } catch (err) {
      // Never block the user's file download; surface quota cleanly
      if (isQuotaError(err)) {
        setStatusMsg({ ok: false, text: 'Cota diária do Firestore atingida ao salvar histórico.' });
      }
    }
  };

  const manifestUrl = `${window.location.origin}/ota/manifest.txt`;

  return (
    <div className="space-y-6">
      {/* Header + Sub-tabs */}
      <div className="flex flex-wrap items-center justify-between gap-4 border-b border-[#1e2633] pb-4">
        <div>
          <h1 className="text-xl font-semibold text-[#e6edf3] flex items-center gap-2.5">
            {subTab === 'ota' ? (
              <Server className="w-5 h-5 text-[#3b82f6]" />
            ) : (
              <Gamepad2 className="w-5 h-5 text-[#3b82f6]" />
            )}
            Servidor OTA Firebase &amp; Loja de Jogos
          </h1>
          <p className="text-sm text-[#94a3b8] mt-1">
            Gerencie releases Over-The-Air no Firestore e baixe os binários reais (.AEX e .WAD) do Aether-x86.
          </p>
        </div>

        <div className="flex items-center gap-2">
          <button
            type="button"
            onClick={() => setSubTab('ota')}
            className={`px-3.5 py-2 rounded-lg text-xs font-medium border transition-colors cursor-pointer ${
              subTab === 'ota'
                ? 'bg-[#2563eb] border-[#3b82f6] text-white'
                : 'bg-[#111622] border-[#1e2633] text-[#cbd5e1] hover:border-[#334155]'
            }`}
          >
            Servidor OTA
          </button>
          <button
            type="button"
            onClick={() => setSubTab('games')}
            className={`px-3.5 py-2 rounded-lg text-xs font-medium border transition-colors cursor-pointer ${
              subTab === 'games'
                ? 'bg-[#2563eb] border-[#3b82f6] text-white'
                : 'bg-[#111622] border-[#1e2633] text-[#cbd5e1] hover:border-[#334155]'
            }`}
          >
            Baixar Jogos ({serverGames.length})
          </button>
          <button
            type="button"
            onClick={() => {
              void loadLocalData();
              void loadCloudData();
            }}
            aria-label="Atualizar dados"
            className="p-2 rounded-lg border border-[#1e2633] bg-[#111622] text-[#cbd5e1] hover:bg-[#1e2633] cursor-pointer"
          >
            <RefreshCw className={`w-4 h-4 ${loadingLocal || loadingCloud ? 'animate-spin' : ''}`} />
          </button>
        </div>
      </div>

      {statusMsg && (
        <div
          className={`px-4 py-2.5 rounded-lg border text-xs flex items-center justify-between ${
            statusMsg.ok
              ? 'border-[#14532d]/70 bg-[#052e16]/60 text-[#86efac]'
              : 'border-[#7f1d1d]/70 bg-[#450a0a]/50 text-[#fca5a5]'
          }`}
        >
          <span>{statusMsg.text}</span>
          <button
            type="button"
            onClick={() => setStatusMsg(null)}
            className="underline cursor-pointer"
          >
            Fechar
          </button>
        </div>
      )}

      {dlTarget && (
        <div className="sticky top-3 z-20 shadow-lg rounded-lg">
          <DownloadHelperBanner
            target={dlTarget}
            onDismiss={() => setDlTarget(null)}
          />
        </div>
      )}

      {/* ============ SUB-TAB: SERVIDOR OTA (FIREBASE) ============ */}
      {subTab === 'ota' && (
        <div className="grid grid-cols-1 lg:grid-cols-12 gap-6">
          {/* Current Build Panel */}
          <div className="lg:col-span-5 space-y-4">
            <div className="rounded-xl border border-[#1e2633] bg-[#111622] p-5 space-y-4">
              <div className="flex items-center justify-between">
                <h2 className="text-sm font-semibold text-[#e6edf3]">Build Atual do Servidor</h2>
                {otaStatus && (
                  <span className="font-mono text-xs text-[#38bdf8]">
                    v{otaStatus.version} · #{otaStatus.code}
                  </span>
                )}
              </div>

              {loadingLocal && !otaStatus ? (
                <p className="text-xs text-[#94a3b8]">Lendo manifest e CRC32...</p>
              ) : otaStatus ? (
                <>
                  <div className="grid grid-cols-2 gap-3 text-xs">
                    <div className="p-3 rounded-lg bg-[#0b0e14] border border-[#1e2633]">
                      <div className="text-[#94a3b8]">kernel.bin</div>
                      <div className="text-sm font-semibold text-[#e6edf3] mt-0.5 tabular-nums">
                        {formatFileSize(otaStatus.kernelSize)}
                      </div>
                      <div className="font-mono text-[11px] text-[#38bdf8] mt-1">
                        CRC {otaStatus.kernelCrc32}
                      </div>
                    </div>
                    <div className="p-3 rounded-lg bg-[#0b0e14] border border-[#1e2633]">
                      <div className="text-[#94a3b8]">apkg.bin</div>
                      <div className="text-sm font-semibold text-[#e6edf3] mt-0.5 tabular-nums">
                        {formatFileSize(otaStatus.apkgSize)}
                      </div>
                      <div className="font-mono text-[11px] text-[#38bdf8] mt-1">
                        CRC {otaStatus.apkgCrc32}
                      </div>
                    </div>
                  </div>

                  <div className="space-y-1.5">
                    <label className="text-[11px] text-[#94a3b8] block">
                      URL para o app USB &amp; Update no Aether-x86 OS
                    </label>
                    <div className="flex items-center gap-2">
                      <input
                        type="text"
                        readOnly
                        value={manifestUrl}
                        aria-label="URL do manifest OTA"
                        className="flex-1 px-3 py-2 rounded-lg border border-[#2a3447] bg-[#0b0e14] font-mono text-xs text-[#e6edf3]"
                      />
                      <button
                        type="button"
                        onClick={() => {
                          void copyTextReliable(manifestUrl).then((ok) => {
                            if (ok) {
                              setCopiedUrl(true);
                              window.setTimeout(() => setCopiedUrl(false), 1600);
                            }
                          });
                        }}
                        className="px-3 py-2 rounded-lg border border-[#2a3447] bg-[#1e293b] hover:bg-[#334155] text-xs text-[#e6edf3] inline-flex items-center gap-1.5 cursor-pointer"
                      >
                        {copiedUrl ? <Check className="w-3.5 h-3.5 text-[#22c55e]" /> : <Copy className="w-3.5 h-3.5" />}
                        {copiedUrl ? 'Copiado' : 'Copiar'}
                      </button>
                    </div>
                  </div>

                  <div className="grid grid-cols-2 gap-2 pt-1">
                    <a
                      href="/ota/manifest.txt?download=1"
                      target="_blank"
                      rel="noopener noreferrer"
                      onClick={() => markDownload('/ota/manifest.txt?download=1', 'manifest.txt')}
                      className="px-3 py-2 rounded-lg border border-[#2a3447] bg-[#0b0e14] hover:border-[#3b82f6] text-xs text-[#e6edf3] text-center cursor-pointer"
                    >
                      manifest.txt
                    </a>
                    <a
                      href="/ota/ota-kit.zip"
                      target="_blank"
                      rel="noopener noreferrer"
                      onClick={() => markDownload('/ota/ota-kit.zip', 'aether-ota-kit.zip')}
                      className="px-3 py-2 rounded-lg bg-[#16a34a] hover:bg-[#15803d] text-xs font-medium text-white text-center inline-flex items-center justify-center gap-1.5 cursor-pointer"
                    >
                      <HardDriveDownload className="w-3.5 h-3.5" />
                      Kit OTA (.zip)
                    </a>
                    <a
                      href="/ota/kernel.bin?download=1"
                      target="_blank"
                      rel="noopener noreferrer"
                      onClick={() => markDownload('/ota/kernel.bin?download=1', 'kernel.bin')}
                      className="px-3 py-2 rounded-lg border border-[#2a3447] bg-[#0b0e14] hover:border-[#3b82f6] text-xs text-[#cbd5e1] text-center cursor-pointer"
                    >
                      Baixar kernel.bin
                    </a>
                    <a
                      href="/ota/apkg.bin?download=1"
                      target="_blank"
                      rel="noopener noreferrer"
                      onClick={() => markDownload('/ota/apkg.bin?download=1', 'apkg.bin')}
                      className="px-3 py-2 rounded-lg border border-[#2a3447] bg-[#0b0e14] hover:border-[#3b82f6] text-xs text-[#cbd5e1] text-center cursor-pointer"
                    >
                      Baixar apkg.bin
                    </a>
                  </div>
                </>
              ) : (
                <p className="text-xs text-[#fca5a5]">Arquivos OTA não encontrados no servidor.</p>
              )}
            </div>

            {/* Admin Publish Form */}
            <div className="rounded-xl border border-[#1e2633] bg-[#111622] p-5 space-y-3">
              <div className="flex items-center gap-2">
                <CloudUpload className="w-4 h-4 text-[#3b82f6]" />
                <h2 className="text-sm font-semibold text-[#e6edf3]">Publicar Release no Firebase</h2>
              </div>

              {!user ? (
                <div className="space-y-3">
                  <p className="text-xs text-[#94a3b8]">
                    Entre com a conta Google de administrador para publicar novas versões OTA no Firestore.
                  </p>
                  <button
                    type="button"
                    disabled={authBusy}
                    onClick={() => void signInWithGoogle()}
                    className="inline-flex items-center gap-2 px-4 py-2 rounded-lg bg-[#2563eb] hover:bg-[#1d4ed8] text-xs font-medium text-white cursor-pointer disabled:opacity-50"
                  >
                    <LogIn className="w-3.5 h-3.5" />
                    Entrar com Google
                  </button>
                </div>
              ) : !isAdmin ? (
                <p className="text-xs text-[#94a3b8]">
                  Você está conectado como <span className="text-[#e6edf3]">{user.email}</span>. Somente o administrador pode publicar ou remover releases OTA.
                </p>
              ) : (
                <div className="space-y-3">
                  <div className="grid grid-cols-3 gap-2">
                    <div>
                      <label htmlFor="ota-version" className="block text-[11px] text-[#94a3b8] mb-1">
                        Versão
                      </label>
                      <input
                        id="ota-version"
                        type="text"
                        maxLength={24}
                        value={releaseVersion}
                        onChange={(e) => setReleaseVersion(e.target.value)}
                        className="w-full px-2.5 py-1.5 rounded-lg border border-[#2a3447] bg-[#0b0e14] text-xs font-mono text-[#e6edf3]"
                        placeholder="3.14.0"
                      />
                    </div>
                    <div>
                      <label htmlFor="ota-code" className="block text-[11px] text-[#94a3b8] mb-1">
                        Build Code
                      </label>
                      <input
                        id="ota-code"
                        type="number"
                        min={1}
                        max={999999}
                        value={releaseCode}
                        onChange={(e) => setReleaseCode(e.target.value)}
                        className="w-full px-2.5 py-1.5 rounded-lg border border-[#2a3447] bg-[#0b0e14] text-xs font-mono text-[#e6edf3]"
                        placeholder="420"
                      />
                    </div>
                    <div>
                      <label htmlFor="ota-channel" className="block text-[11px] text-[#94a3b8] mb-1">
                        Canal
                      </label>
                      <select
                        id="ota-channel"
                        value={releaseChannel}
                        onChange={(e) =>
                          setReleaseChannel(e.target.value === 'beta' ? 'beta' : 'stable')
                        }
                        className="w-full px-2.5 py-1.5 rounded-lg border border-[#2a3447] bg-[#0b0e14] text-xs text-[#e6edf3]"
                      >
                        <option value="stable">Estável</option>
                        <option value="beta">Beta</option>
                      </select>
                    </div>
                  </div>
                  <div>
                    <label htmlFor="ota-changelog" className="block text-[11px] text-[#94a3b8] mb-1">
                      Notas da versão (máx. 240 caracteres)
                    </label>
                    <textarea
                      id="ota-changelog"
                      rows={2}
                      maxLength={240}
                      value={releaseChangelog}
                      onChange={(e) => setReleaseChangelog(e.target.value)}
                      className="w-full px-2.5 py-1.5 rounded-lg border border-[#2a3447] bg-[#0b0e14] text-xs text-[#e6edf3] resize-none"
                    />
                  </div>
                  <button
                    type="button"
                    disabled={busyAction || !otaStatus}
                    onClick={() => void handlePublishRelease()}
                    className="w-full py-2 rounded-lg bg-[#2563eb] hover:bg-[#1d4ed8] text-xs font-medium text-white cursor-pointer disabled:opacity-50"
                  >
                    {busyAction ? 'Publicando...' : 'Publicar Release no Firestore'}
                  </button>
                </div>
              )}
            </div>
          </div>

          {/* Firestore OTA Release History */}
          <div className="lg:col-span-7 rounded-xl border border-[#1e2633] bg-[#111622] p-5 flex flex-col">
            <div className="flex items-center justify-between border-b border-[#1e2633] pb-3 mb-4">
              <h2 className="text-sm font-semibold text-[#e6edf3]">
                Histórico de Releases no Firebase ({releases.length})
              </h2>
              <span className="text-[11px] text-[#64748b]">Coleção: ota_releases</span>
            </div>

            {releases.length === 0 ? (
              <div className="flex-1 flex flex-col justify-between gap-4 py-4">
                <div className="text-center py-6 px-4 text-xs text-[#94a3b8] space-y-1.5">
                  <p>Nenhuma release publicada no Firestore ainda.</p>
                  <p className="text-[#64748b]">
                    {isAdmin
                      ? 'Use o formulário ao lado para publicar a build atual.'
                      : 'Os arquivos diretos ao lado (/ota/manifest.txt, kernel.bin e apkg.bin) já estão ativos.'}
                  </p>
                </div>
                {otaStatus && (
                  <div className="rounded-lg border border-[#1e2633] bg-[#0b0e14] p-4 space-y-2">
                    <div className="text-[11px] font-medium text-[#94a3b8]">
                      Prévia ativa de /ota/manifest.txt
                    </div>
                    <pre className="font-mono text-[11px] leading-relaxed text-[#38bdf8] whitespace-pre-wrap break-all">
                      {otaStatus.manifestText}
                    </pre>
                  </div>
                )}
              </div>
            ) : (
              <div className="space-y-3 overflow-y-auto max-h-[520px] pr-1">
                {releases.map((rel) => (
                  <div
                    key={rel.id}
                    className="p-4 rounded-lg border border-[#1e2633] bg-[#0b0e14] space-y-2"
                  >
                    <div className="flex flex-wrap items-center justify-between gap-2">
                      <div className="flex items-center gap-2.5">
                        <span className="font-mono text-sm font-semibold text-[#38bdf8]">
                          v{rel.version}
                        </span>
                        <span className="text-xs text-[#94a3b8] tabular-nums">
                          Build {rel.code}
                        </span>
                        <span className="text-[11px] text-[#94a3b8]">
                          · {rel.channel === 'beta' ? 'Beta' : 'Estável'}
                        </span>
                      </div>
                      <div className="flex items-center gap-2">
                        <a
                          href={ensureDownloadParam(rel.kernelUrl)}
                          target="_blank"
                          rel="noopener noreferrer"
                          onClick={() => markDownload(ensureDownloadParam(rel.kernelUrl), 'kernel.bin')}
                          className="text-xs text-[#60a5fa] hover:underline cursor-pointer"
                        >
                          kernel.bin
                        </a>
                        <a
                          href={ensureDownloadParam(rel.apkgUrl)}
                          target="_blank"
                          rel="noopener noreferrer"
                          onClick={() => markDownload(ensureDownloadParam(rel.apkgUrl), 'apkg.bin')}
                          className="text-xs text-[#60a5fa] hover:underline cursor-pointer"
                        >
                          apkg.bin
                        </a>
                        {isAdmin && (
                          <button
                            type="button"
                            disabled={busyAction}
                            onClick={() => void handleDeleteRelease(rel.id)}
                            aria-label={`Remover release ${rel.version}`}
                            className="p-1 text-[#94a3b8] hover:text-[#fca5a5] cursor-pointer"
                          >
                            <Trash2 className="w-3.5 h-3.5" />
                          </button>
                        )}
                      </div>
                    </div>
                    <p className="text-xs text-[#cbd5e1]">{rel.changelog}</p>
                    <div className="flex flex-wrap gap-4 font-mono text-[11px] text-[#64748b] tabular-nums">
                      <span>Kernel: {formatFileSize(rel.kernelSize)} · CRC {rel.kernelCrc32}</span>
                      <span>APKG: {formatFileSize(rel.apkgSize)} · CRC {rel.apkgCrc32}</span>
                    </div>
                  </div>
                ))}
              </div>
            )}
          </div>
        </div>
      )}

      {/* ============ SUB-TAB: BAIXAR JOGOS (CATALOG + FIREBASE) ============ */}
      {subTab === 'games' && (
        <div className="space-y-5">
          {/* Search + Filters + Admin Seed */}
          <div className="flex flex-wrap items-center justify-between gap-3 rounded-xl border border-[#1e2633] bg-[#111622] p-4">
            <div className="flex flex-wrap items-center gap-3 flex-1 min-w-[260px]">
              <div className="relative flex-1 min-w-[200px] max-w-sm">
                <Search className="w-4 h-4 text-[#64748b] absolute left-3 top-1/2 -translate-y-1/2" />
                <input
                  type="text"
                  value={searchQuery}
                  onChange={(e) => setSearchQuery(e.target.value)}
                  placeholder="Buscar jogo ou arquivo (.AEX, .WAD)..."
                  aria-label="Buscar jogos"
                  className="w-full pl-9 pr-3 py-2 rounded-lg border border-[#2a3447] bg-[#0b0e14] text-xs text-[#e6edf3] focus:outline-none focus:border-[#3b82f6]"
                />
              </div>

              <select
                value={selectedCategory}
                onChange={(e) => setSelectedCategory(e.target.value as GameCategory | 'todos')}
                aria-label="Filtrar por categoria"
                className="pl-3 pr-8 py-2 rounded-lg border border-[#2a3447] bg-[#0b0e14] text-xs text-[#e6edf3] cursor-pointer"
              >
                <option value="todos">Todas as categorias</option>
                {(Object.keys(CATEGORY_LABELS) as GameCategory[]).map((cat) => (
                  <option key={cat} value={cat}>
                    {CATEGORY_LABELS[cat]}
                  </option>
                ))}
              </select>
            </div>

            <div className="flex items-center gap-3 text-xs text-[#94a3b8] tabular-nums">
              <span>
                {filteredGames.length} {filteredGames.length === 1 ? 'pacote' : 'pacotes'}
              </span>
              {isAdmin && cloudGames.length === 0 && (
                <button
                  type="button"
                  disabled={busyAction}
                  onClick={() => void handleSeedCatalog()}
                  className="px-3.5 py-2 rounded-lg bg-[#16a34a] hover:bg-[#15803d] text-xs font-medium text-white cursor-pointer disabled:opacity-50"
                >
                  Sincronizar 8 Jogos no Firebase
                </button>
              )}
            </div>
          </div>

          {/* Saved User Library */}
          {user && library.length > 0 && (
            <div className="rounded-xl border border-[#1e2633] bg-[#111622] p-4 space-y-2.5">
              <div className="flex items-center gap-2 text-xs font-semibold text-[#e6edf3]">
                <Library className="w-4 h-4 text-[#3b82f6]" />
                Sua Biblioteca Salva ({library.length})
              </div>
              <div className="flex flex-wrap gap-2">
                {library.map((item) => (
                  <a
                    key={item.id}
                    href={item.downloadUrl}
                    target="_blank"
                    rel="noopener noreferrer"
                    onClick={() => markDownload(item.downloadUrl, item.fileName)}
                    className="px-3 py-1.5 rounded-lg border border-[#2a3447] bg-[#0b0e14] hover:border-[#3b82f6] text-xs text-[#cbd5e1] inline-flex items-center gap-1.5 cursor-pointer"
                  >
                    <Download className="w-3 h-3 text-[#38bdf8]" />
                    {item.title}
                  </a>
                ))}
              </div>
            </div>
          )}

          {/* Games Grid */}
          {filteredGames.length === 0 ? (
            <div className="rounded-xl border border-[#1e2633] bg-[#111622] p-10 text-center text-xs text-[#94a3b8]">
              Nenhum jogo encontrado para o filtro atual.
            </div>
          ) : (
            <div className="grid grid-cols-1 md:grid-cols-2 lg:grid-cols-3 gap-4">
              {filteredGames.map((game) => (
                <div
                  key={game.id}
                  className="rounded-xl border border-[#1e2633] bg-[#111622] p-4 flex flex-col justify-between gap-3"
                >
                  <div className="space-y-1.5">
                    <div className="flex items-start justify-between gap-2">
                      <div>
                        <h3 className="text-sm font-semibold text-[#e6edf3]">{game.title}</h3>
                        <p className="text-[11px] font-mono text-[#64748b]">{game.repo}</p>
                      </div>
                      <span className="text-[11px] text-[#94a3b8] shrink-0">
                        {CATEGORY_LABELS[game.category]}
                      </span>
                    </div>
                    <p className="text-xs text-[#94a3b8] leading-relaxed">{game.description}</p>
                  </div>

                  <div className="space-y-2.5 pt-2 border-t border-[#1e2633]">
                    <div className="flex items-center justify-between text-[11px] font-mono text-[#64748b] tabular-nums">
                      <span>
                        {game.fileName} · {formatFileSize(game.sizeBytes)}
                      </span>
                      <span>
                        {game.inCloud ? `${game.downloadsCount} downloads` : `v${game.version}`}
                      </span>
                    </div>
                    {game.available ? (
                      <a
                        href={game.downloadUrl}
                        target="_blank"
                        rel="noopener noreferrer"
                        onClick={() => {
                          void handleTrackDownload(game);
                          markDownload(game.downloadUrl, game.fileName);
                        }}
                        className="w-full py-2 px-3 rounded-lg text-xs font-medium inline-flex items-center justify-center gap-2 transition-colors bg-[#2563eb] hover:bg-[#1d4ed8] text-white cursor-pointer"
                      >
                        <Download className="w-3.5 h-3.5" />
                        {`Baixar ${game.fileName}`}
                      </a>
                    ) : (
                      <span className="w-full py-2 px-3 rounded-lg text-xs font-medium inline-flex items-center justify-center gap-2 bg-[#1e293b] text-[#64748b] cursor-not-allowed">
                        <Download className="w-3.5 h-3.5" />
                        Indisponível
                      </span>
                    )}
                  </div>
                </div>
              ))}
            </div>
          )}

          {!user && (
            <div className="text-xs text-[#94a3b8] flex flex-wrap items-center justify-between gap-2 px-1">
              <span>
                Entre com Google para salvar sua biblioteca de jogos e contabilizar downloads no Firebase.
              </span>
              <button
                type="button"
                disabled={authBusy}
                onClick={() => void signInWithGoogle()}
                className="text-[#60a5fa] hover:underline font-medium cursor-pointer"
              >
                Entrar com Google
              </button>
            </div>
          )}
        </div>
      )}
    </div>
  );
}
