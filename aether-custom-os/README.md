# Aether OS Custom v4.0 — Nosso Sistema Próprio (Kernel Linux + Aero 7 + Wine)

Aqui **NÃO tem Debian, Ubuntu, XFCE, GNOME, KDE, LightDM nem systemd**.

É o **nosso próprio sistema**, do mesmo jeito que o **Android** usa apenas o kernel Linux por baixo da própria interface:
- **PID 1 próprio (`/sbin/aether-init`)**: escrito em C por nós — monta `/proc`, `/sys`, `/dev`, carrega drivers de hardware (`ath5k`/`ath9k` do Compaq C700, Broadcom, Realtek, Intel, som HDA, webcam UVC, GPU) e inicia direto a nossa interface.
- **Interface Aero 7 própria (`aether-desktop-x11` e `aether-desktop-fb`)**: escrita em C por nós — papel de parede Aero 7, barra de tarefas, menu Iniciar **Aether**, relógio, ícones (**Navegador**, **Portador .EXE**, **Wi-Fi**, **DOOM**, **Webcam**, **Fotos**, **Terminal**).
- **Motor de drivers & compatibilidade**: apenas o **Kernel Linux LTS** + firmwares de hardware + **Wine** (para rodar `.exe`) + **Firefox** (para YouTube HD) + **Xorg**.
