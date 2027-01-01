import { useState } from 'react';
import { Download, Hammer, Play, RefreshCw } from 'lucide-react';
import type { BuildResult, SystemInfo } from '../types';
import { computeBudgetStatus, formatBytes, formatInt } from '../utils/aether';
import { DownloadHelperBanner, type ActiveDownloadTarget } from './DownloadHelperBanner';

interface BuildViewProps {
  info: SystemInfo | null;
  lastBuild: BuildResult | null;
  isBuilding: boolean;
  onBuild: (clean: boolean) => void;
  onBootBuilt: () => void;
}

export function BuildView({
  info,
  lastBuild,
  isBuilding,
  onBuild,
  onBootBuilt,
}: BuildViewProps) {
  const sections = info?.elfSections;
  const [dlTarget, setDlTarget] = useState<ActiveDownloadTarget | null>(null);

  return (
    <div className="flex flex-col gap-6">
      {/* Header actions */}
      <div className="flex flex-wrap items-end justify-between gap-4">
        <div>
          <h1 className="text-xl font-semibold text-[#e6edf3]">Compilação e binários</h1>
          <p className="text-sm text-[#94a3b8] mt-1">
            Compilação bare-metal i486 (GCC + GAS + LD + mkfat32.py) gerando imagem de disco de 34 MB.
          </p>
        </div>

        <div className="flex flex-wrap items-center gap-2">
          <button
            type="button"
            onClick={() => onBuild(true)}
            disabled={isBuilding}
            className="inline-flex items-center gap-1.5 px-3.5 py-2 text-xs font-medium rounded-lg bg-[#121721] border border-[#1e2633] text-[#e6edf3] hover:bg-[#1a2230] transition-colors disabled:opacity-40 cursor-pointer whitespace-nowrap"
          >
            <RefreshCw className={`w-3.5 h-3.5 ${isBuilding ? 'animate-spin' : ''}`} />
            Limpar e recompilar
          </button>
          <button
            type="button"
            onClick={() => onBuild(false)}
            disabled={isBuilding}
            className="inline-flex items-center gap-1.5 px-4 py-2 text-xs font-medium rounded-lg bg-[#2563eb] text-white hover:bg-[#1d4ed8] transition-colors disabled:opacity-50 cursor-pointer whitespace-nowrap"
          >
            <Hammer className="w-3.5 h-3.5" />
            {isBuilding ? 'Compilando...' : 'Compilar agora'}
          </button>
          <button
            type="button"
            onClick={onBootBuilt}
            disabled={!info?.hasBuiltImage || isBuilding}
            className="inline-flex items-center gap-1.5 px-3.5 py-2 text-xs font-medium rounded-lg bg-[#1a2230] border border-[#2a3446] text-[#e6edf3] hover:bg-[#232d3f] transition-colors disabled:opacity-40 cursor-pointer whitespace-nowrap"
          >
            <Play className="w-3.5 h-3.5" />
            Executar no emulador
          </button>
        </div>
      </div>

      {/* Binary budgets */}
      <section className="bg-[#121721] border border-[#1e2633] rounded-xl overflow-hidden">
        <div className="px-5 py-3.5 border-b border-[#1e2633] flex items-center justify-between">
          <h2 className="text-sm font-semibold text-[#e6edf3]">Orçamento de espaço no disco</h2>
          <div className="flex items-center gap-3">
            <a
              href="/api/image?variant=built&download=1&gz=1"
              target="_blank"
              rel="noopener noreferrer"
              onClick={() =>
                setDlTarget({
                  url: '/api/image?variant=built&download=1&gz=1',
                  fileName: 'aether-x86-c700.img.gz',
                })
              }
              className="inline-flex items-center gap-1.5 text-xs font-medium text-[#60a5fa] hover:text-[#93c5fd] transition-colors cursor-pointer"
            >
              <Download className="w-3.5 h-3.5" />
              .img.gz
            </a>
            <a
              href="/api/image?variant=built&download=1"
              target="_blank"
              rel="noopener noreferrer"
              onClick={() =>
                setDlTarget({
                  url: '/api/image?variant=built&download=1',
                  fileName: 'aether-x86-c700.img',
                })
              }
              className="inline-flex items-center gap-1.5 text-xs font-medium text-[#94a3b8] hover:text-[#e6edf3] transition-colors cursor-pointer"
            >
              <Download className="w-3.5 h-3.5" />
              .img (34 MB)
            </a>
          </div>
        </div>
        {dlTarget && (
          <div className="px-5 py-3 border-b border-[#1e2633]">
            <DownloadHelperBanner
              compact
              target={dlTarget}
              onDismiss={() => setDlTarget(null)}
            />
          </div>
        )}

        <div className="divide-y divide-[#1e2633]">
          {(info?.budgets ?? []).map((item) => {
            const st = computeBudgetStatus(item);
            return (
              <div
                key={item.id}
                className="px-5 py-4 grid grid-cols-1 md:grid-cols-[180px_1fr_200px_120px] gap-4 items-center"
              >
                <div>
                  <div className="font-mono text-sm font-medium text-[#e6edf3]">{item.name}</div>
                  <div className="text-xs text-[#64748b] mt-0.5">{item.location}</div>
                </div>

                <div className="flex flex-col gap-1.5">
                  <div className="h-2 w-full rounded-full bg-[#0b0e14] overflow-hidden">
                    <div
                      className={`h-full rounded-full transition-all duration-300 ${
                        st.state === 'critical'
                          ? 'bg-[#dc2626]'
                          : st.state === 'warning'
                          ? 'bg-[#d97706]'
                          : 'bg-[#16a34a]'
                      }`}
                      style={{ width: `${st.pct}%` }}
                    />
                  </div>
                  <div className="flex items-center justify-between text-xs text-[#94a3b8]">
                    <span className="font-mono tabular-nums">
                      {item.sectors} / {item.maxSectors} setores
                    </span>
                    <span className="tabular-nums">
                      {st.remainingBytes > 0
                        ? `${formatBytes(st.remainingBytes)} livres`
                        : st.remainingBytes === 0
                        ? '0 B livres'
                        : `${formatBytes(Math.abs(st.remainingBytes))} acima`}
                    </span>
                  </div>
                </div>

                <div className="text-left md:text-right font-mono text-xs tabular-nums text-[#e6edf3]">
                  {formatInt(item.bytes)} / {formatInt(item.maxBytes)} B
                </div>

                <div
                  className={`text-left md:text-right text-xs font-medium ${
                    st.state === 'critical'
                      ? 'text-[#f87171]'
                      : st.state === 'warning'
                      ? 'text-[#fbbf24]'
                      : 'text-[#4ade80]'
                  }`}
                >
                  {st.label}
                </div>
              </div>
            );
          })}
        </div>
      </section>

      {/* Build output console */}
      <section className="bg-[#121721] border border-[#1e2633] rounded-xl overflow-hidden">
        <div className="px-5 py-3.5 border-b border-[#1e2633] flex flex-wrap items-center justify-between gap-2">
          <h2 className="text-sm font-semibold text-[#e6edf3]">Saída da compilação</h2>
          {lastBuild ? (
            <div className="text-xs text-[#94a3b8] tabular-nums">
              <span className={lastBuild.ok ? 'text-[#4ade80] font-medium' : 'text-[#f87171] font-medium'}>
                {lastBuild.ok ? 'Sucesso' : `Falhou (código ${lastBuild.exitCode})`}
              </span>
              <span className="mx-2">·</span>
              <span>{(lastBuild.durationMs / 1000).toFixed(2)}s</span>
              <span className="mx-2">·</span>
              <span>
                {lastBuild.warnings} aviso{lastBuild.warnings === 1 ? '' : 's'}
              </span>
              <span className="mx-2">·</span>
              <span>
                {lastBuild.errors} erro{lastBuild.errors === 1 ? '' : 's'}
              </span>
            </div>
          ) : (
            <span className="text-xs text-[#64748b]">Clique em Compilar agora para ver o log completo</span>
          )}
        </div>
        <pre className="p-4 bg-[#0b0e14] font-mono text-xs leading-relaxed text-[#cbd5e1] overflow-x-auto max-h-[280px] whitespace-pre-wrap">
          {isBuilding
            ? 'Executando make -C aether-x86 -j4...'
            : lastBuild?.output || 'Nenhuma compilação iniciada nesta sessão. A imagem inicial já foi compilada durante o download.'}
        </pre>
      </section>

      {/* ELF sections & top symbols */}
      <div className="grid grid-cols-1 lg:grid-cols-[320px_1fr] gap-6 items-start">
        <section className="bg-[#121721] border border-[#1e2633] rounded-xl overflow-hidden">
          <div className="px-5 py-3.5 border-b border-[#1e2633]">
            <h2 className="text-sm font-semibold text-[#e6edf3]">Seções do kernel.elf</h2>
          </div>
          {sections ? (
            <dl className="divide-y divide-[#1e2633] text-sm">
              <div className="px-5 py-3 flex items-center justify-between">
                <dt className="font-mono text-xs text-[#94a3b8]">.text + .rodata</dt>
                <dd className="font-mono text-xs tabular-nums text-[#e6edf3]">
                  {formatInt(sections.text)} B ({formatBytes(sections.text)})
                </dd>
              </div>
              <div className="px-5 py-3 flex items-center justify-between">
                <dt className="font-mono text-xs text-[#94a3b8]">.data</dt>
                <dd className="font-mono text-xs tabular-nums text-[#e6edf3]">
                  {formatInt(sections.data)} B ({formatBytes(sections.data)})
                </dd>
              </div>
              <div className="px-5 py-3 flex items-center justify-between">
                <dt className="font-mono text-xs text-[#94a3b8]">.bss (RAM)</dt>
                <dd className="font-mono text-xs tabular-nums text-[#e6edf3]">
                  {formatInt(sections.bss)} B ({formatBytes(sections.bss)})
                </dd>
              </div>
              <div className="px-5 py-3 flex items-center justify-between font-medium">
                <dt className="text-xs text-[#e6edf3]">Total na memória</dt>
                <dd className="font-mono text-xs tabular-nums text-[#e6edf3]">
                  {formatInt(sections.total)} B ({formatBytes(sections.total)})
                </dd>
              </div>
            </dl>
          ) : (
            <div className="p-5 text-xs text-[#64748b]">Execute uma compilação para inspecionar as seções.</div>
          )}
        </section>

        <section className="bg-[#121721] border border-[#1e2633] rounded-xl overflow-hidden">
          <div className="px-5 py-3.5 border-b border-[#1e2633]">
            <h2 className="text-sm font-semibold text-[#e6edf3]">20 maiores símbolos no kernel</h2>
          </div>
          <div className="overflow-x-auto">
            <table className="w-full text-left border-collapse">
              <thead>
                <tr className="border-b border-[#1e2633] text-xs font-medium text-[#94a3b8]">
                  <th className="py-2.5 px-5">Símbolo</th>
                  <th className="py-2.5 px-4">Tipo</th>
                  <th className="py-2.5 px-4 text-right">Endereço</th>
                  <th className="py-2.5 px-5 text-right">Tamanho</th>
                </tr>
              </thead>
              <tbody className="divide-y divide-[#1e2633] text-xs">
                {(info?.topSymbols ?? []).map((sym) => (
                  <tr key={`${sym.address}-${sym.name}`} className="hover:bg-[#1a2230]/60 transition-colors">
                    <td className="py-2 px-5 font-mono text-[#e6edf3]">{sym.name}</td>
                    <td className="py-2 px-4 font-mono text-[#94a3b8]">{sym.type}</td>
                    <td className="py-2 px-4 font-mono tabular-nums text-right text-[#94a3b8]">
                      {sym.address}
                    </td>
                    <td className="py-2 px-5 font-mono tabular-nums text-right text-[#e6edf3]">
                      {formatInt(sym.size)} B
                    </td>
                  </tr>
                ))}
                {(info?.topSymbols ?? []).length === 0 && (
                  <tr>
                    <td colSpan={4} className="py-6 px-5 text-[#64748b]">
                      Nenhum símbolo disponível.
                    </td>
                  </tr>
                )}
              </tbody>
            </table>
          </div>
        </section>
      </div>
    </div>
  );
}
