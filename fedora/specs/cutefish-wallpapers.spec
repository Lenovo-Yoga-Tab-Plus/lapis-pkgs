# lapis-git: https://github.com/cutefishos/wallpapers.git d0e37fb7e9a6498b0d5f31c51a7df3facbae15c9 wallpapers-d0e37fb7e9a6498b0d5f31c51a7df3facbae15c9
%global commit d0e37fb7e9a6498b0d5f31c51a7df3facbae15c9
%global debug_package %{nil}
%global __os_install_post %{nil}
%global _build_id_links none

Name:           cutefish-wallpapers
Version:        1.0
Release:        1.git.d0e37fb%{?dist}
Summary:        CutefishOS wallpapers
License:        GPL-3.0-or-later
URL:            https://github.com/cutefishos/wallpapers
BuildArch:      noarch
Source0:        wallpapers-%{commit}.tar.gz

%description
CutefishOS wallpapers (commit d0e37fb).

%prep
%autosetup -n wallpapers-%{commit}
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

find %{buildroot} -mindepth 1 \( -type f -o -type l \) | sed 's|^%{buildroot}||' | sort > %{_builddir}/cutefish-wallpapers.files



%files -f %{_builddir}/cutefish-wallpapers.files
