# lapis-git: https://github.com/cutefishos/calculator.git 64108a808b11a234a04659680d50d75433e0e6fc calculator-64108a808b11a234a04659680d50d75433e0e6fc
%global commit 64108a808b11a234a04659680d50d75433e0e6fc
%global debug_package %{nil}
%global __os_install_post %{nil}
%global _build_id_links none

Name:           cutefish-calculator
Version:        1.0
Release:        1.git.64108a8%{?dist}
Summary:        CutefishOS calculator
License:        GPL-3.0-or-later
URL:            https://github.com/cutefishos/calculator
ExclusiveArch:  aarch64
Source0:        calculator-%{commit}.tar.gz

%description
CutefishOS calculator (commit 64108a8).

%prep
%autosetup -n calculator-%{commit}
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

find %{buildroot} -mindepth 1 \( -type f -o -type l \) | sed 's|^%{buildroot}||' | sort > %{_builddir}/cutefish-calculator.files



%files -f %{_builddir}/cutefish-calculator.files
