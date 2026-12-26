# lapis-git: https://github.com/cutefishos/disk-utility.git 130a2a8ef0c216615308adfc87f0f5a53c25986a disk-utility-130a2a8ef0c216615308adfc87f0f5a53c25986a
%global commit 130a2a8ef0c216615308adfc87f0f5a53c25986a
%global debug_package %{nil}
%global __os_install_post %{nil}
%global _build_id_links none

Name:           cutefish-disk-utility
Version:        1.0
Release:        1.git.130a2a8%{?dist}
Summary:        CutefishOS disk utility
License:        GPL-3.0-or-later
URL:            https://github.com/cutefishos/disk-utility
ExclusiveArch:  aarch64
Source0:        disk-utility-%{commit}.tar.gz

%description
CutefishOS disk utility (commit 130a2a8).

%prep
%autosetup -n disk-utility-%{commit}
for fscript in scripts/fetch-*.sh; do
    if [ -f "$fscript" ]; then bash "$fscript"; fi
done


%build
cmake -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=%{_prefix} \
  -DCMAKE_INSTALL_LIBDIR=%{_libdir} \
  -DBUILD_TESTING=OFF \
  
cmake --build build -j"$(nproc)"

%install
DESTDIR=%{buildroot} cmake --install build

find %{buildroot} -mindepth 1 \( -type f -o -type l \) | sed 's|^%{buildroot}||' | sort > %{_builddir}/cutefish-disk-utility.files



%files -f %{_builddir}/cutefish-disk-utility.files
