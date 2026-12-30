# lapis-git: https://github.com/cutefishos/filemanager.git 1cb9d9d44581e341a1d340f6c4d8c864bb06cd0f filemanager-1cb9d9d44581e341a1d340f6c4d8c864bb06cd0f
%global commit 1cb9d9d44581e341a1d340f6c4d8c864bb06cd0f
%global debug_package %{nil}
%global __os_install_post %{nil}
%global _build_id_links none

Name:           cutefish-filemanager
Version:        1.0
Release:        2.git.1cb9d9d%{?dist}
Summary:        CutefishOS file manager
License:        GPL-3.0-or-later
URL:            https://github.com/cutefishos/filemanager
ExclusiveArch:  aarch64
Source0:        filemanager-%{commit}.tar.gz

%description
CutefishOS file manager (commit 1cb9d9d).

%prep
%autosetup -n filemanager-%{commit}
for fscript in scripts/fetch-*.sh; do
    if [ -f "$fscript" ]; then bash "$fscript"; fi
done
patch --batch --forward -p1 < %{lapis_sourcedir}/lapis-filemanager.patch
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

find %{buildroot} -mindepth 1 \( -type f -o -type l \) | sed 's|^%{buildroot}||' | sort > %{_builddir}/cutefish-filemanager.files



%files -f %{_builddir}/cutefish-filemanager.files
