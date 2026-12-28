FROM ghcr.io/menci/archlinuxarm:base-devel

# Pacman 7's Landlock download sandbox fails in Docker/CI (no landlock LSM).
RUN set -eux; \
    sed -i \
      -e 's/^CheckSpace/#CheckSpace/' \
      -e 's/^DownloadUser[[:space:]]*=/#DownloadUser =/' \
      -e '/^DisableSandbox$/d' \
      /etc/pacman.conf; \
    sed -i '/^\[options\]/a DisableSandbox' /etc/pacman.conf; \
    pacman -Syu --needed --noconfirm --disable-sandbox \
      git sudo gcc make pacman-contrib \
      arch-install-scripts e2fsprogs dosfstools zip unzip \
      bc bison flex cpio kmod python tar xz meson ninja cmake rsync wget curl \
      clang lld llvm \
      glib2 libgudev polkit libqmi libgbinder protobuf-c qrtr dracut android-tools \
      pahole gtk-doc umockdev alsa-lib dbus ell json-c libical readline \
      python-docutils python-pygments autoconf automake libtool \
      libyaml gnutls libevent libdrm gstreamer gst-plugins-base-libs \
      python-jinja python-ply python-yaml openssl \
      gn wayland wayland-protocols mesa libinput seatd pam libxkbcommon \
      libxcursor libxcb xcb-util fontconfig freetype2 harfbuzz icu expat \
      libpng libjpeg-turbo zlib libwebp libtiff libheif libjxl librsvg \
      abseil-cpp highway lcms2 openjpeg2 pipewire libva \
      libarchive bzip2 fuse3 libmtp smbclient libssh libzip pcre2 \
      qt6-base qt6-declarative qt6-tools ffmpeg mpv acl; \
    pacman -Scc --noconfirm --disable-sandbox

RUN useradd -m builder

COPY scripts/package-hash.py /usr/local/bin/package-hash.py
COPY scripts/build-local-packages.sh /usr/local/bin/build-local-packages.sh
RUN chmod +x /usr/local/bin/build-local-packages.sh

WORKDIR /work
