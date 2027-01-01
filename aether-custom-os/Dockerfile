FROM debian:bookworm

ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
    curl ca-certificates squashfs-tools grub-pc-bin grub-efi-amd64-bin \
    xorriso mtools dosfstools cpio gzip xz-utils zstd busybox-static \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /aether-custom-os
COPY . ./
RUN chmod +x build-aether-custom.sh aether-session.sh aether-wifi-cli.sh aether-exe-launch.sh

CMD ["bash", "-c", "OUT_ISO=/out/aether-custom-v4-amd64.iso bash /aether-custom-os/build-aether-custom.sh"]
