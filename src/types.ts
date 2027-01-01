export type FileCategory =
  | 'Boot & Núcleo'
  | 'Interface & Apps'
  | 'Drivers'
  | 'Rede & TLS'
  | 'Armazenamento'
  | 'Build';

export interface SourceFileMeta {
  name: string;
  size: number;
  lines: number;
  category: FileCategory;
  editable: boolean;
}

export interface BinaryBudgetItem {
  id: 'boot' | 'vbe' | 'kernel';
  name: string;
  bytes: number;
  maxBytes: number;
  sectors: number;
  maxSectors: number;
  location: string;
}

export interface ElfSectionInfo {
  text: number;
  data: number;
  bss: number;
  total: number;
}

export interface SymbolEntry {
  address: string;
  size: number;
  type: string;
  name: string;
}

export interface SystemInfo {
  version: string;
  versionCode: number;
  totalFiles: number;
  totalLines: number;
  hasOrigImage: boolean;
  hasBuiltImage: boolean;
  hasUefiImage: boolean;
  builtImgBytes: number;
  origImgBytes: number;
  uefiImgBytes: number;
  diffBytes: number | null;
  budgets: BinaryBudgetItem[];
  elfSections: ElfSectionInfo | null;
  topSymbols: SymbolEntry[];
  lastBuildMs: number | null;
  lastBuildOk: boolean | null;
}

export interface SearchMatch {
  file: string;
  line: number;
  text: string;
}

export interface BuildResult {
  ok: boolean;
  clean: boolean;
  exitCode: number;
  durationMs: number;
  output: string;
  warnings: number;
  errors: number;
  info: SystemInfo;
}

export interface AuditFinding {
  id: string;
  severity: 'warning' | 'info';
  title: string;
  summary: string;
  detail: string;
  file?: string;
  line?: number;
}

export interface DiskVideoMeta {
  name: string;
  size: number;
  width: number;
  height: number;
  fps: number;
  frameCount: number;
  durationSec: number;
  fat32Path: string;
}

export type ImageVariant = 'built' | 'orig';
export type StudioTab = 'emulator' | 'cs16' | 'ota' | 'multiplayer' | 'youtube' | 'code' | 'build' | 'audit';
