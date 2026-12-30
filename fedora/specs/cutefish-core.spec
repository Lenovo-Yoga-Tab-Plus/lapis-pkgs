# lapis-git: https://github.com/cutefishos/cutefish-core.git ebdbff8e3583c49b9b4197b832562987b361333c cutefish-core-ebdbff8e3583c49b9b4197b832562987b361333c
%global commit ebdbff8e3583c49b9b4197b832562987b361333c
%global debug_package %{nil}
%global __os_install_post %{nil}
%global _build_id_links none

Name:           cutefish-core
Version:        1.0
Release:        2.git.ebdbff8%{?dist}
Summary:        CutefishOS core session and desktop services
License:        GPL-3.0-or-later
URL:            https://github.com/cutefishos/cutefish-core
ExclusiveArch:  aarch64
Source0:        cutefish-core-%{commit}.tar.gz

%description
CutefishOS core session and desktop services (commit ebdbff8).

%prep
%autosetup -n cutefish-core-%{commit}
for fscript in scripts/fetch-*.sh; do
    if [ -f "$fscript" ]; then bash "$fscript"; fi
done
patch --batch --forward -p1 < %{lapis_sourcedir}/0001-cutefish-wayland-session-clean-env.patch
patch --batch --forward -p1 < %{lapis_sourcedir}/0002-security-and-stability-fixes.patch

%build
cmake -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=%{_prefix} \
  -DCMAKE_INSTALL_LIBDIR=%{_libdir} \
  -DBUILD_TESTING=OFF \
  
cmake --build build -j"$(nproc)"

%install
DESTDIR=%{buildroot} cmake --install build

find %{buildroot} -mindepth 1 \( -type f -o -type l \) | sed 's|^%{buildroot}||' | sort > %{_builddir}/cutefish-core.files

%post
mkdir -p /Applications
chown root:wheel /Applications
chmod 2775 /Applications
setfacl -m g:wheel:rwx -m d:g:wheel:rwx /Applications 2>/dev/null || true
mkdir -p /Volumes
chown root:root /Volumes
chmod 1777 /Volumes
if command -v restorecon >/dev/null 2>&1; then
    restorecon -RF /Applications /Volumes /usr/share/wayland-sessions/cutefish-wayland.desktop 2>/dev/null || true
fi


%files -f %{_builddir}/cutefish-core.files
