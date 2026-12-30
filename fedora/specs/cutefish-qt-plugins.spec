# lapis-git: https://github.com/cutefishos/qt-plugins.git cd204c6691456d5badbf57ffe03d4f03e7f368cd qt-plugins-cd204c6691456d5badbf57ffe03d4f03e7f368cd
%global commit cd204c6691456d5badbf57ffe03d4f03e7f368cd
%global debug_package %{nil}
%global __os_install_post %{nil}
%global _build_id_links none

Name:           cutefish-qt-plugins
Version:        1.0
Release:        2.git.cd204c6%{?dist}
Summary:        Qt6 platform theme plugin for CutefishOS
License:        GPL-3.0-or-later
URL:            https://github.com/cutefishos/qt-plugins
ExclusiveArch:  aarch64
Source0:        qt-plugins-%{commit}.tar.gz

%description
Qt6 platform theme plugin for CutefishOS (commit cd204c6).

%prep
%autosetup -n qt-plugins-%{commit}
for fscript in scripts/fetch-*.sh; do
    if [ -f "$fscript" ]; then bash "$fscript"; fi
done
patch --batch --forward -p1 < %{lapis_sourcedir}/0001-security-and-stability-fixes.patch

%build
cmake -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=%{_prefix} \
  -DCMAKE_INSTALL_LIBDIR=%{_libdir} \
  -DBUILD_TESTING=OFF \
  
cmake --build build -j"$(nproc)"

%install
DESTDIR=%{buildroot} cmake --install build

find %{buildroot} -mindepth 1 \( -type f -o -type l \) | sed 's|^%{buildroot}||' | sort > %{_builddir}/cutefish-qt-plugins.files



%files -f %{_builddir}/cutefish-qt-plugins.files
