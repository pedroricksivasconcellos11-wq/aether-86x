import { AlertTriangle, ArrowRight, Info } from 'lucide-react';
import type { AuditFinding } from '../types';

interface AuditViewProps {
  findings: AuditFinding[];
  loading: boolean;
  onOpenFile: (name: string) => void;
}

export function AuditView({ findings, loading, onOpenFile }: AuditViewProps) {
  const warningsCount = findings.filter((f) => f.severity === 'warning').length;
  const infoCount = findings.filter((f) => f.severity === 'info').length;

  return (
    <div className="flex flex-col gap-6 w-full">
      <div>
        <h1 className="text-xl font-semibold text-[#e6edf3]">Auditoria técnica do código baixado</h1>
        <p className="text-sm text-[#94a3b8] mt-1">
          Achados reais levantados diretamente do repositório antes de qualquer alteração.{' '}
          {!loading && (
            <span className="tabular-nums">
              {warningsCount} atenção · {infoCount} informativo{infoCount === 1 ? '' : 's'}
            </span>
          )}
        </p>
      </div>

      {loading ? (
        <div className="bg-[#121721] border border-[#1e2633] rounded-xl p-6 text-sm text-[#94a3b8]">
          Analisando arquivos e binários...
        </div>
      ) : findings.length === 0 ? (
        <div className="bg-[#121721] border border-[#1e2633] rounded-xl p-6 text-sm text-[#94a3b8]">
          Nenhum apontamento encontrado nesta análise.
        </div>
      ) : (
        <div className="bg-[#121721] border border-[#1e2633] rounded-xl divide-y divide-[#1e2633]">
          {findings.map((item) => {
            const isWarn = item.severity === 'warning';
            return (
              <article key={item.id} className="p-5 flex flex-col gap-2.5">
                <div className="flex flex-wrap items-start justify-between gap-3">
                  <div className="flex items-start gap-2.5 min-w-0">
                    {isWarn ? (
                      <AlertTriangle className="w-4 h-4 text-[#fbbf24] shrink-0 mt-0.5" />
                    ) : (
                      <Info className="w-4 h-4 text-[#60a5fa] shrink-0 mt-0.5" />
                    )}
                    <div>
                      <div className="flex flex-wrap items-center gap-2">
                        <h2 className="text-sm font-semibold text-[#e6edf3]">{item.title}</h2>
                        <span
                          className={`text-xs font-medium ${
                            isWarn ? 'text-[#fbbf24]' : 'text-[#60a5fa]'
                          }`}
                        >
                          · {isWarn ? 'Atenção' : 'Info'}
                        </span>
                      </div>
                      <p className="text-sm text-[#cbd5e1] mt-1">{item.summary}</p>
                    </div>
                  </div>

                  {item.file && (
                    <button
                      type="button"
                      onClick={() => onOpenFile(item.file!)}
                      className="inline-flex items-center gap-1.5 px-3 py-1.5 text-xs font-medium rounded-md border border-[#1e2633] text-[#e6edf3] hover:bg-[#1a2230] transition-colors cursor-pointer whitespace-nowrap shrink-0"
                    >
                      <span className="font-mono">
                        {item.file}
                        {item.line ? `:${item.line}` : ''}
                      </span>
                      <ArrowRight className="w-3.5 h-3.5 text-[#94a3b8]" />
                    </button>
                  )}
                </div>

                <p className="text-xs text-[#94a3b8] leading-relaxed pl-6">{item.detail}</p>
              </article>
            );
          })}
        </div>
      )}
    </div>
  );
}
