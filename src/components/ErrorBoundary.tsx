import { Component, type ErrorInfo, type ReactNode } from 'react';
import { AlertTriangle, RotateCcw } from 'lucide-react';
import { FIRESTORE_UPGRADE_URL } from '../firebase';

interface Props {
  children: ReactNode;
}

interface State {
  hasError: boolean;
  message: string;
  isQuota: boolean;
}

export class ErrorBoundary extends Component<Props, State> {
  state: State = {
    hasError: false,
    message: '',
    isQuota: false,
  };

  static getDerivedStateFromError(error: Error): State {
    const raw = error.message || 'Erro inesperado.';
    let parsedMessage = raw;
    try {
      const obj = JSON.parse(raw) as { error?: string; operationType?: string; path?: string };
      if (obj && typeof obj.error === 'string') {
        parsedMessage = `${obj.operationType ?? 'op'} em ${obj.path ?? 'firestore'}: ${obj.error}`;
      }
    } catch {
      // plain error message
    }
    const isQuota = parsedMessage.includes('Quota exceeded') || parsedMessage.includes('resource-exhausted');
    return {
      hasError: true,
      message: parsedMessage,
      isQuota,
    };
  }

  componentDidCatch(error: Error, info: ErrorInfo) {
    console.error('UI ErrorBoundary caught error:', error, info);
  }

  render() {
    if (!this.state.hasError) {
      return this.props.children;
    }

    return (
      <div className="min-h-screen bg-[#0b0e14] text-[#e6edf3] flex items-center justify-center p-6">
        <div className="max-w-lg w-full rounded-xl border border-[#7f1d1d]/70 bg-[#111622] p-6 space-y-4">
          <div className="flex items-center gap-3 text-[#fca5a5]">
            <AlertTriangle className="w-6 h-6 shrink-0" />
            <h1 className="text-lg font-semibold">Ocorreu um erro de sincronização</h1>
          </div>
          <p className="text-sm text-[#cbd5e1] break-words">{this.state.message}</p>
          {this.state.isQuota && (
            <p className="text-xs text-[#fde68a] bg-[#451a03]/60 border border-[#92400e]/60 rounded-lg p-3">
              A cota diária gratuita do Firestore foi atingida (reinicia à meia-noite no horário do Pacífico).{' '}
              <a
                href={FIRESTORE_UPGRADE_URL}
                target="_blank"
                rel="noreferrer"
                className="underline font-medium"
              >
                Abrir painel do banco de dados
              </a>
            </p>
          )}
          <button
            type="button"
            onClick={() => window.location.reload()}
            className="inline-flex items-center gap-2 px-4 py-2 rounded-lg bg-[#2563eb] hover:bg-[#1d4ed8] text-sm font-medium text-white cursor-pointer"
          >
            <RotateCcw className="w-4 h-4" />
            Recarregar aplicativo
          </button>
        </div>
      </div>
    );
  }
}
