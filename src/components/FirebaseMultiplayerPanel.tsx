import { useEffect, useMemo, useState } from 'react';
import {
  CircleDot,
  Copy,
  Grid3X3,
  LogIn,
  LogOut,
  MessageSquare,
  RotateCcw,
  Send,
  Users,
} from 'lucide-react';
import {
  addDoc,
  collection,
  deleteDoc,
  doc,
  limit,
  onSnapshot,
  query,
  serverTimestamp,
  setDoc,
  updateDoc,
  where,
} from 'firebase/firestore';
import { OperationType, db, handleFirestoreError, isQuotaError } from '../firebase';
import { useFirebase } from './FirebaseProvider';
import {
  applyCloudMove,
  checkCloudWinner,
  createInitialBoard,
  generateCloudRoomCode,
  sanitizeCloudChat,
  sanitizeCloudNickname,
  sanitizeCloudRoomCode,
  type CloudMpChatMessage,
  type CloudMpGameId,
  type CloudMpRoom,
} from '../utils/firebaseMp';

const CLOUD_GAMES: { id: CloudMpGameId; title: string; subtitle: string }[] = [
  { id: 'tictactoe', title: 'Jogo da Velha Cloud', subtitle: '3x3 sincronizado no Firestore' },
  { id: 'connect4', title: 'Connect Four Cloud', subtitle: '7x6 com gravidade em tempo real' },
];

export function FirebaseMultiplayerPanel() {
  const { authReady, user, authBusy, signInWithGoogle } = useFirebase();
  const [rooms, setRooms] = useState<CloudMpRoom[]>([]);
  const [activeCode, setActiveCode] = useState<string>('');
  const [activeRoom, setActiveRoom] = useState<CloudMpRoom | null>(null);
  const [messages, setMessages] = useState<CloudMpChatMessage[]>([]);
  const [selectedGame, setSelectedGame] = useState<CloudMpGameId>('tictactoe');
  const [nickname, setNickname] = useState('');
  const [joinCodeInput, setJoinCodeInput] = useState('');
  const [chatText, setChatText] = useState('');
  const [errorMsg, setErrorMsg] = useState<string | null>(null);
  const [copiedCode, setCopiedCode] = useState(false);

  useEffect(() => {
    if (user && !nickname) {
      setNickname(sanitizeCloudNickname(user.displayName ?? user.email?.split('@')[0] ?? 'Jogador'));
    }
  }, [user, nickname]);

  // Live lobby listener (only when authReady and signed in for interactive lobby)
  useEffect(() => {
    if (!authReady) return;
    const roomsPath = 'mp_rooms';
    const q = query(collection(db, roomsPath), where('isPublic', '==', true), limit(20));
    const unsub = onSnapshot(
      q,
      (snap) => {
        const list: CloudMpRoom[] = snap.docs.map((d) => {
          const v = d.data();
          return {
            code: String(v.code ?? d.id),
            game: v.game === 'connect4' ? 'connect4' : 'tictactoe',
            status:
              v.status === 'playing' || v.status === 'finished' ? v.status : 'waiting',
            isPublic: Boolean(v.isPublic),
            ownerUid: String(v.ownerUid ?? ''),
            seat1Uid: String(v.seat1Uid ?? ''),
            seat1Name: String(v.seat1Name ?? 'P1'),
            seat1Score: Number(v.seat1Score ?? 0),
            seat2Uid: String(v.seat2Uid ?? ''),
            seat2Name: String(v.seat2Name ?? ''),
            seat2Score: Number(v.seat2Score ?? 0),
            turn: v.turn === 2 ? 2 : v.turn === 1 ? 1 : 0,
            winner: v.winner === 1 || v.winner === 2 || v.winner === 3 ? v.winner : 0,
            board: Array.isArray(v.board) ? v.board.map(Number) : [],
            note: String(v.note ?? ''),
            seq: Number(v.seq ?? 1),
          };
        });
        list.sort((a, b) => b.seq - a.seq);
        setRooms(list);
      },
      (err) => {
        if (isQuotaError(err)) {
          setErrorMsg('Cota diária do Firestore atingida. Use o modo WebSocket / OS.');
          return;
        }
        handleFirestoreError(err, OperationType.LIST, roomsPath);
      }
    );
    return unsub;
  }, [authReady]);

  // Live active room listener
  useEffect(() => {
    if (!authReady || !activeCode) {
      setActiveRoom(null);
      return;
    }
    const roomPath = `mp_rooms/${activeCode}`;
    const unsub = onSnapshot(
      doc(db, 'mp_rooms', activeCode),
      (snap) => {
        if (!snap.exists()) {
          setActiveRoom(null);
          setActiveCode('');
          return;
        }
        const v = snap.data();
        setActiveRoom({
          code: String(v.code ?? snap.id),
          game: v.game === 'connect4' ? 'connect4' : 'tictactoe',
          status:
            v.status === 'playing' || v.status === 'finished' ? v.status : 'waiting',
          isPublic: Boolean(v.isPublic),
          ownerUid: String(v.ownerUid ?? ''),
          seat1Uid: String(v.seat1Uid ?? ''),
          seat1Name: String(v.seat1Name ?? 'P1'),
          seat1Score: Number(v.seat1Score ?? 0),
          seat2Uid: String(v.seat2Uid ?? ''),
          seat2Name: String(v.seat2Name ?? ''),
          seat2Score: Number(v.seat2Score ?? 0),
          turn: v.turn === 2 ? 2 : v.turn === 1 ? 1 : 0,
          winner: v.winner === 1 || v.winner === 2 || v.winner === 3 ? v.winner : 0,
          board: Array.isArray(v.board) ? v.board.map(Number) : [],
          note: String(v.note ?? ''),
          seq: Number(v.seq ?? 1),
        });
      },
      (err) => {
        handleFirestoreError(err, OperationType.GET, roomPath);
      }
    );
    return unsub;
  }, [authReady, activeCode]);

  const mySeat: 0 | 1 | 2 = useMemo(() => {
    if (!user || !activeRoom) return 0;
    if (activeRoom.seat1Uid === user.uid) return 1;
    if (activeRoom.seat2Uid === user.uid) return 2;
    return 0;
  }, [activeRoom, user]);

  // Live chat listener strictly gated to participants (matches Master Gate rules)
  useEffect(() => {
    if (!authReady || !user || !activeCode || mySeat === 0) {
      setMessages([]);
      return;
    }
    const msgPath = `mp_rooms/${activeCode}/messages`;
    const q = query(collection(db, msgPath), limit(40));
    const unsub = onSnapshot(
      q,
      (snap) => {
        const list: CloudMpChatMessage[] = snap.docs.map((d) => {
          const v = d.data();
          return {
            id: d.id,
            roomCode: String(v.roomCode ?? activeCode),
            senderUid: String(v.senderUid ?? ''),
            senderName: String(v.senderName ?? 'Jogador'),
            seat: v.seat === 2 ? 2 : 1,
            text: String(v.text ?? ''),
          };
        });
        setMessages(list);
      },
      (err) => {
        handleFirestoreError(err, OperationType.LIST, msgPath);
      }
    );
    return unsub;
  }, [authReady, user, activeCode, mySeat]);

  const handleCreateRoom = async (game: CloudMpGameId) => {
    if (!user || !user.emailVerified) {
      setErrorMsg('Entre com uma conta Google verificada para criar salas Firebase.');
      return;
    }
    setErrorMsg(null);
    const code = sanitizeCloudRoomCode(joinCodeInput) || generateCloudRoomCode();
    if (code.length < 4) {
      setErrorMsg('Código da sala deve ter entre 4 e 6 letras/números.');
      return;
    }
    const existing = rooms.find((r) => r.code === code);
    if (existing) {
      await handleJoinRoom(existing);
      return;
    }
    const cleanName = sanitizeCloudNickname(nickname, 'Jogador1');
    const path = `mp_rooms/${code}`;
    try {
      await setDoc(doc(db, 'mp_rooms', code), {
        code,
        game,
        status: 'waiting',
        isPublic: true,
        ownerUid: user.uid,
        seat1Uid: user.uid,
        seat1Name: cleanName,
        seat1Score: 0,
        seat2Uid: '',
        seat2Name: '',
        seat2Score: 0,
        turn: 1,
        winner: 0,
        board: createInitialBoard(game),
        note: `Aguardando P2 entrar na sala ${code}...`,
        seq: 1,
        createdAt: serverTimestamp(),
        updatedAt: serverTimestamp(),
      });
      setActiveCode(code);
    } catch (err) {
      handleFirestoreError(err, OperationType.CREATE, path);
    }
  };

  const handleJoinRoom = async (room: CloudMpRoom) => {
    if (!user || !user.emailVerified) {
      setErrorMsg('Entre com uma conta Google verificada para entrar na sala.');
      return;
    }
    setErrorMsg(null);
    if (room.seat1Uid === user.uid || room.seat2Uid === user.uid) {
      setActiveCode(room.code);
      return;
    }
    if (room.status !== 'waiting' || room.seat2Uid !== '') {
      setErrorMsg('Sala cheia (2/2 jogadores).');
      return;
    }
    const cleanName = sanitizeCloudNickname(nickname, 'Jogador2');
    const path = `mp_rooms/${room.code}`;
    try {
      await updateDoc(doc(db, 'mp_rooms', room.code), {
        seat2Uid: user.uid,
        seat2Name: cleanName,
        status: 'playing',
        turn: 1,
        winner: 0,
        note: `${cleanName} entrou como P2! Vez de P1.`,
        seq: room.seq + 1,
        updatedAt: serverTimestamp(),
      });
      setActiveCode(room.code);
    } catch (err) {
      handleFirestoreError(err, OperationType.UPDATE, path);
    }
  };

  const handleMove = async (indexOrCol: number) => {
    if (!activeRoom || !user || mySeat === 0) return;
    setErrorMsg(null);
    const res = applyCloudMove(activeRoom, indexOrCol, mySeat);
    if (!res.ok) {
      setErrorMsg(res.error);
      return;
    }
    const path = `mp_rooms/${activeRoom.code}`;
    try {
      await updateDoc(doc(db, 'mp_rooms', activeRoom.code), {
        board: res.nextBoard,
        turn: res.nextTurn,
        status: res.nextStatus,
        winner: res.nextWinner,
        seat1Score: res.nextSeat1Score,
        seat2Score: res.nextSeat2Score,
        note: res.note,
        seq: activeRoom.seq + 1,
        updatedAt: serverTimestamp(),
      });
    } catch (err) {
      handleFirestoreError(err, OperationType.UPDATE, path);
    }
  };

  const handleRematch = async () => {
    if (!activeRoom || !user || mySeat === 0 || activeRoom.status !== 'finished') return;
    if (!activeRoom.seat2Uid) return;
    const path = `mp_rooms/${activeRoom.code}`;
    try {
      await updateDoc(doc(db, 'mp_rooms', activeRoom.code), {
        board: createInitialBoard(activeRoom.game),
        turn: 1,
        status: 'playing',
        winner: 0,
        note: `Revanche iniciada por P${mySeat}! Vez de P1.`,
        seq: activeRoom.seq + 1,
        updatedAt: serverTimestamp(),
      });
    } catch (err) {
      handleFirestoreError(err, OperationType.UPDATE, path);
    }
  };

  const handleLeave = async () => {
    if (!activeRoom || !user) {
      setActiveCode('');
      return;
    }
    const path = `mp_rooms/${activeRoom.code}`;
    try {
      if (mySeat === 2) {
        await updateDoc(doc(db, 'mp_rooms', activeRoom.code), {
          seat2Uid: '',
          seat2Name: '',
          status: 'waiting',
          winner: 0,
          note: `${activeRoom.seat2Name} saiu. Aguardando novo oponente.`,
          seq: activeRoom.seq + 1,
          updatedAt: serverTimestamp(),
        });
      } else if (mySeat === 1 && (activeRoom.status === 'waiting' || activeRoom.status === 'finished')) {
        await deleteDoc(doc(db, 'mp_rooms', activeRoom.code));
      }
    } catch (err) {
      handleFirestoreError(err, OperationType.UPDATE, path);
    } finally {
      setActiveCode('');
    }
  };

  const handleSendChat = async () => {
    if (!activeRoom || !user || mySeat === 0) return;
    const clean = sanitizeCloudChat(chatText);
    if (!clean) return;
    setChatText('');
    const senderName = mySeat === 1 ? activeRoom.seat1Name : activeRoom.seat2Name;
    const msgPath = `mp_rooms/${activeRoom.code}/messages`;
    try {
      await addDoc(collection(db, msgPath), {
        roomCode: activeRoom.code,
        senderUid: user.uid,
        senderName: senderName.slice(0, 20),
        seat: mySeat,
        text: clean,
        createdAt: serverTimestamp(),
      });
    } catch (err) {
      handleFirestoreError(err, OperationType.CREATE, msgPath);
    }
  };

  const winCells = useMemo(() => {
    if (!activeRoom || activeRoom.status !== 'finished') return [];
    return checkCloudWinner(activeRoom.game, activeRoom.board).line ?? [];
  }, [activeRoom]);

  return (
    <div className="space-y-5">
      {errorMsg && (
        <div className="px-4 py-2.5 rounded-lg border border-[#7f1d1d]/70 bg-[#450a0a]/50 text-xs text-[#fca5a5] flex items-center justify-between">
          <span>{errorMsg}</span>
          <button type="button" onClick={() => setErrorMsg(null)} className="underline cursor-pointer">
            Dispensar
          </button>
        </div>
      )}

      {!user && (
        <div className="rounded-xl border border-[#1e2633] bg-[#111622] p-5 flex flex-wrap items-center justify-between gap-4">
          <div>
            <h2 className="text-sm font-semibold text-[#e6edf3]">
              Salas na Nuvem com Firebase Firestore
            </h2>
            <p className="text-xs text-[#94a3b8] mt-1">
              Entre com sua conta Google para criar salas, fazer jogadas e conversar em tempo real entre dispositivos.
            </p>
          </div>
          <button
            type="button"
            disabled={authBusy}
            onClick={() => void signInWithGoogle()}
            className="inline-flex items-center gap-2 px-4 py-2 rounded-lg bg-[#2563eb] hover:bg-[#1d4ed8] text-xs font-medium text-white cursor-pointer disabled:opacity-50"
          >
            <LogIn className="w-4 h-4" />
            Entrar com Google
          </button>
        </div>
      )}

      {!activeRoom ? (
        <div className="grid grid-cols-1 lg:grid-cols-12 gap-6">
          {/* Create Room */}
          <div className="lg:col-span-7 space-y-4">
            <div className="p-4 rounded-xl border border-[#1e2633] bg-[#111622] grid grid-cols-1 sm:grid-cols-3 gap-3">
              <div>
                <label htmlFor="fb-nick" className="block text-xs text-[#94a3b8] mb-1.5">
                  Apelido
                </label>
                <input
                  id="fb-nick"
                  type="text"
                  maxLength={20}
                  disabled={!user}
                  value={nickname}
                  onChange={(e) => setNickname(e.target.value)}
                  className="w-full px-3 py-2 rounded-lg border border-[#2a3447] bg-[#0b0e14] text-sm text-[#e6edf3] disabled:opacity-50"
                  placeholder="Jogador"
                />
              </div>
              <div>
                <label htmlFor="fb-code" className="block text-xs text-[#94a3b8] mb-1.5">
                  Código (opcional)
                </label>
                <input
                  id="fb-code"
                  type="text"
                  maxLength={6}
                  disabled={!user}
                  value={joinCodeInput}
                  onChange={(e) => setJoinCodeInput(e.target.value.toUpperCase())}
                  className="w-full px-3 py-2 rounded-lg border border-[#2a3447] bg-[#0b0e14] text-sm font-mono uppercase text-[#e6edf3] disabled:opacity-50"
                  placeholder="Auto"
                />
              </div>
              <div className="flex items-end">
                <button
                  type="button"
                  disabled={!user}
                  onClick={() => void handleCreateRoom(selectedGame)}
                  className="w-full py-2 px-4 rounded-lg bg-[#2563eb] hover:bg-[#1d4ed8] disabled:bg-[#1e293b] disabled:text-[#64748b] text-sm font-medium text-white cursor-pointer disabled:cursor-not-allowed"
                >
                  Criar Sala Cloud
                </button>
              </div>
            </div>

            <div className="grid grid-cols-1 sm:grid-cols-2 gap-3.5">
              {CLOUD_GAMES.map((g) => {
                const active = selectedGame === g.id;
                return (
                  <div
                    key={g.id}
                    className={`p-4 rounded-xl border bg-[#111622] flex flex-col justify-between gap-3 ${
                      active ? 'border-[#3b82f6]' : 'border-[#1e2633]'
                    }`}
                  >
                    <div className="flex items-center gap-2.5">
                      {g.id === 'tictactoe' ? (
                        <Grid3X3 className="w-5 h-5 text-[#8b5cf6]" />
                      ) : (
                        <CircleDot className="w-5 h-5 text-[#f97316]" />
                      )}
                      <div>
                        <h3 className="text-sm font-semibold text-[#e6edf3]">{g.title}</h3>
                        <p className="text-xs text-[#94a3b8]">{g.subtitle}</p>
                      </div>
                    </div>
                    <button
                      type="button"
                      disabled={!user}
                      onClick={() => {
                        setSelectedGame(g.id);
                        void handleCreateRoom(g.id);
                      }}
                      className="w-full py-1.5 rounded-lg bg-[#1e293b] hover:bg-[#2563eb] disabled:opacity-50 text-xs font-medium text-[#e2e8f0] hover:text-white cursor-pointer disabled:cursor-not-allowed"
                    >
                      Criar {g.title}
                    </button>
                  </div>
                );
              })}
            </div>
            <p className="text-xs text-[#64748b]">
              Batalha Naval e Snake Arena em tempo real (180ms tick) ficam disponíveis na opção WebSocket / OS (compatível com MPGAME.AEX).
            </p>
          </div>

          {/* Open Firestore Rooms */}
          <div className="lg:col-span-5 rounded-xl border border-[#1e2633] bg-[#111622] p-4 flex flex-col">
            <div className="flex items-center gap-2 border-b border-[#1e2633] pb-3 mb-3">
              <Users className="w-4 h-4 text-[#3b82f6]" />
              <h2 className="text-sm font-semibold text-[#e6edf3]">
                Salas Firebase ({rooms.length})
              </h2>
            </div>

            {rooms.length === 0 ? (
              <div className="flex-1 flex items-center justify-center text-center py-10 text-xs text-[#64748b]">
                Nenhuma sala Firebase aberta agora. Crie uma ao lado.
              </div>
            ) : (
              <div className="space-y-2.5 overflow-y-auto max-h-[340px]">
                {rooms.map((r) => {
                  const full = r.seat2Uid !== '';
                  const isMine = user && (r.seat1Uid === user.uid || r.seat2Uid === user.uid);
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
                          <span className="text-xs text-[#e6edf3]">
                            {r.game === 'tictactoe' ? 'Velha' : 'Connect Four'}
                          </span>
                        </div>
                        <p className="text-xs text-[#94a3b8] truncate">
                          P1: {r.seat1Name} {r.seat2Name ? `vs P2: ${r.seat2Name}` : '(aguardando)'}
                        </p>
                      </div>
                      <button
                        type="button"
                        disabled={!user || (full && !isMine)}
                        onClick={() => void handleJoinRoom(r)}
                        className="px-3 py-1.5 rounded-md text-xs font-medium bg-[#2563eb] hover:bg-[#1d4ed8] disabled:bg-[#1e293b] disabled:text-[#64748b] text-white cursor-pointer disabled:cursor-not-allowed"
                      >
                        {isMine ? 'Voltar' : full ? 'Lotada' : 'Entrar'}
                      </button>
                    </div>
                  );
                })}
              </div>
            )}
          </div>
        </div>
      ) : (
        <div className="grid grid-cols-1 lg:grid-cols-12 gap-6">
          {/* Active Cloud Board */}
          <div className="lg:col-span-8 rounded-xl border border-[#1e2633] bg-[#111622] p-4 space-y-4">
            <div className="flex flex-wrap items-center justify-between gap-3 border-b border-[#1e2633] pb-3">
              <div className="flex items-center gap-3">
                <button
                  type="button"
                  onClick={() => {
                    void navigator.clipboard?.writeText(activeRoom.code);
                    setCopiedCode(true);
                    window.setTimeout(() => setCopiedCode(false), 1400);
                  }}
                  className="inline-flex items-center gap-1.5 px-2.5 py-1 rounded-md bg-[#0b0e14] border border-[#2a3447] font-mono text-sm font-semibold text-[#38bdf8] cursor-pointer"
                >
                  #{activeRoom.code}
                  <Copy className="w-3.5 h-3.5 text-[#94a3b8]" />
                </button>
                {copiedCode && <span className="text-xs text-[#22c55e]">Copiado</span>}
                <span className="text-sm font-semibold text-[#e6edf3]">
                  {activeRoom.game === 'tictactoe' ? 'Jogo da Velha Cloud' : 'Connect Four Cloud'}
                </span>
              </div>

              <div className="flex items-center gap-2">
                {activeRoom.status === 'finished' && (
                  <button
                    type="button"
                    onClick={() => void handleRematch()}
                    className="inline-flex items-center gap-1.5 px-3 py-1.5 rounded-lg bg-[#16a34a] hover:bg-[#15803d] text-xs font-medium text-white cursor-pointer"
                  >
                    <RotateCcw className="w-3.5 h-3.5" />
                    Revanche
                  </button>
                )}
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

            <div className="flex flex-wrap items-center justify-between gap-3 px-3 py-2.5 rounded-lg bg-[#0b0e14] border border-[#1e2633]">
              <div className="flex items-center gap-4 text-sm tabular-nums">
                <span className={mySeat === 1 ? 'font-semibold text-[#60a5fa]' : 'text-[#cbd5e1]'}>
                  P1: {activeRoom.seat1Name} ({activeRoom.seat1Score})
                </span>
                <span className="text-[#475569]">vs</span>
                <span className={mySeat === 2 ? 'font-semibold text-[#fb923c]' : 'text-[#cbd5e1]'}>
                  P2: {activeRoom.seat2Name || 'Aguardando'} ({activeRoom.seat2Score})
                </span>
              </div>
              <div className="text-xs font-medium text-[#e2e8f0]">{activeRoom.note}</div>
            </div>

            {activeRoom.game === 'tictactoe' ? (
              <div className="flex justify-center py-4">
                <div className="grid grid-cols-3 gap-2.5 w-64">
                  {activeRoom.board.map((val, idx) => {
                    const isWin = winCells.includes(idx);
                    const canMove =
                      activeRoom.status === 'playing' && activeRoom.turn === mySeat && val === 0;
                    return (
                      <button
                        key={idx}
                        type="button"
                        disabled={!canMove}
                        aria-label={`Casa ${idx + 1}`}
                        onClick={() => void handleMove(idx)}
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
            ) : (
              <div className="flex justify-center py-3">
                <div className="p-3 rounded-xl bg-[#1e3a8a] border border-[#3b82f6]/50">
                  <div className="grid grid-cols-7 gap-2">
                    {activeRoom.board.map((val, idx) => {
                      const col = idx % 7;
                      const isWin = winCells.includes(idx);
                      const canDrop = activeRoom.status === 'playing' && activeRoom.turn === mySeat;
                      return (
                        <button
                          key={idx}
                          type="button"
                          disabled={!canDrop}
                          aria-label={`Coluna ${col + 1}`}
                          onClick={() => void handleMove(col)}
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
          </div>

          {/* Chat Subcollection */}
          <div className="lg:col-span-4 rounded-xl border border-[#1e2633] bg-[#111622] p-4 flex flex-col h-[420px]">
            <div className="flex items-center gap-2 border-b border-[#1e2633] pb-3 mb-3">
              <MessageSquare className="w-4 h-4 text-[#3b82f6]" />
              <h2 className="text-sm font-semibold text-[#e6edf3]">
                Chat Firebase #{activeRoom.code}
              </h2>
            </div>

            <div className="flex-1 overflow-y-auto space-y-2 pr-1">
              {messages.length === 0 ? (
                <p className="text-xs text-[#64748b]">Sem mensagens ainda.</p>
              ) : (
                messages.map((m) => (
                  <div
                    key={m.id}
                    className="text-xs px-2.5 py-1.5 rounded-lg bg-[#0b0e14] border border-[#1e2633]"
                  >
                    <span
                      className={`font-semibold mr-1.5 ${
                        m.seat === 1 ? 'text-[#60a5fa]' : 'text-[#fb923c]'
                      }`}
                    >
                      {m.senderName}:
                    </span>
                    <span className="text-[#cbd5e1]">{m.text}</span>
                  </div>
                ))
              )}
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
                disabled={mySeat === 0}
                value={chatText}
                onChange={(e) => setChatText(e.target.value)}
                placeholder="Digite uma mensagem..."
                className="flex-1 px-3 py-2 rounded-lg border border-[#2a3447] bg-[#0b0e14] text-xs text-[#e6edf3]"
              />
              <button
                type="submit"
                disabled={mySeat === 0}
                aria-label="Enviar mensagem"
                className="p-2 rounded-lg bg-[#2563eb] hover:bg-[#1d4ed8] disabled:opacity-50 text-white cursor-pointer"
              >
                <Send className="w-4 h-4" />
              </button>
            </form>
          </div>
        </div>
      )}
    </div>
  );
}
