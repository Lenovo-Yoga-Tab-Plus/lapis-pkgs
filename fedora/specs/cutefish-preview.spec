# lapis-git: https://github.com/cutefishos/preview.git 80fbd6871b882c386d174c3f24b6f2b5a5e70b5b preview-80fbd6871b882c386d174c3f24b6f2b5a5e70b5b
%global commit 80fbd6871b882c386d174c3f24b6f2b5a5e70b5b
%global debug_package %{nil}
%global __os_install_post %{nil}
%global _build_id_links none

Name:           cutefish-preview
Version:        1.0
Release:        2.git.80fbd68%{?dist}
Summary:        CutefishOS file previewer
License:        GPL-3.0-or-later
URL:            https://github.com/cutefishos/preview
ExclusiveArch:  aarch64
Source0:        preview-%{commit}.tar.gz

%description
CutefishOS file previewer (commit 80fbd68).

%prep
%autosetup -n preview-%{commit}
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

find %{buildroot} -mindepth 1 \( -type f -o -type l \) | sed 's|^%{buildroot}||' | sort > %{_builddir}/cutefish-preview.files



%files -f %{_builddir}/cutefish-preview.files
