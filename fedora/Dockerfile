FROM fedora:45

# Native aarch64 image. The kernel, qrtr, hexagonrpc, fingerprint, and
# lapis-utils packages are built for the tablet, not cross-compiled.
RUN dnf -y install \
      rpm-build redhat-rpm-config createrepo_c \
      curl ca-certificates tar xz gzip rsync git \
      gcc make bc bison flex cpio kmod dwarves perl \
      python3 openssl-devel elfutils-libelf-devel zstd \
      hostname diffutils findutils gawk patch \
      meson ninja-build pkgconf systemd-devel \
      glib2-devel polkit-devel libqmi-devel protobuf-c \
      libgusb-devel libgudev-devel pixman-devel nss-devel \
      binutils patchelf \
    && dnf clean all

COPY scripts/build-fedora-packages.sh /usr/local/bin/build-fedora-packages.sh
COPY scripts/compose-fedora-repo.sh /usr/local/bin/compose-fedora-repo.sh
RUN chmod +x /usr/local/bin/build-fedora-packages.sh /usr/local/bin/compose-fedora-repo.sh

WORKDIR /work
