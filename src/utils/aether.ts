import type { FileCategory, BinaryBudgetItem } from '../types';

const ALLOWED_EXTS = new Set(['.c', '.h', '.s', '.ld', '.py']);

export function isValidSourceFilename(name: string): boolean {
  if (!name || name.length > 80) return false;
  if (name.includes('/') || name.includes('\\') || name.includes('..')) return false;
  if (name === 'Makefile') return true;
  if (!/^[A-Za-z0-9_.-]+$/.test(name)) return false;
  const dot = name.lastIndexOf('.');
  if (dot <= 0) return false;
  return ALLOWED_EXTS.has(name.slice(dot));
}

export function categorizeSourceFile(name: string): FileCategory {
  const lower = name.toLowerCase();
  if (lower === 'makefile' || lower.endsWith('.ld') || lower.startsWith('mk') && lower.endsWith('.py')) {
    return 'Build';
  }
  if (
    lower.startsWith('net') ||
    lower.startsWith('tls') ||
    lower.startsWith('http_') ||
    lower.startsWith('rtl81') ||
    lower.startsWith('usb_net') ||
    lower.startsWith('updater')
  ) {
    return 'Rede & TLS';
  }
  if (
    lower.startsWith('ata') ||
    lower.startsWith('disk') ||
    lower.startsWith('fat32') ||
    lower.startsWith('ramfs')
  ) {
    return 'Armazenamento';
  }
  if (
    lower.startsWith('gui') ||
    lower.startsWith('desktop') ||
    lower.startsWith('browser_gui') ||
    lower.startsWith('xp_apps') ||
    lower.startsWith('extra_apps') ||
    lower.startsWith('apps') ||
    lower.startsWith('minicraft') ||
    lower.startsWith('editor') ||
    lower.startsWith('shell') ||
    lower.startsWith('font')
  ) {
    return 'Interface & Apps';
  }
  if (
    lower.startsWith('vga') ||
    lower.startsWith('gfx') ||
    lower.startsWith('keyboard') ||
    lower.startsWith('mouse') ||
    lower.startsWith('pci') ||
    lower.startsWith('hda') ||
    lower.startsWith('power') ||
    lower.startsWith('timer')
  ) {
    return 'Drivers';
  }
  return 'Boot & Núcleo';
}

export interface BudgetStatus {
  pct: number;
  remainingBytes: number;
  state: 'nominal' | 'warning' | 'critical';
  label: string;
}

export function computeBudgetStatus(item: BinaryBudgetItem): BudgetStatus {
  if (item.maxBytes <= 0) {
    return { pct: 0, remainingBytes: 0, state: 'nominal', label: 'Normal' };
  }
  const pct = Math.min(100, Math.max(0, (item.bytes / item.maxBytes) * 100));
  const remainingBytes = item.maxBytes - item.bytes;
  if (remainingBytes < 0) {
    return { pct: 100, remainingBytes, state: 'critical', label: 'Excedeu' };
  }
  if (item.id === 'boot' && item.bytes === item.maxBytes) {
    return { pct: 100, remainingBytes: 0, state: 'nominal', label: 'MBR exato' };
  }
  if (pct >= 90) {
    return { pct, remainingBytes, state: 'warning', label: 'Limite próximo' };
  }
  return { pct, remainingBytes, state: 'nominal', label: 'Folga segura' };
}

export function parseBuildDiagnostics(output: string): { warnings: number; errors: number } {
  let warnings = 0;
  let errors = 0;
  const lines = output.split(/\r?\n/);
  for (const line of lines) {
    if (/\berror:/i.test(line) || /\bERRO:/i.test(line) || /\bundefined reference\b/i.test(line)) {
      errors++;
    } else if (/\bwarning:/i.test(line)) {
      warnings++;
    }
  }
  return { warnings, errors };
}

export function formatBytes(bytes: number): string {
  const abs = Math.abs(bytes);
  const sign = bytes < 0 ? '-' : '';
  if (abs < 1024) return `${sign}${abs} B`;
  if (abs < 1024 * 1024) return `${sign}${(abs / 1024).toFixed(1)} KB`;
  return `${sign}${(abs / (1024 * 1024)).toFixed(2)} MB`;
}

export function formatInt(n: number): string {
  return n.toLocaleString('pt-BR');
}
