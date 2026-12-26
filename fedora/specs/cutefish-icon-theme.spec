# lapis-git: https://github.com/cutefishos/icons.git e8cd78d458b1405aa50afa1074c360eed7d7faf5 icons-e8cd78d458b1405aa50afa1074c360eed7d7faf5
%global commit e8cd78d458b1405aa50afa1074c360eed7d7faf5
%global debug_package %{nil}
%global __os_install_post %{nil}
%global _build_id_links none

Name:           cutefish-icon-theme
Version:        1.0
Release:        1.git.e8cd78d%{?dist}
Summary:        CutefishOS icon theme
License:        GPL-3.0-or-later
URL:            https://github.com/cutefishos/icons
BuildArch:      noarch
Source0:        icons-%{commit}.tar.gz

%description
CutefishOS icon theme (commit e8cd78d).

%prep
%autosetup -n icons-%{commit}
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

find %{buildroot} -mindepth 1 \( -type f -o -type l \) | sed 's|^%{buildroot}||' | sort > %{_builddir}/cutefish-icon-theme.files



%files -f %{_builddir}/cutefish-icon-theme.files
