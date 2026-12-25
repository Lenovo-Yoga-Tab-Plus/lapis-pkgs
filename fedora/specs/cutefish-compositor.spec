# lapis-git: https://github.com/cutefishos/cutefish-compositor.git 1883b4aa81e84036cb26bf4577b60557da2b3b0d cutefish-compositor-1883b4aa81e84036cb26bf4577b60557da2b3b0d
%global commit 1883b4aa81e84036cb26bf4577b60557da2b3b0d
%global debug_package %{nil}
%global __os_install_post %{nil}
%global _build_id_links none

Name:           cutefish-compositor
Version:        1.0
Release:        1.git.1883b4a%{?dist}
Summary:        CutefishOS Wayland compositor with Lapis tablet integration
License:        GPL-3.0-or-later
URL:            https://github.com/cutefishos/cutefish-compositor
ExclusiveArch:  aarch64
Source0:        cutefish-compositor-%{commit}.tar.gz

%description
CutefishOS Wayland compositor with Lapis tablet integration (commit 1883b4a).

%prep
%autosetup -n cutefish-compositor-%{commit}
for fscript in scripts/fetch-*.sh; do
    [ -f "$fscript" ] && bash "$fscript"
done
patch --batch --forward -p1 < %{lapis_sourcedir}/lapis-tablet-compositor.patch
patch --batch --forward -p1 < %{lapis_sourcedir}/lapis-waydroid-close.patch

%build
cmake -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=%{_prefix} \
  -DCMAKE_INSTALL_LIBDIR=%{_libdir} \
  -DBUILD_TESTING=OFF \
  -DCUTEFISH_ENABLE_XWAYLAND=ON
cmake --build build -j"$(nproc)"

%install
DESTDIR=%{buildroot} cmake --install build
install -Dm755 %{lapis_sourcedir}/lapis-cutefish-daemons %{buildroot}/usr/bin/lapis-cutefish-daemons
install -Dm644 %{lapis_sourcedir}/lapis-cutefish-daemons.desktop %{buildroot}/etc/xdg/autostart/lapis-cutefish-daemons.desktop
install -Dm644 %{lapis_sourcedir}/cutefish-session.target %{buildroot}/usr/lib/systemd/user/cutefish-session.target
find %{buildroot} -mindepth 1 \( -type f -o -type l \) | sed 's|^%{buildroot}||' | sort > %{_builddir}/cutefish-compositor.files



%files -f %{_builddir}/cutefish-compositor.files
