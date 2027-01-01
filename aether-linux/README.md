# Aether OS — Edição Linux + Wine (Não é bare-metal)

Este pacote transforma o **Aether OS** em um sistema operacional completo baseado em **Debian 12 + Kernel Linux + Wine (32/64-bit)**, para rodar **qualquer programa e jogo `.exe` compatível com Wine**, **Wi-Fi real no Compaq Presario C700** (`ath5k`/`ath9k`, Broadcom, Realtek, Intel) e **Firefox completo com YouTube HD**.

## Por que mudar de bare-metal para Linux + Wine?
Um kernel bare-metal próprio de ~370 KB (como o `aether-x86` legado) não possui:
- Implementação completa das milhares de DLLs do Windows (Win32, DirectX, COM, .NET, CRT);
- Pilha `mac80211`/`cfg80211` + DMA completo para placas Wi-Fi PCIe (`AR5007EG`/`BCM4311`);
- Motor moderno de navegador (HTML5/JS/Widevine/WebGL).

Com **Aether Linux + Wine**, tudo isso funciona de verdade no seu PC ou notebook Compaq Presario C700.

## O que já vem configurado no build
- **Wi-Fi nativo**: `firmware-atheros`, `firmware-realtek`, `firmware-iwlwifi`, `firmware-brcm80211`, `NetworkManager` (ícone de Wi-Fi na barra).
- **Windows `.exe` / `.msi`**: `wine`, `wine32`, `wine64`, `winetricks`, suporte a Vulkan/Mesa e lançador `aether-exe-launch` (duplo clique em qualquer `.exe` abre no Wine).
- **Navegador real**: `firefox-esr` com YouTube HD e todos os sites modernos.
- **Jogos e mídia**: `crispy-doom`, `freedoom`, `vlc`, `guvcview` (webcam USB UVC), `ristretto` (fotos).
- **Boot universal**: ISO híbrida compatível com **BIOS Legacy (MBR)** e **UEFI 64-bit**.

## Como gerar a ISO bootável

### Opção 0 — Grátis na nuvem pelo GitHub (sem Linux nem Docker no seu PC)
1. Crie um repositório no GitHub e envie o conteúdo deste `.zip` (incluindo `.github/workflows/build-aether-linux-iso.yml`).
2. Abra a aba **Actions** → **Build Aether Linux + Wine ISO** → clique em **Run workflow**.
3. Quando terminar, baixe o arquivo **`aether-linux-wine-amd64-iso`** pronto na página da execução.

### Opção 1 — Ubuntu / Debian nativo (ou WSL2)
```bash
sudo bash build-aether-linux.sh
```
Ao final, será gerado o arquivo `aether-linux-wine-amd64.iso`.

### Opção 2 — Docker
```bash
docker build -t aether-linux-builder .
docker run --privileged -v "$(pwd)/out:/out" aether-linux-builder
```

### Como colocar no pendrive
1. Grave `aether-linux-wine-amd64.iso` usando **Rufus**, **BalenaEtcher** ou **Ventoy**.
2. Dê boot no Compaq Presario C700 (ou outro PC).
3. Login padrão: usuário `aether`, senha `aether`.
4. Conecte no Wi-Fi pelo ícone do NetworkManager na barra superior e dê duplo clique em qualquer `.exe`!

> **Nota sobre placas Broadcom (BCM4311)**: se o seu C700 tiver placa Broadcom em vez de Atheros, conecte o cabo RJ-45 ou celular USB uma vez e rode `sudo apt install firmware-b43-installer` (o firmware Broadcom não pode ser redistribuído direto na ISO).
