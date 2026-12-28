FROM registry.fedoraproject.org/fedora:45

# Native aarch64 image. The kernel, qrtr, hexagonrpc, fingerprint, and
# lapis-utils packages are built for the tablet, not cross-compiled.
RUN dnf -y install \
      rpm-build checkpolicy policycoreutils-devel redhat-rpm-config createrepo_c \
      curl ca-certificates tar xz gzip rsync git \
      gcc gcc-c++ make bc bison flex cpio kmod dwarves perl \
      python3 python3-jinja2 python3-ply python3-pyyaml \
      openssl openssl-devel elfutils-libelf-devel zstd \
      hostname diffutils findutils gawk patch \
      meson ninja-build cmake pkgconf systemd-devel systemd-rpm-macros \
      clang llvm bpftool libbpf-devel zlib-devel fmt-devel spdlog-devel json-devel \
      dbus-devel avahi-devel glib2-devel polkit-devel libqmi-devel libgbinder-devel libglibutil-devel protobuf-c \
      libgusb-devel libgudev-devel pixman-devel nss-devel \
      libyaml-devel gnutls-devel libevent-devel \
      gstreamer1-devel gstreamer1-plugins-base-devel \
      binutils patchelf \
      gn gettext acl \
      wayland-devel wayland-protocols-devel \
      mesa-libEGL-devel mesa-libGLES-devel mesa-libgbm-devel libdrm-devel \
      libseat-devel libinput-devel pam-devel libxkbcommon-devel \
      libXcursor-devel libxcb-devel xcb-util-devel \
      fontconfig-devel freetype-devel harfbuzz-devel libicu-devel expat-devel \
      libpng-devel libjpeg-turbo-devel zlib-ng-compat-devel libwebp-devel \
      libtiff-devel libheif-devel libjxl-devel librsvg2-devel \
      abseil-cpp-devel highway-devel lcms2-devel openjpeg2-devel \
      pipewire-devel libva-devel \
      libarchive-devel bzip2-devel libcurl-devel fuse3-devel xz-devel \
      libmtp-devel libsmbclient-devel libssh-devel libzip-devel \
      libical-devel pcre2-devel libxcrypt-devel \
      qt6-qtbase-devel qt6-qtbase-private-devel qt6-qtdeclarative-devel qt6-qtdeclarative-private-devel \
      libavcodec-free-devel libavformat-free-devel libavutil-free-devel libswscale-free-devel \
      mpv-devel \
    && dnf clean all

COPY scripts/package-hash.py /usr/local/bin/package-hash.py
COPY scripts/build-fedora-packages.sh /usr/local/bin/build-fedora-packages.sh
COPY scripts/compose-fedora-repo.sh /usr/local/bin/compose-fedora-repo.sh
RUN chmod +x /usr/local/bin/build-fedora-packages.sh /usr/local/bin/compose-fedora-repo.sh

WORKDIR /work
