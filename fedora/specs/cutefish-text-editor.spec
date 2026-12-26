# lapis-git: https://github.com/cutefishos/text-editor.git 8761b5b90c4117fc5eb5248e9ebe0ba5b34fa4eb text-editor-8761b5b90c4117fc5eb5248e9ebe0ba5b34fa4eb
%global commit 8761b5b90c4117fc5eb5248e9ebe0ba5b34fa4eb
%global debug_package %{nil}
%global __os_install_post %{nil}
%global _build_id_links none

Name:           cutefish-text-editor
Version:        1.0
Release:        1.git.8761b5b%{?dist}
Summary:        CutefishOS text editor
License:        GPL-3.0-or-later
URL:            https://github.com/cutefishos/text-editor
ExclusiveArch:  aarch64
Source0:        text-editor-%{commit}.tar.gz

%description
CutefishOS text editor (commit 8761b5b).

%prep
%autosetup -n text-editor-%{commit}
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

find %{buildroot} -mindepth 1 \( -type f -o -type l \) | sed 's|^%{buildroot}||' | sort > %{_builddir}/cutefish-text-editor.files



%files -f %{_builddir}/cutefish-text-editor.files
