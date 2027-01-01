export interface PointerLockHost {
  contains?: ((node: Node | null) => boolean) | ((node: unknown) => boolean);
  querySelector?: (selector: string) => { requestPointerLock?: () => unknown } | null;
  requestPointerLock?: () => unknown;
}

export type EmulatorPhase = 'loading' | 'running' | 'paused' | 'error' | 'standby';

export interface PointerLockUiState {
  active: boolean;
  buttonLabel: string;
  ariaLabel: string;
  captionHint: string;
}

export function isPointerLockedToElement(
  pointerLockElement: unknown,
  host: PointerLockHost | null
): boolean {
  if (!pointerLockElement || !host) return false;
  if (pointerLockElement === host) return true;
  if (typeof host.contains === 'function') {
    try {
      return (host.contains as (node: unknown) => boolean)(pointerLockElement);
    } catch {
      return false;
    }
  }
  return false;
}

export async function requestHostPointerLock(
  host: PointerLockHost | null,
  emuLockFn?: (() => unknown) | null
): Promise<{ ok: boolean; reason?: string }> {
  if (typeof emuLockFn === 'function') {
    try {
      const maybe = emuLockFn();
      if (maybe && typeof (maybe as Promise<unknown>).then === 'function') {
        await (maybe as Promise<unknown>);
      }
      return { ok: true };
    } catch {
      // fall through to canvas/host fallback
    }
  }

  const canvas = host?.querySelector?.('canvas');
  const target = canvas && typeof canvas.requestPointerLock === 'function' ? canvas : host;
  if (!target || typeof target.requestPointerLock !== 'function') {
    return { ok: false, reason: 'Pointer Lock indisponível neste navegador.' };
  }

  try {
    const res = target.requestPointerLock();
    if (res && typeof (res as Promise<unknown>).then === 'function') {
      await (res as Promise<unknown>);
    }
    return { ok: true };
  } catch {
    return { ok: false, reason: 'O navegador ou quadro bloqueou a trava de ponteiro.' };
  }
}

export function getPointerLockUiState(
  isLocked: boolean,
  phase: EmulatorPhase
): PointerLockUiState {
  if (phase !== 'running') {
    return {
      active: false,
      buttonLabel: 'Travar Mouse',
      ariaLabel: 'Travar mouse no emulador',
      captionHint: 'Clique na tela para usar teclado · [L] trava/solta nos jogos · Esc libera',
    };
  }
  if (isLocked) {
    return {
      active: true,
      buttonLabel: 'Mouse Travado',
      ariaLabel: 'Liberar trava do mouse no emulador',
      captionHint: 'Mouse travado para jogos 3D · Esc ou [L] libera o ponteiro',
    };
  }
  return {
    active: false,
    buttonLabel: 'Travar Mouse',
    ariaLabel: 'Travar mouse no emulador',
    captionHint: 'Clique em Travar Mouse ou no jogo para mirar · [L] alterna trava · Esc libera',
  };
}
