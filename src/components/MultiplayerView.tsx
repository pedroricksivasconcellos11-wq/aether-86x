import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import {
  Anchor,
  ArrowDown,
  ArrowLeft,
  ArrowRight,
  ArrowUp,
  CircleDot,
  Cloud,
  Copy,
  Gamepad2,
  Grid3X3,
  LogOut,
  MessageSquare,
  RefreshCw,
  RotateCcw,
  Send,
  Users,
  Zap,
} from 'lucide-react';
import type { MpClientView, MpGameId, MpRoomSummary } from '../utils/multiplayerEngine';
import { FirebaseMultiplayerPanel } from './FirebaseMultiplayerPanel';

interface GameMeta {
  id: MpGameId;
  title: string;
  repo: string;
  summary: string;
  accent: string;
}

const GAMES: GameMeta[] = [
  {
    id: 'battleship',
    title: 'Batalha Naval Online',
    repo: 'gabrielbiasi/batalha-naval-em-c (MIT)',
    summary: 'Frota 10x10 (5 navios), nevoa de guerra real no servidor e disparos por turno.',
    accent: '#0ea5e9',
  },
  {
    id: 'tictactoe',
    title: 'Jogo da Velha TCP',
    repo: 'VPariz/jogo-da-velha-sockets-tcp (MIT)',
    summary: 'Protocolo START + MOVE:<1-9> com sorteio inicial entre P1 (X) e P2 (O).',
    accent: '#8b5cf6',
  },
  {
    id: 'snake',
    title: 'Snake Arena TCP',
    repo: 'manhminno/Multiplayer-Snake-Game (MIT)',
    summary: 'Arena 30x18 em tempo real com tick autoritativo no servidor (WASD / D-Pad).',
    accent: '#22c55e',
  },
  {
    id: 'connect4',
    title: 'Connect Four Online',
    repo: 'Sakib62/Connect-Four (MIT)',
    summary: 'Tabuleiro 7x6 com gravidade real e deteccao automatica de 4 fichas.',
    accent: '#f97316',
  },
];

function GameIcon({ id, className }: { id: MpGameId; className?: string }) {
  if (id === 'battleship') return <Anchor className={className} />;
  if (id === 'tictactoe') return <Grid3X3 className={className} />;
  if (id === 'snake') return <Zap className={className} />;
  return <CircleDot className={className} />;
}

export function MultiplayerView() {
  const [mpMode, setMpMode] = useState<'firebase' | 'ws'>('ws');
  const [wsConnected, setWsConnected] = useState(false);
  const [rooms, setRooms] = useState<MpRoomSummary[]>([]);
  const [selectedGame, setSelectedGame] = useState<MpGameId>('battleship');
  const [nickname, setNickname] = useState('WebPlayer');
  const [roomInput, setRoomInput] = useState('');
  const [pid, setPid] = useState('');
  const [view, setView] = useState<MpClientView | null>(null);
  const [errorMsg, setErrorMsg] = useState<string | null>(null);
  const [chatText, setChatText] = useState('');
  const [copiedCode, setCopiedCode] = useState(false);

  const wsRef = useRef<WebSocket | null>(null);
  const reconnectTimerRef = useRef<number | null>(null);
  const snakeCanvasRef = useRef<HTMLCanvasElement | null>(null);

  const connectWs = useCallback(() => {
    if (wsRef.current && (wsRef.current.readyState === WebSocket.OPEN || wsRef.current.readyState === WebSocket.CONNECTING)) {
      return;
    }
    const proto = window.location.protocol === 'https:' ? 'wss:' : 'ws:';
    const ws = new WebSocket(`${proto}//${window.location.host}/ws/mp`);
    wsRef.current = ws;

    ws.onopen = () => {
      setWsConnected(true);
      setErrorMsg(null);
      ws.send(JSON.stringify({ type: 'lobby' }));
    };

    ws.onmessage = (ev) => {
      try {
        const msg = JSON.parse(String(ev.data));
        if (msg.type === 'lobby' && Array.isArray(msg.rooms)) {
          setRooms(msg.rooms);
        } else if (msg.type === 'joined') {
          if (typeof msg.pid === 'string') setPid(msg.pid);
          if (msg.state) setView(msg.state);
          setErrorMsg(null);
        } else if (msg.type === 'state' && msg.state) {
          setView(msg.state);
        } else if (msg.type === 'error' && msg.error) {
          setErrorMsg(String(msg.error));
        }
      } catch {
        // ignore malformed frame
      }
    };

    ws.onclose = () => {
      setWsConnected(false);
      wsRef.current = null;
      if (reconnectTimerRef.current) window.clearTimeout(reconnectTimerRef.current);
      reconnectTimerRef.current = window.setTimeout(() => connectWs(), 2000);
    };
  }, []);

  useEffect(() => {
    connectWs();
    return () => {
      if (reconnectTimerRef.current) window.clearTimeout(reconnectTimerRef.current);
      wsRef.current?.close();
    };
  }, [connectWs]);

  const sendWsOrRest = useCallback(
    (payload: Record<string, unknown>) => {
      const sock = wsRef.current;
      if (sock && sock.readyState === WebSocket.OPEN) {
        sock.send(JSON.stringify(payload));
        return true;
      }
      return false;
    },
    []
  );

  const handleRefreshLobby = async () => {
    if (!sendWsOrRest({ type: 'lobby' })) {
      try {
        const res = await fetch('/api/mp/lobby');
        const data = await res.json();
        if (data.ok && Array.isArray(data.rooms)) setRooms(data.rooms);
      } catch {
        setErrorMsg('Falha ao atualizar salas.');
      }
    }
  };

  const handleJoin = async (game: MpGameId, codeOverride?: string) => {
    setErrorMsg(null);
    setSelectedGame(game);
    const code = (codeOverride ?? roomInput).trim().toUpperCase();
    if (sendWsOrRest({ type: 'join', game, room: code, name: nickname, pid })) {
      return;
    }
    try {
      const res = await fetch('/api/mp/join', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ game, room: code, name: nickname, pid }),
      });
      const data = await res.json();
      if (!data.ok) {
        setErrorMsg(data.error || 'Nao foi possivel entrar na sala.');
        return;
      }
      setPid(data.pid);
      setView(data.state);
    } catch {
      setErrorMsg('Erro de conexao com servidor multiplayer.');
    }
  };

  const handleAction = useCallback(
    async (op: string, a = 0, b = 0) => {
      if (!view) return;
      setErrorMsg(null);
      if (sendWsOrRest({ type: 'act', room: view.code, pid, op, a, b })) {
        return;
      }
      try {
        const res = await fetch('/api/mp/act', {
          method: 'POST',
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify({ room: view.code, pid, op, a, b }),
        });
        const data = await res.json();
        if (!data.ok) setErrorMsg(data.error || 'Acao recusada.');
        else if (data.state) setView(data.state);
      } catch {
        setErrorMsg('Erro ao enviar jogada.');
      }
    },
    [pid, sendWsOrRest, view]
  );

  const handleSendChat = async () => {
    if (!view || !chatText.trim()) return;
    const msg = chatText.trim();
    setChatText('');
    if (sendWsOrRest({ type: 'chat', room: view.code, pid, text: msg })) {
      return;
    }
    await fetch('/api/mp/chat', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ room: view.code, pid, text: msg }),
    });
  };

  const handleLeave = async () => {
    if (!view) return;
    sendWsOrRest({ type: 'leave', room: view.code, pid });
    setView(null);
    setPid('');
    void handleRefreshLobby();
  };

  // Keyboard controls for active Snake Arena
  useEffect(() => {
    if (!view || view.game !== 'snake' || view.status !== 'playing') return;
    const onKeyDown = (e: KeyboardEvent) => {
      const target = e.target as HTMLElement | null;
      if (target && (target.tagName === 'INPUT' || target.tagName === 'TEXTAREA')) return;
      let dir = -1;
      if (e.key === 'ArrowUp' || e.key === 'w' || e.key === 'W') dir = 0;
      else if (e.key === 'ArrowDown' || e.key === 's' || e.key === 'S') dir = 1;
      else if (e.key === 'ArrowLeft' || e.key === 'a' || e.key === 'A') dir = 2;
      else if (e.key === 'ArrowRight' || e.key === 'd' || e.key === 'D') dir = 3;
      if (dir >= 0) {
        e.preventDefault();
        void handleAction('dir', dir, 0);
      }
    };
    window.addEventListener('keydown', onKeyDown);
    return () => window.removeEventListener('keydown', onKeyDown);
  }, [handleAction, view]);

  // Crisp HTML5 Canvas renderer for Snake Arena (zero blur / crisp 20px tiles)
  useEffect(() => {
    if (!view || view.game !== 'snake' || !view.snake || !snakeCanvasRef.current) return;
    const canvas = snakeCanvasRef.current;
    const ctx = canvas.getContext('2d');
    if (!ctx) return;
    const cell = 18;
    const w = view.snake.width * cell;
    const h = view.snake.height * cell;
    if (canvas.width !== w) canvas.width = w;
    if (canvas.height !== h) canvas.height = h;

    ctx.fillStyle = '#0b1120';
    ctx.fillRect(0, 0, w, h);

    // Subtle crisp grid
    ctx.strokeStyle = '#162033';
    ctx.lineWidth = 1;
    for (let x = 0; x <= view.snake.width; x++) {
      ctx.beginPath();
      ctx.moveTo(x * cell + 0.5, 0);
      ctx.lineTo(x * cell + 0.5, h);
      ctx.stroke();
    }
    for (let y = 0; y <= view.snake.height; y++) {
      ctx.beginPath();
      ctx.moveTo(0, y * cell + 0.5);
      ctx.lineTo(w, y * cell + 0.5);
      ctx.stroke();
    }

    // Food orb
    const fx = view.snake.food.x * cell + cell / 2;
    const fy = view.snake.food.y * cell + cell / 2;
    ctx.fillStyle = '#ef4444';
    ctx.beginPath();
    ctx.arc(fx, fy, cell * 0.34, 0, Math.PI * 2);
    ctx.fill();

    // P1 & P2 snakes
    view.snake.snakes.forEach((segs, pIdx) => {
      segs.forEach((pt, idx) => {
        ctx.fillStyle =
          pIdx === 0
            ? idx === 0
              ? '#86efac'
              : '#16a34a'
            : idx === 0
              ? '#fef08a'
              : '#ea580c';
        ctx.fillRect(pt.x * cell + 2, pt.y * cell + 2, cell - 4, cell - 4);
      });
    });
  }, [view]);

  const activeGameMeta = useMemo(
    () => GAMES.find((g) => g.id === (view?.game ?? selectedGame)) ?? GAMES[0],
    [selectedGame, view?.game]
  );

  const p1 = view?.players.find((p) => p.seat === 1);
  const p2 = view?.players.find((p) => p.seat === 2);

  return (
    <div className="space-y-6">
      {/* Header Bar */}
      <div className="flex flex-wrap items-center justify-between gap-4 border-b border-[#1e2633] pb-4">
        <div>
          <h1 className="text-xl font-semibold text-[#e6edf3] flex items-center gap-2.5">
            <Gamepad2 className="w-5 h-5 text-[#3b82f6]" />
            Arena Multiplayer Online (OS &lt;-&gt; Navegador)
          </h1>
          <p className="text-sm text-[#94a3b8] mt-1">
            Ports reais de repositorios C open-source (MIT) no GitHub — jogue em PvP real entre abas ou direto do Aether-x86 OS (MPGAME.AEX).
          </p>
        </div>

        <div className="flex flex-wrap items-center gap-2 text-xs">
          <div className="inline-flex rounded-lg border border-[#1e2633] bg-[#0b0e14] p-0.5">
            <button
              type="button"
              onClick={() => setMpMode('ws')}
              className={`px-3 py-1.5 rounded-md font-medium transition-colors cursor-pointer ${
                mpMode === 'ws' ? 'bg-[#2563eb] text-white' : 'text-[#94a3b8] hover:text-[#e6edf3]'
              }`}
            >
              WebSocket / OS
            </button>
            <button
              type="button"
              onClick={() => setMpMode('firebase')}
              className={`inline-flex items-center gap-1.5 px-3 py-1.5 rounded-md font-medium transition-colors cursor-pointer ${
                mpMode === 'firebase' ? 'bg-[#2563eb] text-white' : 'text-[#94a3b8] hover:text-[#e6edf3]'
              }`}
            >
              <Cloud className="w-3.5 h-3.5" />
              Firebase Cloud
            </button>
          </div>
          {mpMode === 'ws' && (
            <span className="inline-flex items-center gap-2 px-3 py-1.5 rounded-lg border border-[#1e2633] bg-[#111622] text-[#cbd5e1]">
              <span
                className={`w-2 h-2 rounded-full ${wsConnected ? 'bg-[#22c55e]' : 'bg-[#f59e0b]'}`}
              />
              {wsConnected ? 'WebSocket Ao Vivo' : 'Reconectando...'}
            </span>
          )}
        </div>
      </div>

      {mpMode === 'firebase' ? (
        <FirebaseMultiplayerPanel />
      ) : (
        <>
          {errorMsg && (
            <div className="px-4 py-2.5 rounded-lg border border-[#7f1d1d]/70 bg-[#450a0a]/50 text-sm text-[#fca5a5] flex items-center justify-between">
              <span>{errorMsg}</span>
              <button
                type="button"
                onClick={() => setErrorMsg(null)}
                className="text-xs underline cursor-pointer"
              >
                Dispensar
              </button>
            </div>
          )}

      {/* Lobby View */}
      {!view && (
        <div className="grid grid-cols-1 lg:grid-cols-12 gap-6">
          {/* Left: Identity & Game Selector */}
          <div className="lg:col-span-7 space-y-5">
            <div className="p-4 rounded-xl border border-[#1e2633] bg-[#111622] grid grid-cols-1 sm:grid-cols-3 gap-3">
              <div>
                <label className="block text-xs text-[#94a3b8] mb-1.5">Seu Apelido</label>
                <input
                  type="text"
                  maxLength={16}
                  value={nickname}
                  onChange={(e) => setNickname(e.target.value)}
                  className="w-full px-3 py-2 rounded-lg border border-[#2a3447] bg-[#0b0e14] text-sm text-[#e6edf3] focus:outline-none focus:border-[#3b82f6]"
                  placeholder="WebPlayer"
                />
              </div>
              <div>
                <label className="block text-xs text-[#94a3b8] mb-1.5">
                  Codigo da Sala (opcional)
                </label>
                <input
                  type="text"
                  maxLength={6}
                  value={roomInput}
                  onChange={(e) => setRoomInput(e.target.value.toUpperCase())}
                  className="w-full px-3 py-2 rounded-lg border border-[#2a3447] bg-[#0b0e14] text-sm font-mono uppercase text-[#e6edf3] focus:outline-none focus:border-[#3b82f6]"
                  placeholder="Auto (ou A1B2)"
                />
              </div>
              <div className="flex items-end">
                <button
                  type="button"
                  onClick={() => void handleJoin(selectedGame)}
                  className="w-full py-2 px-4 rounded-lg bg-[#2563eb] hover:bg-[#1d4ed8] text-sm font-medium text-white transition-colors cursor-pointer"
                >
                  Criar / Entrar Sala
                </button>
              </div>
            </div>

            <div className="grid grid-cols-1 sm:grid-cols-2 gap-3.5">
              {GAMES.map((g) => {
                const active = selectedGame === g.id;
                return (
                  <div
                    key={g.id}
                    className={`p-4 rounded-xl border transition-colors bg-[#111622] flex flex-col justify-between gap-3 ${
                      active ? 'border-[#3b82f6]' : 'border-[#1e2633] hover:border-[#2e3b52]'
                    }`}
                  >
                    <div>
                      <div className="flex items-center gap-2.5">
                        <span
                          className="w-8 h-8 rounded-lg flex items-center justify-center shrink-0"
                          style={{ backgroundColor: `${g.accent}20`, color: g.accent }}
                        >
                          <GameIcon id={g.id} className="w-4 h-4" />
                        </span>
                        <div>
                          <h3 className="text-sm font-semibold text-[#e6edf3]">{g.title}</h3>
                          <p className="text-[11px] font-mono text-[#64748b]">{g.repo}</p>
                        </div>
                      </div>
                      <p className="text-xs text-[#94a3b8] mt-2.5 leading-relaxed">{g.summary}</p>
                    </div>

                    <button
                      type="button"
                      onClick={() => void handleJoin(g.id)}
                      className="w-full py-1.5 px-3 rounded-lg text-xs font-medium bg-[#1e293b] hover:bg-[#2563eb] text-[#e2e8f0] hover:text-white transition-colors cursor-pointer"
                    >
                      Jogar {g.title}
                    </button>
                  </div>
                );
              })}
            </div>
          </div>

          {/* Right: Live Open Rooms */}
          <div className="lg:col-span-5 rounded-xl border border-[#1e2633] bg-[#111622] p-4 flex flex-col">
            <div className="flex items-center justify-between border-b border-[#1e2633] pb-3 mb-3">
              <div className="flex items-center gap-2">
                <Users className="w-4 h-4 text-[#3b82f6]" />
                <h2 className="text-sm font-semibold text-[#e6edf3]">
                  Salas Online ({rooms.length})
                </h2>
              </div>
              <button
                type="button"
                onClick={() => void handleRefreshLobby()}
                className="inline-flex items-center gap-1.5 px-2.5 py-1 rounded-md border border-[#2a3447] text-xs text-[#cbd5e1] hover:bg-[#1e2633] cursor-pointer"
              >
                <RefreshCw className="w-3.5 h-3.5" />
                Atualizar
              </button>
            </div>

            {rooms.length === 0 ? (
              <div className="flex-1 flex flex-col items-center justify-center text-center py-10 px-4 text-xs text-[#64748b]">
                <p>Nenhuma sala ativa no momento.</p>
                <p className="mt-1.5">
                  Crie uma partida ao lado e abra outra aba do navegador ou conecte pelo{' '}
                  <span className="font-mono text-[#94a3b8]">MPGAME.AEX</span> no Aether-x86 OS.
                </p>
              </div>
            ) : (
              <div className="space-y-2.5 overflow-y-auto max-h-[380px]">
                {rooms.map((r) => {
                  const full = r.players.length >= 2;
                  const meta = GAMES.find((g) => g.id === r.game);
                  return (
                    <div
                      key={r.code}
                      className="p-3 rounded-lg border border-[#1e2633] bg-[#0b0e14] flex items-center justify-between gap-3"
                    >
                      <div className="min-w-0">
                        <div className="flex items-center gap-2">
                          <span className="font-mono text-sm font-semibold text-[#38bdf8]">
                            #{r.code}
                          </span>
                          <span className="text-xs font-medium text-[#e6edf3] truncate">
                            {meta?.title ?? r.game}
                          </span>
                        </div>
                        <p className="text-xs text-[#94a3b8] mt-0.5 truncate">
                          {r.players.map((p) => `P${p.seat}: ${p.name}`).join(' vs ')} ({r.players.length}/2)
                        </p>
                      </div>
                      <button
                        type="button"
                        disabled={full}
                        onClick={() => void handleJoin(r.game, r.code)}
                        className="px-3 py-1.5 rounded-md text-xs font-medium bg-[#2563eb] hover:bg-[#1d4ed8] disabled:bg-[#1e293b] disabled:text-[#64748b] text-white whitespace-nowrap cursor-pointer disabled:cursor-not-allowed"
                      >
                        {full ? 'Lotada' : 'Entrar'}
                      </button>
                    </div>
                  );
                })}
              </div>
            )}
          </div>
        </div>
      )}

      {/* Active Match View */}
      {view && (
        <div className="grid grid-cols-1 lg:grid-cols-12 gap-6">
          {/* Board + HUD (8 cols) */}
          <div className="lg:col-span-8 rounded-xl border border-[#1e2633] bg-[#111622] p-4 space-y-4">
            {/* Compact HUD Strip */}
            <div className="flex flex-wrap items-center justify-between gap-3 border-b border-[#1e2633] pb-3">
              <div className="flex items-center gap-3">
                <button
                  type="button"
                  onClick={() => {
                    void navigator.clipboard?.writeText(view.code);
                    setCopiedCode(true);
                    window.setTimeout(() => setCopiedCode(false), 1500);
                  }}
                  title="Copiar codigo da sala"
                  className="inline-flex items-center gap-1.5 px-2.5 py-1 rounded-md bg-[#0b0e14] border border-[#2a3447] font-mono text-sm font-semibold text-[#38bdf8] cursor-pointer"
                >
                  #{view.code}
                  <Copy className="w-3.5 h-3.5 text-[#94a3b8]" />
                </button>
                {copiedCode && <span className="text-xs text-[#22c55e]">Copiado!</span>}
                <div>
                  <div className="text-sm font-semibold text-[#e6edf3]">
                    {activeGameMeta.title}
                  </div>
                  <div className="text-[11px] font-mono text-[#64748b]">{activeGameMeta.repo}</div>
                </div>
              </div>

              <div className="flex items-center gap-2">
                <button
                  type="button"
                  onClick={() => void handleAction('rematch')}
                  className="inline-flex items-center gap-1.5 px-3 py-1.5 rounded-lg bg-[#16a34a] hover:bg-[#15803d] text-xs font-medium text-white cursor-pointer"
                >
                  <RotateCcw className="w-3.5 h-3.5" />
                  Revanche
                </button>
                <button
                  type="button"
                  onClick={() => void handleLeave()}
                  className="inline-flex items-center gap-1.5 px-3 py-1.5 rounded-lg border border-[#7f1d1d] bg-[#450a0a]/40 hover:bg-[#7f1d1d]/60 text-xs font-medium text-[#fca5a5] cursor-pointer"
                >
                  <LogOut className="w-3.5 h-3.5" />
                  Sair
                </button>
              </div>
            </div>

            {/* Scoreboard + Status Line */}
            <div className="flex flex-wrap items-center justify-between gap-3 px-3 py-2.5 rounded-lg bg-[#0b0e14] border border-[#1e2633]">
              <div className="flex items-center gap-4 text-sm tabular-nums">
                <span className={view.seat === 1 ? 'font-semibold text-[#60a5fa]' : 'text-[#cbd5e1]'}>
                  P1: {p1?.name ?? 'Aguardando'} ({p1?.score ?? 0})
                </span>
                <span className="text-[#475569]">vs</span>
                <span className={view.seat === 2 ? 'font-semibold text-[#fb923c]' : 'text-[#cbd5e1]'}>
                  P2: {p2?.name ?? 'Aguardando'} ({p2?.score ?? 0})
                </span>
              </div>
              <div className="text-xs font-medium text-[#e2e8f0]">{view.note}</div>
            </div>

            {/* Game Canvas / Boards */}
            {view.game === 'battleship' && view.battleship && (
              <div className="grid grid-cols-1 md:grid-cols-2 gap-6 py-2">
                <div>
                  <div className="flex items-center justify-between text-xs font-semibold text-[#94a3b8] mb-2">
                    <span>MINHA FROTA (Eu: P{view.seat})</span>
                    <span className="tabular-nums">
                      Restantes: {view.battleship.shipsLeft[view.seat === 2 ? 1 : 0]}
                    </span>
                  </div>
                  <div className="grid grid-cols-10 gap-1 max-w-[300px]">
                    {view.battleship.myBoard.map((cell, idx) => {
                      const bg =
                        cell === 1
                          ? 'bg-[#475569]'
                          : cell === 2
                            ? 'bg-[#e2e8f0]/20'
                            : cell === 3
                              ? 'bg-[#dc2626]'
                              : 'bg-[#0c4a6e]';
                      return (
                        <div
                          key={idx}
                          className={`aspect-square rounded-[3px] border border-[#075985]/60 flex items-center justify-center text-[10px] font-bold ${bg}`}
                        >
                          {cell === 2 ? '·' : cell === 3 ? 'X' : ''}
                        </div>
                      );
                    })}
                  </div>
                </div>

                <div>
                  <div className="flex items-center justify-between text-xs font-semibold text-[#38bdf8] mb-2">
                    <span>RADAR INIMIGO (Clique para atirar)</span>
                    <span className="tabular-nums">
                      Alvo: {view.battleship.shipsLeft[view.seat === 2 ? 0 : 1]}
                    </span>
                  </div>
                  <div className="grid grid-cols-10 gap-1 max-w-[300px]">
                    {view.battleship.enemyFog.map((cell, idx) => {
                      const x = idx % 10;
                      const y = Math.floor(idx / 10);
                      const canShoot =
                        view.status === 'playing' &&
                        view.turn === view.seat &&
                        cell === 0;
                      const bg =
                        cell === 2
                          ? 'bg-[#334155]'
                          : cell === 3
                            ? 'bg-[#ef4444]'
                            : canShoot
                              ? 'bg-[#082f49] hover:bg-[#0284c7] cursor-pointer'
                              : 'bg-[#082f49] opacity-80';
                      return (
                        <button
                          key={idx}
                          type="button"
                          disabled={!canShoot}
                          onClick={() => void handleAction('shoot', x, y)}
                          className={`aspect-square rounded-[3px] border border-[#0369a1]/70 flex items-center justify-center text-xs font-bold text-white transition-colors ${bg}`}
                        >
                          {cell === 2 ? '·' : cell === 3 ? '★' : ''}
                        </button>
                      );
                    })}
                  </div>
                </div>
              </div>
            )}

            {view.game === 'tictactoe' && view.tictactoe && (
              <div className="flex justify-center py-4">
                <div className="grid grid-cols-3 gap-2.5 w-64">
                  {view.tictactoe.board.map((val, idx) => {
                    const isWin = view.tictactoe?.winLine?.includes(idx) ?? false;
                    const canMove = view.status === 'playing' && view.turn === view.seat && val === 0;
                    return (
                      <button
                        key={idx}
                        type="button"
                        disabled={!canMove}
                        onClick={() => void handleAction('move', idx, 0)}
                        className={`aspect-square rounded-xl border text-3xl font-bold flex items-center justify-center transition-colors ${
                          isWin
                            ? 'border-[#22c55e] bg-[#14532d]/60'
                            : canMove
                              ? 'border-[#2a3447] bg-[#0b0e14] hover:border-[#3b82f6] cursor-pointer'
                              : 'border-[#1e2633] bg-[#0b0e14]'
                        } ${val === 1 ? 'text-[#f87171]' : 'text-[#60a5fa]'}`}
                      >
                        {val === 1 ? 'X' : val === 2 ? 'O' : ''}
                      </button>
                    );
                  })}
                </div>
              </div>
            )}

            {view.game === 'connect4' && view.connect4 && (
              <div className="flex justify-center py-3">
                <div className="p-3 rounded-xl bg-[#1e3a8a] border border-[#3b82f6]/50">
                  <div className="grid grid-cols-7 gap-2">
                    {view.connect4.board.map((val, idx) => {
                      const col = idx % 7;
                      const isWin = view.connect4?.winCells?.includes(idx) ?? false;
                      const canDrop = view.status === 'playing' && view.turn === view.seat;
                      return (
                        <button
                          key={idx}
                          type="button"
                          disabled={!canDrop}
                          onClick={() => void handleAction('drop', col, 0)}
                          className={`w-10 h-10 sm:w-11 sm:h-11 rounded-full border-2 transition-transform ${
                            isWin ? 'ring-2 ring-[#22c55e] border-white' : 'border-[#1e40af]'
                          } ${
                            val === 1
                              ? 'bg-[#ef4444]'
                              : val === 2
                                ? 'bg-[#facc15]'
                                : 'bg-[#0b1120] hover:bg-[#172554]'
                          } ${canDrop ? 'cursor-pointer' : ''}`}
                        />
                      );
                    })}
                  </div>
                </div>
              </div>
            )}

            {view.game === 'snake' && view.snake && (
              <div className="flex flex-col md:flex-row items-center justify-center gap-6 py-2">
                <canvas
                  ref={snakeCanvasRef}
                  className="rounded-lg border border-[#2a3447] max-w-full"
                />
                <div className="flex flex-col items-center gap-2 select-none">
                  <span className="text-xs text-[#94a3b8] mb-1">WASD / Setas ou Toque</span>
                  <button
                    type="button"
                    onClick={() => void handleAction('dir', 0, 0)}
                    className="w-11 h-11 rounded-lg bg-[#1e293b] hover:bg-[#2563eb] flex items-center justify-center text-white cursor-pointer"
                  >
                    <ArrowUp className="w-5 h-5" />
                  </button>
                  <div className="flex items-center gap-2">
                    <button
                      type="button"
                      onClick={() => void handleAction('dir', 2, 0)}
                      className="w-11 h-11 rounded-lg bg-[#1e293b] hover:bg-[#2563eb] flex items-center justify-center text-white cursor-pointer"
                    >
                      <ArrowLeft className="w-5 h-5" />
                    </button>
                    <button
                      type="button"
                      onClick={() => void handleAction('dir', 1, 0)}
                      className="w-11 h-11 rounded-lg bg-[#1e293b] hover:bg-[#2563eb] flex items-center justify-center text-white cursor-pointer"
                    >
                      <ArrowDown className="w-5 h-5" />
                    </button>
                    <button
                      type="button"
                      onClick={() => void handleAction('dir', 3, 0)}
                      className="w-11 h-11 rounded-lg bg-[#1e293b] hover:bg-[#2563eb] flex items-center justify-center text-white cursor-pointer"
                    >
                      <ArrowRight className="w-5 h-5" />
                    </button>
                  </div>
                </div>
              </div>
            )}
          </div>

          {/* Live Chat Panel (4 cols) */}
          <div className="lg:col-span-4 rounded-xl border border-[#1e2633] bg-[#111622] p-4 flex flex-col h-[460px]">
            <div className="flex items-center gap-2 border-b border-[#1e2633] pb-3 mb-3">
              <MessageSquare className="w-4 h-4 text-[#3b82f6]" />
              <h2 className="text-sm font-semibold text-[#e6edf3]">Chat da Sala #{view.code}</h2>
            </div>

            <div className="flex-1 overflow-y-auto space-y-2 pr-1">
              {view.chat.map((m) => (
                <div
                  key={m.id}
                  className="text-xs px-2.5 py-1.5 rounded-lg bg-[#0b0e14] border border-[#1e2633]"
                >
                  <span
                    className={`font-semibold mr-1.5 ${
                      m.seat === 0
                        ? 'text-[#38bdf8]'
                        : m.seat === 1
                          ? 'text-[#60a5fa]'
                          : 'text-[#fb923c]'
                    }`}
                  >
                    {m.sender}:
                  </span>
                  <span className="text-[#cbd5e1]">{m.text}</span>
                </div>
              ))}
            </div>

            <form
              onSubmit={(e) => {
                e.preventDefault();
                void handleSendChat();
              }}
              className="mt-3 flex items-center gap-2"
            >
              <input
                type="text"
                maxLength={80}
                value={chatText}
                onChange={(e) => setChatText(e.target.value)}
                placeholder="Digite uma mensagem..."
                className="flex-1 px-3 py-2 rounded-lg border border-[#2a3447] bg-[#0b0e14] text-xs text-[#e6edf3] focus:outline-none focus:border-[#3b82f6]"
              />
              <button
                type="submit"
                className="p-2 rounded-lg bg-[#2563eb] hover:bg-[#1d4ed8] text-white cursor-pointer"
                aria-label="Enviar mensagem"
              >
                <Send className="w-4 h-4" />
              </button>
            </form>
          </div>
        </div>
      )}
        </>
      )}
    </div>
  );
}
