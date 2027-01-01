FROM debian:bookworm

RUN apt-get update && apt-get install -y --no-install-recommends \
    live-build debootstrap xorriso squashfs-tools grub-pc-bin grub-efi-amd64-bin mtools ca-certificates \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /aether-linux
COPY build-aether-linux.sh aether-exe-launch.sh README.md ./
RUN chmod +x build-aether-linux.sh aether-exe-launch.sh

# Execute com: docker run --privileged -v $(pwd)/out:/out aether-linux-builder
CMD ["bash", "-c", "OUT_ISO=/out/aether-linux-wine-amd64.iso bash /aether-linux/build-aether-linux.sh"]
