import express from 'express';
import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';
import os from 'node:os';
import { execFile } from 'node:child_process';
import { promisify } from 'node:util';
import { fileURLToPath } from 'node:url';
import { WebSocketServer, WebSocket } from 'ws';
import {
  MultiplayerEngine,
  GAME_TITLES,
  sanitizeRoomCode,
  type MpRoom,
} from './src/utils/multiplayerEngine.ts';
import {
  categorizeSourceFile,
  isValidSourceFilename,
  parseBuildDiagnostics,
  formatBytes,
} from './src/utils/aether.ts';
import {
  parseAevHeader,
  parseYouTubeSearchHtml,
  sanitizeAevBasename,
} from './src/utils/youtube.ts';
import type {
  AuditFinding,
  BinaryBudgetItem,
  ElfSectionInfo,
  SearchMatch,
  SourceFileMeta,
  SymbolEntry,
  SystemInfo,
} from './src/types.ts';

const execFileAsync = promisify(execFile);

const __filename = fileURLToPath(import.meta.url);
const __dirname = path.dirname(__filename);
const ROOT_DIR = __dirname.endsWith(`${path.sep}dist`)
  ? path.resolve(__dirname, '..')
  : __dirname;

const SRC_DIR = path.join(ROOT_DIR, 'aether-x86');
const VIDEOS_DIR = path.join(SRC_DIR, 'videos');
const ORIG_IMG_PATH = path.join(ROOT_DIR, 'aether-x86-orig', 'aether-x86-c700.img');
const BUILT_IMG_PATH = path.join(SRC_DIR, 'aether-x86-c700.img');
const UEFI_IMG_PATH = path.join(SRC_DIR, 'aether-x86-uefi-gpt.img');
const SAFE_AEV_NAME_RE = /^[A-Z0-9]{1,8}\.AEV$/;

function listDiskVideos() {
  if (!fs.existsSync(VIDEOS_DIR)) return [];
  const entries = fs.readdirSync(VIDEOS_DIR, { withFileTypes: true });
  const videos = [];
  for (const ent of entries) {
    if (!ent.isFile() || !SAFE_AEV_NAME_RE.test(ent.name)) continue;
    const full = path.join(VIDEOS_DIR, ent.name);
    const stat = fs.statSync(full);
    const hdrBuf = Buffer.alloc(16);
    const fd = fs.openSync(full, 'r');
    try {
      fs.readSync(fd, hdrBuf, 0, 16, 0);
    } finally {
      fs.closeSync(fd);
    }
    const hdr = parseAevHeader(new Uint8Array(hdrBuf));
    if (!hdr.valid) continue;
    videos.push({
      name: ent.name,
      size: stat.size,
      width: hdr.width,
      height: hdr.height,
      fps: hdr.fps,
      frameCount: hdr.frameCount,
      durationSec: hdr.durationSec,
      fat32Path: `fat32:/VIDEOS/${ent.name}`,
    });
  }
  videos.sort((a, b) => a.name.localeCompare(b.name));
  return videos;
}

async function repackFat32Image(): Promise<void> {
  if (fs.existsSync(BUILT_IMG_PATH)) {
    await execFileAsync('python3', [path.join(SRC_DIR, 'mkfat32.py'), BUILT_IMG_PATH], {
      maxBuffer: 2 * 1024 * 1024,
    });
    cachedDiffBuiltMtime = 0;
  }
  const efi32 = path.join(SRC_DIR, 'BOOTIA32.EFI');
  const efi64 = path.join(SRC_DIR, 'BOOTX64.EFI');
  const kbin = path.join(SRC_DIR, 'kernel.bin');
  const abin = path.join(SRC_DIR, 'apkg.bin');
  if (fs.existsSync(efi32) && fs.existsSync(efi64) && fs.existsSync(kbin) && fs.existsSync(abin)) {
    await execFileAsync(
      'python3',
      [path.join(SRC_DIR, 'mkgpt.py'), UEFI_IMG_PATH, efi32, efi64, kbin, abin],
      { maxBuffer: 2 * 1024 * 1024 }
    );
  }
}

let buildInProgress = false;
let lastBuildMs: number | null = null;
let lastBuildOk: boolean | null = null;
let cachedDiffBytes: number | null = null;
let cachedDiffBuiltMtime = 0;

function safeStatSize(filePath: string): number {
  try {
    return fs.statSync(filePath).size;
  } catch {
    return 0;
  }
}

function listSourceFiles(): SourceFileMeta[] {
  if (!fs.existsSync(SRC_DIR)) return [];
  const entries = fs.readdirSync(SRC_DIR, { withFileTypes: true });
  const files: SourceFileMeta[] = [];

  for (const ent of entries) {
    if (!ent.isFile()) continue;
    if (!isValidSourceFilename(ent.name)) continue;
    const full = path.join(SRC_DIR, ent.name);
    const content = fs.readFileSync(full, 'utf8');
    const lines = content.length === 0 ? 0 : content.split(/\r?\n/).length;
    files.push({
      name: ent.name,
      size: Buffer.byteLength(content, 'utf8'),
      lines,
      category: categorizeSourceFile(ent.name),
      editable: true,
    });
  }

  files.sort((a, b) => a.name.localeCompare(b.name));
  return files;
}

function parseVersion(): { version: string; versionCode: number } {
  try {
    const text = fs.readFileSync(path.join(SRC_DIR, 'updater.h'), 'utf8');
    const vMatch = text.match(/#define\s+AETHER_VERSION_STR\s+"([^"]+)"/);
    const cMatch = text.match(/#define\s+AETHER_VERSION_CODE\s+(\d+)/);
    return {
      version: vMatch ? vMatch[1] : 'desconhecida',
      versionCode: cMatch ? Number(cMatch[1]) : 0,
    };
  } catch {
    return { version: 'desconhecida', versionCode: 0 };
  }
}

async function readElfInfo(): Promise<{ sections: ElfSectionInfo | null; topSymbols: SymbolEntry[] }> {
  const elfPath = path.join(SRC_DIR, 'kernel.elf');
  if (!fs.existsSync(elfPath)) return { sections: null, topSymbols: [] };

  let sections: ElfSectionInfo | null = null;
  let topSymbols: SymbolEntry[] = [];

  try {
    const { stdout } = await execFileAsync('size', [elfPath]);
    const lines = stdout.trim().split(/\r?\n/);
    if (lines.length >= 2) {
      const cols = lines[1].trim().split(/\s+/);
      const text = Number(cols[0]);
      const data = Number(cols[1]);
      const bss = Number(cols[2]);
      const total = Number(cols[3]);
      if ([text, data, bss, total].every(Number.isFinite)) {
        sections = { text, data, bss, total };
      }
    }
  } catch {
    sections = null;
  }

  try {
    const { stdout } = await execFileAsync('nm', ['--size-sort', '-S', elfPath]);
    const lines = stdout.trim().split(/\r?\n/).filter(Boolean);
    const parsed: SymbolEntry[] = [];
    for (const line of lines) {
      const m = line.match(/^([0-9a-fA-F]+)\s+([0-9a-fA-F]+)\s+(\S)\s+(.+)$/);
      if (!m) continue;
      parsed.push({
        address: `0x${m[1]}`,
        size: parseInt(m[2], 16),
        type: m[3],
        name: m[4],
      });
    }
    parsed.sort((a, b) => b.size - a.size);
    topSymbols = parsed.slice(0, 20);
  } catch {
    topSymbols = [];
  }

  return { sections, topSymbols };
}

function computeDiffBytes(): number | null {
  if (!fs.existsSync(ORIG_IMG_PATH) || !fs.existsSync(BUILT_IMG_PATH)) return null;
  try {
    const builtStat = fs.statSync(BUILT_IMG_PATH);
    if (cachedDiffBytes !== null && cachedDiffBuiltMtime === builtStat.mtimeMs) {
      return cachedDiffBytes;
    }
    const origBuf = fs.readFileSync(ORIG_IMG_PATH);
    const builtBuf = fs.readFileSync(BUILT_IMG_PATH);
    const len = Math.min(origBuf.length, builtBuf.length);
    let diff = Math.abs(origBuf.length - builtBuf.length);
    for (let i = 0; i < len; i++) {
      if (origBuf[i] !== builtBuf[i]) diff++;
    }
    cachedDiffBytes = diff;
    cachedDiffBuiltMtime = builtStat.mtimeMs;
    return diff;
  } catch {
    return null;
  }
}

async function getSystemInfo(): Promise<SystemInfo> {
  const files = listSourceFiles();
  const totalLines = files.reduce((acc, f) => acc + f.lines, 0);
  const { version, versionCode } = parseVersion();

  const bootBytes = safeStatSize(path.join(SRC_DIR, 'boot.bin'));
  const vbeBytes = safeStatSize(path.join(SRC_DIR, 'vbe_setup.bin'));
  const kernelBytes = safeStatSize(path.join(SRC_DIR, 'kernel.bin'));

  const budgets: BinaryBudgetItem[] = [
    {
      id: 'boot',
      name: 'boot.bin',
      bytes: bootBytes,
      maxBytes: 512,
      sectors: Math.ceil(bootBytes / 512),
      maxSectors: 1,
      location: 'LBA 0 (MBR)',
    },
    {
      id: 'vbe',
      name: 'vbe_setup.bin',
      bytes: vbeBytes,
      maxBytes: 2048,
      sectors: Math.ceil(vbeBytes / 512),
      maxSectors: 4,
      location: 'LBA 1900..1903',
    },
    {
      id: 'kernel',
      name: 'kernel.bin',
      bytes: kernelBytes,
      maxBytes: 393216,
      sectors: Math.ceil(kernelBytes / 512),
      maxSectors: 768,
      location: 'LBA 1..768',
    },
  ];

  const { sections, topSymbols } = await readElfInfo();
  const hasOrigImage = fs.existsSync(ORIG_IMG_PATH);
  const hasBuiltImage = fs.existsSync(BUILT_IMG_PATH);
  const hasUefiImage = fs.existsSync(UEFI_IMG_PATH);

  return {
    version,
    versionCode,
    totalFiles: files.length,
    totalLines,
    hasOrigImage,
    hasBuiltImage,
    hasUefiImage,
    builtImgBytes: hasBuiltImage ? safeStatSize(BUILT_IMG_PATH) : 0,
    origImgBytes: hasOrigImage ? safeStatSize(ORIG_IMG_PATH) : 0,
    uefiImgBytes: hasUefiImage ? safeStatSize(UEFI_IMG_PATH) : 0,
    diffBytes: computeDiffBytes(),
    budgets,
    elfSections: sections,
    topSymbols,
    lastBuildMs,
    lastBuildOk,
  };
}

function buildAuditFindings(info: SystemInfo): AuditFinding[] {
  const findings: AuditFinding[] = [];
  const kernel = info.budgets.find((b) => b.id === 'kernel');

  if (kernel && kernel.bytes > 0) {
    const remaining = kernel.maxBytes - kernel.bytes;
    const pct = ((kernel.bytes / kernel.maxBytes) * 100).toFixed(1);
    if (remaining < 16384) {
      findings.push({
        id: 'kernel-size-budget',
        severity: 'warning',
        title: `Kernel próximo do limite de 384 KB (${pct}% ocupado)`,
        summary: `Restam apenas ${formatBytes(remaining)} (${remaining.toLocaleString('pt-BR')} bytes) antes de estourar os 768 setores definidos no bootloader.`,
        detail:
          'Qualquer app novo, tabela maior ou código extra em gui.c/xp_apps.c pode fazer a compilação falhar com erro de limite. Considere ampliar KERNEL_SECTORS em boot.s + Makefile (há espaço livre até LBA 1899 antes do VBE em 1900) ou testar otimização -Os.',
        file: 'boot.s',
        line: 13,
      });
    }
  }

  try {
    const makefile = fs.readFileSync(path.join(SRC_DIR, 'Makefile'), 'utf8');
    if (makefile.includes('-O2')) {
      findings.push({
        id: 'makefile-o2',
        severity: 'info',
        title: 'Flag de otimização -O2 em vez de -Os',
        summary: 'O Makefile compila os 34 arquivos C com -O2, priorizando velocidade sobre tamanho.',
        detail:
          'Trocar -O2 por -Os pode liberar dezenas de KB no kernel.bin imediatamente, abrindo margem para novos recursos sem precisar mexer no layout de setores do disco.',
        file: 'Makefile',
        line: 9,
      });
    }
  } catch {
    // ignore missing Makefile
  }

  try {
    const linker = fs.readFileSync(path.join(SRC_DIR, 'linker.ld'), 'utf8');
    if (!linker.includes('PHDRS')) {
      findings.push({
        id: 'linker-rwx',
        severity: 'warning',
        title: 'Aviso do linker: segmento LOAD com permissão RWX',
        summary: 'kernel.elf emite aviso de segmento gravável e executável porque linker.ld não declara PHDRS separados.',
        detail:
          'Separar .text/.rodata (RX/R) de .data/.bss (RW) com PHDRS elimina o único aviso gerado durante o build completo.',
        file: 'linker.ld',
        line: 8,
      });
    }
  } catch {
    // ignore missing linker.ld
  }

  try {
    const guiSrc = fs.readFileSync(path.join(SRC_DIR, 'gui.c'), 'utf8');
    const guiLines = guiSrc.split(/\r?\n/).length;
    if (guiLines > 3000) {
      findings.push({
        id: 'gui-monolith',
        severity: 'info',
        title: `gui.c concentra ${guiLines.toLocaleString('pt-BR')} linhas em um único arquivo`,
        summary: 'Desktop, Start Menu, gerenciador de janelas, Paint, Personalização e Painel de Controle estão juntos.',
        detail:
          'Dividir apps nativos ou a camada de renderização em módulos menores facilitaria manutenção e revisão quando novas melhorias forem adicionadas.',
        file: 'gui.c',
        line: 1,
      });
    }
  } catch {
    // ignore
  }

  if (info.diffBytes !== null && info.diffBytes > 0) {
    findings.push({
      id: 'orig-vs-built-diff',
      severity: 'info',
      title: 'Diferença binária entre imagem compilada e imagem do Drive',
      summary: `As imagens de 34 MB diferem em ${info.diffBytes.toLocaleString('pt-BR')} bytes.`,
      detail:
        'Ambas têm o mesmo tamanho e partição FAT32 válida; a diferença costuma vir da versão do GCC usada no build original ou pequenas alterações no pacote de código. Você pode alternar entre as duas direto no Emulador.',
      file: 'updater.h',
      line: 10,
    });
  }

  findings.push({
    id: 'version-headers-drift',
    severity: 'info',
    title: `Cabeçalhos de versão desatualizados (código real: v${info.version})`,
    summary: 'updater.h define AETHER_VERSION_STR como "' + info.version + '", mas vários comentários ainda citam v2.0, v2.5, v3.0, v3.5 e v3.8.',
    detail:
      'A versão exibida na interface do OS usa AETHER_VERSION_STR corretamente; apenas os comentários de cabeçalho ficaram em versões anteriores.',
    file: 'updater.h',
    line: 10,
  });

  return findings;
}

async function startServer() {
  const app = express();
  app.use(express.json({ limit: '2mb' }));

  // Serve v86 runtime assets with proper MIME types
  const v86Dir = path.join(ROOT_DIR, 'public', 'v86');
  if (fs.existsSync(v86Dir)) {
    app.use(
      '/v86',
      express.static(v86Dir, {
        setHeaders: (res, filePath) => {
          if (filePath.endsWith('.wasm')) {
            res.setHeader('Content-Type', 'application/wasm');
          }
          res.setHeader('Cache-Control', 'public, max-age=86400');
        },
      })
    );
  }

  app.get('/api/info', async (_req, res) => {
    try {
      const info = await getSystemInfo();
      res.json(info);
    } catch (err) {
      res.status(500).json({ error: String(err) });
    }
  });

  app.get('/api/audit', async (_req, res) => {
    try {
      const info = await getSystemInfo();
      res.json({ findings: buildAuditFindings(info) });
    } catch (err) {
      res.status(500).json({ error: String(err) });
    }
  });

  app.get('/api/files', (_req, res) => {
    try {
      res.json({ files: listSourceFiles() });
    } catch (err) {
      res.status(500).json({ error: String(err) });
    }
  });

  app.get('/api/file', (req, res) => {
    const name = String(req.query.name || '');
    if (!isValidSourceFilename(name)) {
      res.status(400).json({ error: 'Nome de arquivo inválido.' });
      return;
    }
    const target = path.join(SRC_DIR, name);
    if (!fs.existsSync(target)) {
      res.status(404).json({ error: 'Arquivo não encontrado.' });
      return;
    }
    try {
      const content = fs.readFileSync(target, 'utf8');
      res.json({ name, content, lines: content.split(/\r?\n/).length });
    } catch (err) {
      res.status(500).json({ error: String(err) });
    }
  });

  app.put('/api/file', (req, res) => {
    const name = String(req.body?.name || '');
    const content = req.body?.content;
    if (!isValidSourceFilename(name)) {
      res.status(400).json({ error: 'Nome de arquivo inválido.' });
      return;
    }
    if (typeof content !== 'string') {
      res.status(400).json({ error: 'Conteúdo inválido.' });
      return;
    }
    const target = path.join(SRC_DIR, name);
    if (!fs.existsSync(target)) {
      res.status(404).json({ error: 'Arquivo não encontrado.' });
      return;
    }
    try {
      fs.writeFileSync(target, content, 'utf8');
      res.json({
        ok: true,
        name,
        size: Buffer.byteLength(content, 'utf8'),
        lines: content.split(/\r?\n/).length,
      });
    } catch (err) {
      res.status(500).json({ error: String(err) });
    }
  });

  app.get('/api/search', (req, res) => {
    const raw = String(req.query.q || '').trim();
    if (raw.length < 2) {
      res.json({ matches: [] });
      return;
    }
    const query = raw.toLowerCase();
    const matches: SearchMatch[] = [];
    const files = listSourceFiles();

    outer: for (const f of files) {
      const content = fs.readFileSync(path.join(SRC_DIR, f.name), 'utf8');
      const lines = content.split(/\r?\n/);
      for (let i = 0; i < lines.length; i++) {
        if (lines[i].toLowerCase().includes(query)) {
          matches.push({
            file: f.name,
            line: i + 1,
            text: lines[i].trim().slice(0, 140),
          });
          if (matches.length >= 80) break outer;
        }
      }
    }

    res.json({ matches });
  });

  app.post('/api/build', async (req, res) => {
    if (buildInProgress) {
      res.status(409).json({ error: 'Uma compilação já está em andamento.' });
      return;
    }
    const clean = Boolean(req.body?.clean);
    buildInProgress = true;
    const start = Date.now();
    let output = '';
    let exitCode = 0;

    try {
      if (clean) {
        const cleanRes = await execFileAsync('make', ['-C', SRC_DIR, 'clean'], {
          maxBuffer: 4 * 1024 * 1024,
        });
        output += cleanRes.stdout + cleanRes.stderr;
      }
      const makeRes = await execFileAsync('make', ['-C', SRC_DIR, '-j4'], {
        maxBuffer: 8 * 1024 * 1024,
      });
      output += makeRes.stdout + makeRes.stderr;
      exitCode = 0;
    } catch (err: unknown) {
      const e = err as { code?: number; stdout?: string; stderr?: string; message?: string };
      exitCode = typeof e.code === 'number' ? e.code : 1;
      output += (e.stdout || '') + (e.stderr || '') + (e.stdout || e.stderr ? '' : String(e.message || err));
    } finally {
      buildInProgress = false;
    }

    const durationMs = Date.now() - start;
    lastBuildMs = durationMs;
    lastBuildOk = exitCode === 0;
    cachedDiffBuiltMtime = 0;

    const diag = parseBuildDiagnostics(output);
    const info = await getSystemInfo();

    res.json({
      ok: exitCode === 0,
      clean,
      exitCode,
      durationMs,
      output: output.trim(),
      warnings: diag.warnings,
      errors: diag.errors,
      info,
    });
  });

  // Real YouTube Search proxy (returns real video IDs, titles, channels, durations, thumbnails)
  app.get('/api/youtube/search', async (req, res) => {
    const query = String(req.query.q || '').trim().slice(0, 120);
    if (!query) {
      res.json({ query: '', results: [] });
      return;
    }
    try {
      const url = `https://www.youtube.com/results?search_query=${encodeURIComponent(query)}&hl=pt`;
      const resp = await fetch(url, {
        headers: {
          'User-Agent':
            'Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/126.0.0.0 Safari/537.36',
          'Accept-Language': 'pt-BR,pt;q=0.9,en;q=0.8',
        },
        signal: AbortSignal.timeout(10000),
      });
      if (!resp.ok) {
        res.status(502).json({ error: `YouTube respondeu HTTP ${resp.status}.`, results: [] });
        return;
      }
      const html = await resp.text();
      const results = parseYouTubeSearchHtml(html, 12);
      res.json({ query, results });
    } catch (err) {
      res.status(502).json({
        error: err instanceof Error ? err.message : 'Falha ao pesquisar no YouTube.',
        results: [],
      });
    }
  });

  // FAT32 /VIDEOS AEV1 media management & real ffmpeg converter
  app.get('/api/videos', (_req, res) => {
    try {
      res.json({ videos: listDiskVideos() });
    } catch (err) {
      res.status(500).json({ error: String(err) });
    }
  });

  app.get('/api/videos/:name', (req, res) => {
    const name = String(req.params.name || '').toUpperCase();
    if (!SAFE_AEV_NAME_RE.test(name)) {
      res.status(400).json({ error: 'Nome de vídeo inválido.' });
      return;
    }
    const target = path.join(VIDEOS_DIR, name);
    if (!fs.existsSync(target)) {
      res.status(404).json({ error: 'Vídeo não encontrado.' });
      return;
    }
    res.setHeader('Content-Type', 'application/octet-stream');
    res.setHeader('Content-Disposition', `attachment; filename="${name}"`);
    fs.createReadStream(target).pipe(res);
  });

  app.post('/api/videos/demo', async (_req, res) => {
    try {
      fs.mkdirSync(VIDEOS_DIR, { recursive: true });
      const outPath = path.join(VIDEOS_DIR, 'AETHER.AEV');
      await execFileAsync(
        'python3',
        [path.join(SRC_DIR, 'make_aev.py'), '--demo', '--output', outPath, '--width', '128', '--height', '72', '--fps', '10', '--seconds', '6'],
        { maxBuffer: 2 * 1024 * 1024 }
      );
      await repackFat32Image();
      res.json({ ok: true, name: 'AETHER.AEV', videos: listDiskVideos() });
    } catch (err) {
      res.status(500).json({ error: err instanceof Error ? err.message : String(err) });
    }
  });

  app.post(
    '/api/videos/convert',
    express.raw({ type: '*/*', limit: '25mb' }),
    async (req, res) => {
      const rawBuf = req.body;
      if (!Buffer.isBuffer(rawBuf) || rawBuf.length === 0) {
        res.status(400).json({ error: 'Envie um arquivo de vídeo válido (MP4, WebM, MOV, MKV).' });
        return;
      }
      const rawName = String(req.query.name || 'CLIPE.MP4');
      const secNum = Math.min(45, Math.max(4, Number(req.query.seconds) || 15));
      const hd = String(req.query.hd || '1') !== '0';
      const width = hd ? '128' : '80';
      const height = hd ? '72' : '45';
      const base = sanitizeAevBasename(rawName);
      const outName = `${base}.AEV`;
      fs.mkdirSync(VIDEOS_DIR, { recursive: true });
      const tmpIn = path.join(os.tmpdir(), `aether-upload-${Date.now()}-${Math.random().toString(16).slice(2)}.bin`);
      const outPath = path.join(VIDEOS_DIR, outName);

      try {
        fs.writeFileSync(tmpIn, rawBuf);
        await execFileAsync(
          'python3',
          [
            path.join(SRC_DIR, 'make_aev.py'),
            '--input',
            tmpIn,
            '--output',
            outPath,
            '--width',
            width,
            '--height',
            height,
            '--fps',
            '10',
            '--seconds',
            String(secNum),
          ],
          { maxBuffer: 2 * 1024 * 1024 }
        );
        await repackFat32Image();
        res.json({ ok: true, name: outName, videos: listDiskVideos() });
      } catch (err) {
        const msg =
          err && typeof err === 'object' && 'stderr' in err && typeof err.stderr === 'string' && err.stderr.trim()
            ? err.stderr.trim()
            : err instanceof Error
              ? err.message
              : String(err);
        res.status(400).json({ error: `Falha na conversão ffmpeg: ${msg}` });
      } finally {
        try {
          fs.unlinkSync(tmpIn);
        } catch {
          // ignore
        }
      }
    }
  );

  app.delete('/api/videos/:name', async (req, res) => {
    const name = String(req.params.name || '').toUpperCase();
    if (!SAFE_AEV_NAME_RE.test(name)) {
      res.status(400).json({ error: 'Nome de vídeo inválido.' });
      return;
    }
    const target = path.join(VIDEOS_DIR, name);
    if (!fs.existsSync(target)) {
      res.status(404).json({ error: 'Vídeo não encontrado.' });
      return;
    }
    try {
      fs.unlinkSync(target);
      await repackFat32Image();
      res.json({ ok: true, videos: listDiskVideos() });
    } catch (err) {
      res.status(500).json({ error: String(err) });
    }
  });

  app.get('/api/image', (req, res) => {
    const isUefi = req.query.format === 'uefi' || req.query.variant === 'uefi';
    const variant = req.query.variant === 'orig' ? 'orig' : 'built';
    const download = req.query.download === '1';
    const gz = req.query.gz === '1';
    const imgPath = isUefi
      ? UEFI_IMG_PATH
      : variant === 'orig'
        ? ORIG_IMG_PATH
        : BUILT_IMG_PATH;

    if (!fs.existsSync(imgPath)) {
      res.status(404).json({ error: 'Imagem não encontrada. Execute a compilação primeiro.' });
      return;
    }

    res.setHeader('Cache-Control', 'no-store');

    if (download && gz) {
      const fileName = isUefi
        ? 'aether-x86-uefi-gpt.img.gz'
        : variant === 'orig'
          ? 'aether-x86-c700-orig.img.gz'
          : 'aether-x86-c700.img.gz';
      res.setHeader('Content-Type', 'application/gzip');
      res.setHeader('Content-Disposition', `attachment; filename="${fileName}"`);
      fs.createReadStream(imgPath).pipe(zlib.createGzip({ level: 6 })).pipe(res);
      return;
    }

    if (download) {
      const fileName = isUefi
        ? 'aether-x86-uefi-gpt.img'
        : variant === 'orig'
          ? 'aether-x86-c700-orig.img'
          : 'aether-x86-c700.img';
      res.setHeader('Content-Type', 'application/octet-stream');
      res.setHeader('Content-Disposition', `attachment; filename="${fileName}"`);
      fs.createReadStream(imgPath).pipe(res);
      return;
    }

    // For in-browser v86 boot: transparently gzip so 34 MB sparse image transfers in ~250 KB
    const acceptEnc = String(req.headers['accept-encoding'] || '');
    res.setHeader('Content-Type', 'application/octet-stream');
    if (acceptEnc.includes('gzip')) {
      res.setHeader('Content-Encoding', 'gzip');
      fs.createReadStream(imgPath).pipe(zlib.createGzip({ level: 1 })).pipe(res);
    } else {
      fs.createReadStream(imgPath).pipe(res);
    }
  });

  app.get('/api/source/download', async (_req, res) => {
    const sourceFiles = listSourceFiles().map((f) => f.name);
    if (sourceFiles.length === 0) {
      res.status(404).json({ error: 'Arquivos de código-fonte não encontrados.' });
      return;
    }

    const tmpZip = path.join(
      os.tmpdir(),
      `aether-x86-source-${Date.now()}-${Math.random().toString(16).slice(2)}.zip`
    );
    const pyScript = [
      'import os, sys, zipfile',
      'src_dir, out_zip = sys.argv[1], sys.argv[2]',
      'names = sys.argv[3:]',
      'with zipfile.ZipFile(out_zip, "w", zipfile.ZIP_DEFLATED) as zf:',
      '    for name in names:',
      '        full = os.path.join(src_dir, name)',
      '        if os.path.isfile(full):',
      '            zf.write(full, os.path.join("aether-x86", name))',
    ].join('\n');

    try {
      await execFileAsync('python3', ['-c', pyScript, SRC_DIR, tmpZip, ...sourceFiles], {
        maxBuffer: 2 * 1024 * 1024,
      });
      const zipBuf = fs.readFileSync(tmpZip);
      res.setHeader('Cache-Control', 'no-store');
      res.setHeader('Content-Type', 'application/zip');
      res.setHeader('Content-Disposition', 'attachment; filename="aether-x86-source.zip"');
      res.send(zipBuf);
    } catch (err) {
      res.status(500).json({
        error: err instanceof Error ? err.message : 'Falha ao gerar arquivo ZIP do código-fonte.',
      });
    } finally {
      try {
        fs.unlinkSync(tmpZip);
      } catch {
        // ignore
      }
    }
  });

  const readUpdaterVersion = () => {
    try {
      const h = fs.readFileSync(path.join(SRC_DIR, 'updater.h'), 'utf8');
      const vMatch = h.match(/#define\s+AETHER_VERSION_STR\s+"([^"]+)"/);
      const cMatch = h.match(/#define\s+AETHER_VERSION_CODE\s+(\d+)/);
      return {
        version: vMatch ? vMatch[1] : '3.14.0',
        code: cMatch ? Number(cMatch[1]) : 420,
      };
    } catch {
      return { version: '3.14.0', code: 420 };
    }
  };

  app.get('/ota/manifest.txt', (_req, res) => {
    const kernelPath = path.join(SRC_DIR, 'kernel.bin');
    const apkgPath = path.join(SRC_DIR, 'apkg.bin');
    const kernelBuf = fs.existsSync(kernelPath) ? fs.readFileSync(kernelPath) : Buffer.alloc(0);
    const apkgBuf = fs.existsSync(apkgPath) ? fs.readFileSync(apkgPath) : Buffer.alloc(0);
    const kernelCrc = (zlib.crc32(kernelBuf) >>> 0).toString(16).padStart(8, '0');
    const apkgCrc = (zlib.crc32(apkgBuf) >>> 0).toString(16).padStart(8, '0');
    const ver = readUpdaterVersion();

    const body =
      `CODE=${ver.code}\n` +
      `VERSION=${ver.version}\n` +
      `BIN_URL=/ota/kernel.bin\n` +
      `APKG_URL=/ota/apkg.bin\n` +
      `CHANGELOG=OTA dual (kernel + APKG) + AetherRAR + FAT32 + MiniJS v2\n` +
      `CRC32=${kernelCrc}\n` +
      `APKG_CRC32=${apkgCrc}\n` +
      `SIZE=${kernelBuf.length}\n` +
      `APKG_SIZE=${apkgBuf.length}\n`;

    res.setHeader('Content-Type', 'text/plain; charset=utf-8');
    res.setHeader('Content-Length', Buffer.byteLength(body, 'utf8'));
    res.setHeader('Cache-Control', 'no-store, no-cache, must-revalidate');
    res.setHeader('Access-Control-Allow-Origin', '*');
    res.send(body);
  });

  app.get('/ota/kernel.bin', (_req, res) => {
    const kernelPath = path.join(SRC_DIR, 'kernel.bin');
    if (!fs.existsSync(kernelPath)) {
      res.status(404).send('Kernel not found');
      return;
    }
    const stat = fs.statSync(kernelPath);
    res.setHeader('Content-Type', 'application/octet-stream');
    res.setHeader('Content-Length', stat.size);
    res.setHeader('Cache-Control', 'no-store, no-cache, must-revalidate');
    res.setHeader('Access-Control-Allow-Origin', '*');
    fs.createReadStream(kernelPath).pipe(res);
  });

  app.get('/ota/apkg.bin', (_req, res) => {
    const apkgPath = path.join(SRC_DIR, 'apkg.bin');
    if (!fs.existsSync(apkgPath)) {
      res.status(404).send('APKG not found');
      return;
    }
    const stat = fs.statSync(apkgPath);
    res.setHeader('Content-Type', 'application/octet-stream');
    res.setHeader('Content-Length', stat.size);
    res.setHeader('Cache-Control', 'no-store, no-cache, must-revalidate');
    res.setHeader('Access-Control-Allow-Origin', '*');
    fs.createReadStream(apkgPath).pipe(res);
  });

  app.get('/ota/ota_server.py', (_req, res) => {
    const p = path.join(SRC_DIR, 'ota_server.py');
    if (!fs.existsSync(p)) {
      res.status(404).send('ota_server.py not found');
      return;
    }
    res.setHeader('Content-Type', 'text/x-python; charset=utf-8');
    res.setHeader('Content-Disposition', 'attachment; filename="ota_server.py"');
    res.setHeader('Cache-Control', 'no-store');
    fs.createReadStream(p).pipe(res);
  });

  app.get('/ota/ota-kit.zip', async (_req, res) => {
    const kernelPath = path.join(SRC_DIR, 'kernel.bin');
    const apkgPath = path.join(SRC_DIR, 'apkg.bin');
    const serverPath = path.join(SRC_DIR, 'ota_server.py');
    const updaterHPath = path.join(SRC_DIR, 'updater.h');
    if (!fs.existsSync(kernelPath) || !fs.existsSync(apkgPath) || !fs.existsSync(serverPath)) {
      res.status(404).send('OTA kit files missing');
      return;
    }

    const kernelBuf = fs.readFileSync(kernelPath);
    const apkgBuf = fs.readFileSync(apkgPath);
    const kernelCrc = (zlib.crc32(kernelBuf) >>> 0).toString(16).padStart(8, '0');
    const apkgCrc = (zlib.crc32(apkgBuf) >>> 0).toString(16).padStart(8, '0');
    const ver = readUpdaterVersion();

    const staticManifest =
      `CODE=${ver.code}\n` +
      `VERSION=${ver.version}\n` +
      `BIN_URL=kernel.bin\n` +
      `APKG_URL=apkg.bin\n` +
      `CHANGELOG=OTA dual (kernel + APKG) + AetherRAR + FAT32 + MiniJS v2\n` +
      `CRC32=${kernelCrc}\n` +
      `APKG_CRC32=${apkgCrc}\n` +
      `SIZE=${kernelBuf.length}\n` +
      `APKG_SIZE=${apkgBuf.length}\n`;

    const batContent =
      '@echo off\r\n' +
      'title Aether-x86 OTA Server (Gratis)\r\n' +
      'python ota_server.py --port 8080\r\n' +
      'pause\r\n';

    const readme =
      '=== Aether-x86 Kit Servidor OTA (100% GRATIS, sem cartao!) ===\r\n\r\n' +
      'OPCAO 1 - NO PC (Windows / Linux / macOS):\r\n' +
      '  1. Extraia este ZIP.\r\n' +
      '  2. No Windows, clique duas vezes em INICIAR_WINDOWS.bat\r\n' +
      '     (ou rode: python3 ota_server.py --port 8080)\r\n' +
      '  3. No notebook (Aether-x86), abra USB & Update e digite a URL\r\n' +
      '     mostrada no terminal (ex: http://192.168.1.50:8080/ota/manifest.txt).\r\n' +
      '  4. Quando tiver uma nova build, abra http://localhost:8080/ no navegador\r\n' +
      '     e envie kernel.bin / apkg.bin pelo formulario!\r\n\r\n' +
      'OPCAO 2 - NO CELULAR ANDROID (Termux, gratis):\r\n' +
      '  1. Instale o Termux (F-Droid) e rode: pkg install python\r\n' +
      '  2. Copie esta pasta e rode: python ota_server.py --port 8080\r\n' +
      '  3. Ligue a Ancoragem USB e clique em "Celular (GW)" no USB & Update!\r\n\r\n' +
      'OPCAO 3 - ONLINE NA INTERNET GRATIS (GitHub Pages, sem cartao):\r\n' +
      '  1. Crie um repositorio publico gratis no GitHub.\r\n' +
      '  2. Envie os 3 arquivos: manifest.txt, kernel.bin e apkg.bin.\r\n' +
      '  3. Ative Pages nas configuracoes e use:\r\n' +
      '     https://SEU-USUARIO.github.io/SEU-REPO/manifest.txt\r\n';

    const tmpZip = path.join(
      os.tmpdir(),
      `aether-ota-kit-${Date.now()}-${Math.random().toString(16).slice(2)}.zip`
    );
    const pyScript = [
      'import sys, zipfile',
      'out_zip, k, a, srv, uh, man, bat, rd = sys.argv[1:9]',
      'with zipfile.ZipFile(out_zip, "w", zipfile.ZIP_DEFLATED) as zf:',
      '    zf.write(k, "aether-ota/kernel.bin")',
      '    zf.write(a, "aether-ota/apkg.bin")',
      '    zf.write(srv, "aether-ota/ota_server.py")',
      '    if uh: zf.write(uh, "aether-ota/updater.h")',
      '    zf.writestr("aether-ota/manifest.txt", man)',
      '    zf.writestr("aether-ota/INICIAR_WINDOWS.bat", bat)',
      '    zf.writestr("aether-ota/LEIAME.txt", rd)',
    ].join('\n');

    try {
      await execFileAsync(
        'python3',
        ['-c', pyScript, tmpZip, kernelPath, apkgPath, serverPath, fs.existsSync(updaterHPath) ? updaterHPath : '', staticManifest, batContent, readme],
        { maxBuffer: 2 * 1024 * 1024 }
      );
      const zipBuf = fs.readFileSync(tmpZip);
      res.setHeader('Cache-Control', 'no-store');
      res.setHeader('Content-Type', 'application/zip');
      res.setHeader('Content-Disposition', 'attachment; filename="aether-ota-kit.zip"');
      res.send(zipBuf);
    } catch (err) {
      res.status(500).send(err instanceof Error ? err.message : 'Failed to build OTA kit');
    } finally {
      try {
        fs.unlinkSync(tmpZip);
      } catch {
        // ignore
      }
    }
  });

  app.get(['/ota', '/ota/index.html'], (_req, res) => {
    const kernelPath = path.join(SRC_DIR, 'kernel.bin');
    const apkgPath = path.join(SRC_DIR, 'apkg.bin');
    const kernelBuf = fs.existsSync(kernelPath) ? fs.readFileSync(kernelPath) : Buffer.alloc(0);
    const apkgBuf = fs.existsSync(apkgPath) ? fs.readFileSync(apkgPath) : Buffer.alloc(0);
    const kernelCrc = (zlib.crc32(kernelBuf) >>> 0).toString(16).padStart(8, '0');
    const apkgCrc = (zlib.crc32(apkgBuf) >>> 0).toString(16).padStart(8, '0');
    const ver = readUpdaterVersion();
    res.setHeader('Content-Type', 'text/html; charset=utf-8');
    res.send(`<!DOCTYPE html>
<html lang="pt-BR">
<head>
  <meta charset="utf-8" />
  <meta name="viewport" content="width=device-width, initial-scale=1" />
  <title>Aether-x86 OTA Server</title>
  <style>
    body { font-family: system-ui, sans-serif; background: #0f172a; color: #f8fafc; padding: 24px; margin: 0; }
    .card { background: #1e293b; border-radius: 12px; padding: 24px; max-width: 620px; margin: 0 auto; box-shadow: 0 4px 20px rgba(0,0,0,0.5); border: 1px solid #334155; }
    h1 { color: #38bdf8; margin-top: 0; font-size: 24px; }
    p { color: #94a3b8; line-height: 1.5; }
    .btn { display: inline-block; background: #2563eb; color: #fff; padding: 10px 16px; border-radius: 8px; text-decoration: none; font-weight: bold; margin-right: 8px; margin-top: 10px; font-size: 14px; }
    .btn:hover { background: #1d4ed8; }
    .btn-green { background: #16a34a; }
    .btn-green:hover { background: #15803d; }
    .info { background: #0f172a; border-radius: 8px; padding: 14px; margin: 16px 0; font-family: monospace; font-size: 13px; color: #38bdf8; border: 1px solid #1e293b; }
  </style>
</head>
<body>
  <div class="card">
    <h1>Aether-x86 OTA Update Server</h1>
    <p>Servidor ativo para atualizacao Over-The-Air (Kernel + APKG + Config LBA 1910).</p>
    <div class="info">
      <div>Kernel: <b>${formatBytes(kernelBuf.length)}</b> (LBA 1..N) · CRC32: <b>${kernelCrc}</b></div>
      <div>APKG Bundle: <b>${formatBytes(apkgBuf.length)}</b> (LBA 800..N) · CRC32: <b>${apkgCrc}</b></div>
      <div>Versao: <b>v${ver.version} (Build ${ver.code})</b></div>
    </div>
    <div>
      <a class="btn btn-green" href="/ota/ota-kit.zip">Baixar Kit Servidor OTA Gratis (.zip)</a>
      <a class="btn" href="/ota/manifest.txt">manifest.txt</a>
      <a class="btn" href="/ota/kernel.bin">kernel.bin</a>
      <a class="btn" href="/ota/apkg.bin">apkg.bin</a>
    </div>
  </div>
</body>
</html>`);
  });

  // =========================================================================
  // Real-time Multiplayer Game Server (HTTP + WebSocket + Aether compact TXT)
  // =========================================================================
  const mpEngine = new MultiplayerEngine();
  type WsClientMeta = { roomCode: string; pid: string; lobbyWatch: boolean };
  const wsClients = new Map<WebSocket, WsClientMeta>();

  const broadcastRoom = (room: MpRoom) => {
    for (const [sock, meta] of wsClients.entries()) {
      if (sock.readyState !== WebSocket.OPEN) continue;
      if (meta.roomCode === room.code) {
        const view = mpEngine.getClientView(room, meta.pid);
        sock.send(JSON.stringify({ type: 'state', state: view }));
      }
    }
  };

  const broadcastLobby = () => {
    const rooms = mpEngine.listRooms();
    const payload = JSON.stringify({ type: 'lobby', rooms });
    for (const [sock, meta] of wsClients.entries()) {
      if (sock.readyState !== WebSocket.OPEN) continue;
      if (meta.lobbyWatch) sock.send(payload);
    }
  };

  const sendMpRoomResponse = (
    res: express.Response,
    room: MpRoom,
    pid: string,
    format: string,
    extraText?: string
  ) => {
    res.setHeader('Cache-Control', 'no-store');
    if (format === 'txt') {
      res.setHeader('Content-Type', 'text/plain; charset=utf-8');
      let body = mpEngine.serializeClientViewText(room, pid);
      if (extraText) body = extraText + body;
      res.send(body);
    } else {
      res.json({ ok: true, pid, state: mpEngine.getClientView(room, pid) });
    }
  };

  app.get('/api/mp/lobby', (req, res) => {
    res.setHeader('Cache-Control', 'no-store');
    const format = String(req.query.format || '');
    if (format === 'txt') {
      res.setHeader('Content-Type', 'text/plain; charset=utf-8');
      res.send(mpEngine.serializeLobbyText());
      return;
    }
    res.json({
      ok: true,
      games: GAME_TITLES,
      rooms: mpEngine.listRooms(),
    });
  });

  const handleMpJoin = (
    params: { game?: unknown; room?: unknown; code?: unknown; name?: unknown; pid?: unknown },
    format: string,
    res: express.Response
  ) => {
    const result = mpEngine.joinOrCreateRoom({
      game: params.game,
      roomCode: params.room ?? params.code,
      name: params.name,
      existingPid: params.pid,
    });
    if (!result.ok) {
      if (format === 'txt') {
        res.status(400).type('text/plain').send(`OK=0\nERR=${result.error}\n`);
      } else {
        res.status(400).json({ ok: false, error: result.error });
      }
      return;
    }
    broadcastRoom(result.room);
    broadcastLobby();
    sendMpRoomResponse(res, result.room, result.pid, format, `PID=${result.pid}\n`);
  };

  app.post('/api/mp/join', (req, res) => {
    handleMpJoin(req.body || {}, String(req.query.format || req.body?.format || ''), res);
  });

  app.get('/api/mp/join', (req, res) => {
    handleMpJoin(
      {
        game: req.query.game,
        room: req.query.room ?? req.query.code,
        name: req.query.name,
        pid: req.query.pid,
      },
      String(req.query.format || ''),
      res
    );
  });

  app.get('/api/mp/state', (req, res) => {
    const code = sanitizeRoomCode(req.query.room ?? req.query.code);
    const pid = String(req.query.pid || '');
    const format = String(req.query.format || '');
    const room = mpEngine.getRoom(code);
    if (!room) {
      if (format === 'txt') {
        res.status(404).type('text/plain').send('OK=0\nERR=Sala nao encontrada.\n');
      } else {
        res.status(404).json({ ok: false, error: 'Sala nao encontrada.' });
      }
      return;
    }
    sendMpRoomResponse(res, room, pid, format);
  });

  const handleMpAction = (
    params: { code?: unknown; room?: unknown; pid?: unknown; op?: unknown; a?: unknown; b?: unknown },
    format: string,
    res: express.Response
  ) => {
    const result = mpEngine.performAction({
      code: params.room ?? params.code,
      pid: params.pid,
      op: params.op,
      a: params.a,
      b: params.b,
    });
    if (!result.ok) {
      if (format === 'txt') {
        res.status(400).type('text/plain').send(`OK=0\nERR=${result.error}\n`);
      } else {
        res.status(400).json({ ok: false, error: result.error });
      }
      return;
    }
    broadcastRoom(result.room);
    broadcastLobby();
    sendMpRoomResponse(res, result.room, String(params.pid || ''), format);
  };

  app.post('/api/mp/act', (req, res) => {
    handleMpAction(req.body || {}, String(req.query.format || req.body?.format || ''), res);
  });

  // Token-authenticated GET endpoint for bare-metal HTTPS client (tls_https_download only does GET)
  app.get('/api/mp/do', (req, res) => {
    const format = String(req.query.format || '');
    if (req.query.op === 'chat') {
      const chatRes = mpEngine.sendChat(
        sanitizeRoomCode(req.query.room ?? req.query.code),
        req.query.pid,
        req.query.text
      );
      if (!chatRes.ok) {
        if (format === 'txt') res.status(400).type('text/plain').send(`OK=0\nERR=${chatRes.error}\n`);
        else res.status(400).json({ ok: false, error: chatRes.error });
        return;
      }
      broadcastRoom(chatRes.room);
      sendMpRoomResponse(res, chatRes.room, String(req.query.pid || ''), format);
      return;
    }
    if (req.query.op === 'leave') {
      const code = sanitizeRoomCode(req.query.room ?? req.query.code);
      const updated = mpEngine.leaveRoom(code, req.query.pid);
      if (updated) broadcastRoom(updated);
      broadcastLobby();
      res.type('text/plain').send('OK=1\nLEFT=1\n');
      return;
    }
    handleMpAction(
      {
        room: req.query.room ?? req.query.code,
        pid: req.query.pid,
        op: req.query.op,
        a: req.query.a,
        b: req.query.b,
      },
      format,
      res
    );
  });

  app.post('/api/mp/chat', (req, res) => {
    const format = String(req.query.format || req.body?.format || '');
    const chatRes = mpEngine.sendChat(
      sanitizeRoomCode(req.body?.room ?? req.body?.code),
      req.body?.pid,
      req.body?.text
    );
    if (!chatRes.ok) {
      if (format === 'txt') res.status(400).type('text/plain').send(`OK=0\nERR=${chatRes.error}\n`);
      else res.status(400).json({ ok: false, error: chatRes.error });
      return;
    }
    broadcastRoom(chatRes.room);
    sendMpRoomResponse(res, chatRes.room, String(req.body?.pid || ''), format);
  });

  app.post('/api/mp/leave', (req, res) => {
    const code = sanitizeRoomCode(req.body?.room ?? req.body?.code);
    const updated = mpEngine.leaveRoom(code, req.body?.pid);
    if (updated) broadcastRoom(updated);
    broadcastLobby();
    res.json({ ok: true });
  });

  if (process.env.NODE_ENV === 'production') {
    const distDir = path.join(ROOT_DIR, 'dist');
    app.use(express.static(distDir));
    app.get(/.*/, (_req, res) => {
      res.sendFile(path.join(distDir, 'index.html'));
    });
  } else {
    const { createServer: createViteServer } = await import('vite');
    const vite = await createViteServer({
      server: { middlewareMode: true },
      appType: 'spa',
    });
    app.use(vite.middlewares);
  }

  const httpServer = http.createServer(app);
  const wss = new WebSocketServer({
    server: httpServer,
    path: '/ws/mp',
    maxPayload: 8192,
  });

  wss.on('connection', (ws) => {
    wsClients.set(ws, { roomCode: '', pid: '', lobbyWatch: true });
    ws.send(JSON.stringify({ type: 'lobby', rooms: mpEngine.listRooms() }));

    ws.on('message', (raw) => {
      let msg: Record<string, unknown>;
      try {
        msg = JSON.parse(raw.toString('utf8'));
      } catch {
        ws.send(JSON.stringify({ type: 'error', error: 'JSON invalido.' }));
        return;
      }
      if (!msg || typeof msg !== 'object') return;
      const meta = wsClients.get(ws);
      if (!meta) return;

      const t = String(msg.type || '');
      if (t === 'lobby') {
        meta.lobbyWatch = true;
        ws.send(JSON.stringify({ type: 'lobby', rooms: mpEngine.listRooms() }));
        return;
      }
      if (t === 'join') {
        const resJoin = mpEngine.joinOrCreateRoom({
          game: msg.game,
          roomCode: msg.room ?? msg.code,
          name: msg.name,
          existingPid: msg.pid,
        });
        if (!resJoin.ok) {
          ws.send(JSON.stringify({ type: 'error', error: resJoin.error }));
          return;
        }
        meta.roomCode = resJoin.room.code;
        meta.pid = resJoin.pid;
        ws.send(
          JSON.stringify({
            type: 'joined',
            code: resJoin.room.code,
            seat: resJoin.seat,
            pid: resJoin.pid,
            state: mpEngine.getClientView(resJoin.room, resJoin.pid),
          })
        );
        broadcastRoom(resJoin.room);
        broadcastLobby();
        return;
      }
      if (t === 'watch') {
        const code = sanitizeRoomCode(msg.room ?? msg.code);
        const room = mpEngine.getRoom(code);
        if (!room) {
          ws.send(JSON.stringify({ type: 'error', error: 'Sala nao encontrada.' }));
          return;
        }
        meta.roomCode = room.code;
        meta.pid = typeof msg.pid === 'string' ? msg.pid : '';
        ws.send(JSON.stringify({ type: 'state', state: mpEngine.getClientView(room, meta.pid) }));
        return;
      }
      if (t === 'act') {
        const roomCode = sanitizeRoomCode(msg.room ?? msg.code) || meta.roomCode;
        const pid = typeof msg.pid === 'string' && msg.pid ? msg.pid : meta.pid;
        const actRes = mpEngine.performAction({
          code: roomCode,
          pid,
          op: msg.op,
          a: msg.a,
          b: msg.b,
        });
        if (!actRes.ok) {
          ws.send(JSON.stringify({ type: 'error', error: actRes.error }));
          return;
        }
        broadcastRoom(actRes.room);
        broadcastLobby();
        return;
      }
      if (t === 'chat') {
        const roomCode = sanitizeRoomCode(msg.room ?? msg.code) || meta.roomCode;
        const pid = typeof msg.pid === 'string' && msg.pid ? msg.pid : meta.pid;
        const chatRes = mpEngine.sendChat(roomCode, pid, msg.text);
        if (!chatRes.ok) {
          ws.send(JSON.stringify({ type: 'error', error: chatRes.error }));
          return;
        }
        broadcastRoom(chatRes.room);
        return;
      }
      if (t === 'leave') {
        const roomCode = sanitizeRoomCode(msg.room ?? msg.code) || meta.roomCode;
        const pid = typeof msg.pid === 'string' && msg.pid ? msg.pid : meta.pid;
        const updated = mpEngine.leaveRoom(roomCode, pid);
        meta.roomCode = '';
        meta.pid = '';
        if (updated) broadcastRoom(updated);
        broadcastLobby();
      }
    });

    ws.on('close', () => {
      wsClients.delete(ws);
    });
  });

  // Live server tick for Snake Arena Multiplayer (180ms)
  setInterval(() => {
    const stepped = mpEngine.stepAllSnakeRooms();
    for (const room of stepped) {
      broadcastRoom(room);
    }
  }, 180);

  const port = Number(process.env.PORT) || 3000;
  httpServer.listen(port, '0.0.0.0', () => {
    console.log(`Aether-x86 Studio listening on http://localhost:${port}`);
  });
}

startServer().catch((err) => {
  console.error('Failed to start server:', err);
  process.exit(1);
});
