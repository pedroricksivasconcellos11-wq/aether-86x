export type GameCategory = 'acao' | 'arcade' | 'multiplayer' | 'pacote' | 'utilitario';

export interface GamePackageSpec {
  id: string;
  title: string;
  category: GameCategory;
  repo: string;
  description: string;
  fileName: string;
  downloadUrl: string;
  version: string;
  sourceDir: 'apps_aex' | 'doom_data';
  seedDefault: boolean;
}

export interface ServerGameInfo extends GamePackageSpec {
  sizeBytes: number;
  crc32: string;
  available: boolean;
}

export interface FirestoreGameItem {
  id: string;
  title: string;
  category: GameCategory;
  repo: string;
  description: string;
  fileName: string;
  downloadUrl: string;
  sizeBytes: number;
  version: string;
  downloadsCount: number;
  isPublic: boolean;
  publishedBy: string;
}

export interface OtaStatusInfo {
  version: string;
  code: number;
  changelog: string;
  kernelUrl: string;
  apkgUrl: string;
  kernelCrc32: string;
  apkgCrc32: string;
  kernelSize: number;
  apkgSize: number;
  manifestText: string;
}

export interface FirestoreOtaRelease {
  id: string;
  releaseId: string;
  code: number;
  version: string;
  channel: 'stable' | 'beta';
  changelog: string;
  kernelUrl: string;
  apkgUrl: string;
  kernelCrc32: string;
  apkgCrc32: string;
  kernelSize: number;
  apkgSize: number;
  isPublic: boolean;
  publishedBy: string;
}

export const CATEGORY_LABELS: Record<GameCategory, string> = {
  acao: 'Ação',
  arcade: 'Arcade',
  multiplayer: 'Multiplayer',
  pacote: 'Pacotes C',
  utilitario: 'Utilitários',
};

/**
 * Exact allowlist of real downloadable Aether-x86 game/app binaries on disk.
 * Items marked seedDefault (8 total, <= 10 doc quota guard) can be published
 * to Firestore in one explicit admin action.
 */
export const GAME_PACKAGES: GamePackageSpec[] = [
  {
    id: 'doom-aex',
    title: 'DOOM Engine (AEX)',
    category: 'acao',
    repo: 'id-Software/DOOM (doomgeneric)',
    description: 'Port nativo bare-metal do DOOM clássico compilado para Aether-x86. Requer DOOM1.WAD na pasta /DOOM.',
    fileName: 'DOOM.AEX',
    downloadUrl: '/api/games/download/DOOM.AEX',
    version: '1.10.0',
    sourceDir: 'doom_data',
    seedDefault: true,
  },
  {
    id: 'doom1-wad',
    title: 'DOOM1.WAD (Shareware)',
    category: 'acao',
    repo: 'id Software Shareware',
    description: 'Arquivo oficial de fases, texturas e áudio do episódio Knee-Deep in the Dead (4,1 MB).',
    fileName: 'DOOM1.WAD',
    downloadUrl: '/api/games/download/DOOM1.WAD',
    version: '1.9.0',
    sourceDir: 'doom_data',
    seedDefault: true,
  },
  {
    id: 'apps100-aex',
    title: '100 Apps & Jogos em C',
    category: 'pacote',
    repo: 'GitHub Open-Source C Collection',
    description: 'Coletânea compilada com 100 jogos e utilitários em C inspirados nos repositórios do GitHub.',
    fileName: 'APPS100.AEX',
    downloadUrl: '/api/games/download/APPS100.AEX',
    version: '3.14.0',
    sourceDir: 'apps_aex',
    seedDefault: true,
  },
  {
    id: 'arcade-aex',
    title: 'Arcade Clássicos',
    category: 'arcade',
    repo: 'Aether-x86 Arcade Pack',
    description: 'Coletânea arcade leve com Pong, Tetris, Snake e mini-jogos retrô nativos.',
    fileName: 'ARCADE.AEX',
    downloadUrl: '/api/games/download/ARCADE.AEX',
    version: '3.14.0',
    sourceDir: 'apps_aex',
    seedDefault: true,
  },
  {
    id: 'minicraf-aex',
    title: 'MiniCraft Voxel C',
    category: 'acao',
    repo: 'Aether-x86 / C Voxel Port',
    description: 'Sandbox de blocos em C inspirado em minecraft-c, otimizado para framebuffer x86.',
    fileName: 'MINICRAF.AEX',
    downloadUrl: '/api/games/download/MINICRAF.AEX',
    version: '1.2.0',
    sourceDir: 'apps_aex',
    seedDefault: true,
  },
  {
    id: 'mpgame-aex',
    title: 'Multiplayer Arena (OS)',
    category: 'multiplayer',
    repo: 'gabrielbiasi / VPariz / Sakib62',
    description: 'Cliente nativo para jogar Batalha Naval, Jogo da Velha, Snake Arena e Connect Four online pelo OS.',
    fileName: 'MPGAME.AEX',
    downloadUrl: '/api/games/download/MPGAME.AEX',
    version: '3.14.0',
    sourceDir: 'apps_aex',
    seedDefault: true,
  },
  {
    id: 'port2-aex',
    title: 'Ports Retrô & Emulação',
    category: 'arcade',
    repo: 'Aether-x86 Retro Ports',
    description: 'Pacote adicional com ports retrô em C e suporte a jogos clássicos.',
    fileName: 'PORT2.AEX',
    downloadUrl: '/api/games/download/PORT2.AEX',
    version: '2.0.0',
    sourceDir: 'apps_aex',
    seedDefault: true,
  },
  {
    id: 'xpapps-aex',
    title: 'XP Games & Suite',
    category: 'pacote',
    repo: 'Aether-x86 Classic Suite',
    description: 'Clássicos estilo desktop (Campo Minado, Paciência, Paint e ferramentas leves).',
    fileName: 'XPAPPS.AEX',
    downloadUrl: '/api/games/download/XPAPPS.AEX',
    version: '3.14.0',
    sourceDir: 'apps_aex',
    seedDefault: true,
  },
  {
    id: 'vida-aex',
    title: 'Jogo da Vida (Conway)',
    category: 'arcade',
    repo: 'Aether-x86 Cellular',
    description: 'Simulador interativo do autômato celular de Conway.',
    fileName: 'VIDA.AEX',
    downloadUrl: '/api/games/download/VIDA.AEX',
    version: '1.0.0',
    sourceDir: 'apps_aex',
    seedDefault: false,
  },
  {
    id: 'extra-aex',
    title: 'Pacote Extra C',
    category: 'pacote',
    repo: 'Aether-x86 Extra',
    description: 'Módulos adicionais de jogos e demos em C puro.',
    fileName: 'EXTRA.AEX',
    downloadUrl: '/api/games/download/EXTRA.AEX',
    version: '1.0.0',
    sourceDir: 'apps_aex',
    seedDefault: false,
  },
  {
    id: 'more-aex',
    title: 'More Games Pack',
    category: 'arcade',
    repo: 'Aether-x86 Community',
    description: 'Mini-jogos adicionais e puzzles de terminal em janela gráfica.',
    fileName: 'MORE.AEX',
    downloadUrl: '/api/games/download/MORE.AEX',
    version: '1.0.0',
    sourceDir: 'apps_aex',
    seedDefault: false,
  },
  {
    id: 'tools-aex',
    title: 'Tools & Diagnóstico',
    category: 'utilitario',
    repo: 'Aether-x86 System Tools',
    description: 'Utilitários de sistema, informações de hardware e testes de drivers.',
    fileName: 'TOOLS.AEX',
    downloadUrl: '/api/games/download/TOOLS.AEX',
    version: '3.14.0',
    sourceDir: 'apps_aex',
    seedDefault: false,
  },
  {
    id: 'winrar-aex',
    title: 'AetherRAR',
    category: 'utilitario',
    repo: 'Aether-x86 Archiver',
    description: 'Compactador e extrator de arquivos integrado ao FAT32.',
    fileName: 'WINRAR.AEX',
    downloadUrl: '/api/games/download/WINRAR.AEX',
    version: '1.4.0',
    sourceDir: 'apps_aex',
    seedDefault: false,
  },
  {
    id: 'chrome-aex',
    title: 'Aether Browser',
    category: 'utilitario',
    repo: 'Aether-x86 Web',
    description: 'Navegador leve com suporte a HTML simplificado e downloads.',
    fileName: 'CHROME.AEX',
    downloadUrl: '/api/games/download/CHROME.AEX',
    version: '2.1.0',
    sourceDir: 'apps_aex',
    seedDefault: false,
  },
  {
    id: 'studio-aex',
    title: 'Aether Studio',
    category: 'utilitario',
    repo: 'Aether-x86 IDE',
    description: 'Editor e ambiente MiniJS v2 integrado no sistema.',
    fileName: 'STUDIO.AEX',
    downloadUrl: '/api/games/download/STUDIO.AEX',
    version: '2.0.0',
    sourceDir: 'apps_aex',
    seedDefault: false,
  },
  {
    id: 'calc-aex',
    title: 'Calculadora',
    category: 'utilitario',
    repo: 'Aether-x86 Core',
    description: 'Calculadora rápida para desktop Aether-x86.',
    fileName: 'CALC.AEX',
    downloadUrl: '/api/games/download/CALC.AEX',
    version: '1.0.0',
    sourceDir: 'apps_aex',
    seedDefault: false,
  },
  {
    id: 'store-aex',
    title: 'Loja Interna (STORE)',
    category: 'utilitario',
    repo: 'Aether-x86 Store',
    description: 'Cliente de loja para gerenciar pacotes diretamente no sistema operacional.',
    fileName: 'STORE.AEX',
    downloadUrl: '/api/games/download/STORE.AEX',
    version: '3.14.0',
    sourceDir: 'apps_aex',
    seedDefault: false,
  },
  {
    id: 'cs-aex',
    title: 'CS 1.6 Clone (Demo IA)',
    category: 'acao',
    repo: 'Aether-x86 Raycaster Clone (não é Valve/GoldSrc)',
    description: 'Demo FPS 3D raycaster inspirada em Dust2 (não é o Counter-Strike 1.6 original da Valve). Para CS 1.6 real, é necessário Xash3D FWGS + arquivos valve/ e cstrike/ originais.',
    fileName: 'CS.AEX',
    downloadUrl: '/api/games/download/CS.AEX',
    version: '3.16.0',
    sourceDir: 'apps_aex',
    seedDefault: false,
  },
  {
    id: 'fotos-aex',
    title: 'Visualizador de Fotos & Câmera UVC',
    category: 'utilitario',
    repo: 'Aether-x86 Media (BMP/JPG/PPM/TGA)',
    description: 'Decodificadores reais de imagem (BMP 24/32-bit, JPEG Baseline SOF0, PPM P3/P6, TGA) com zoom, rotação, espelhamento e suporte a webcam UVC.',
    fileName: 'FOTOS.AEX',
    downloadUrl: '/api/games/download/FOTOS.AEX',
    version: '3.19.0',
    sourceDir: 'apps_aex',
    seedDefault: false,
  },
  {
    id: 'exeportr-aex',
    title: 'AetherEXE (Portador .EXE)',
    category: 'utilitario',
    repo: 'Aether-x86 PE Analyzer',
    description: 'Analisador PE32/PE32+/DOS MZ, scanner de DLLs Windows, sandbox seguro e gerador de stub C (.AEX).',
    fileName: 'EXEPORTR.AEX',
    downloadUrl: '/api/games/download/EXEPORTR.AEX',
    version: '3.16.0',
    sourceDir: 'apps_aex',
    seedDefault: false,
  },
];

export const DEFAULT_SEED_GAMES = GAME_PACKAGES.filter((g) => g.seedDefault);

export function findGameByFileName(fileName: string): GamePackageSpec | undefined {
  const clean = fileName.trim();
  return GAME_PACKAGES.find((g) => g.fileName === clean);
}

export function isValidVersion(version: string): boolean {
  return /^[0-9]+(\.[0-9]+){1,3}$/.test(version.trim()) && version.trim().length <= 24;
}

export function isValidCrc32(crc: string): boolean {
  return /^[0-9a-fA-F]{8}$/.test(crc.trim());
}

export function isValidOtaUrl(url: string): boolean {
  const trimmed = url.trim();
  return trimmed.length >= 1 && trimmed.length <= 200 && /^(\/|https:\/\/).+/.test(trimmed);
}

export function toReleaseId(version: string, code: number): string {
  const safeVer = version.trim().replace(/[^0-9a-zA-Z]+/g, '-');
  return `v${safeVer}-b${Math.max(1, Math.floor(code))}`.slice(0, 64);
}

export function formatFileSize(bytes: number): string {
  if (!Number.isFinite(bytes) || bytes < 0) return '0 B';
  if (bytes < 1024) return `${bytes} B`;
  if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(1)} KB`;
  return `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
}

export function filterGames<T extends { title: string; description: string; fileName: string; category: GameCategory }>(
  items: T[],
  queryText: string,
  category: GameCategory | 'todos'
): T[] {
  const q = queryText.trim().toLowerCase();
  return items.filter((item) => {
    if (category !== 'todos' && item.category !== category) return false;
    if (!q) return true;
    return (
      item.title.toLowerCase().includes(q) ||
      item.description.toLowerCase().includes(q) ||
      item.fileName.toLowerCase().includes(q)
    );
  });
}
