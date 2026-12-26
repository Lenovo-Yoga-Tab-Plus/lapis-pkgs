# lapis-git: https://github.com/cutefishos/video-player.git 6d8b46a1bec13b392584b0db9b8c60d63993ed67 video-player-6d8b46a1bec13b392584b0db9b8c60d63993ed67
%global commit 6d8b46a1bec13b392584b0db9b8c60d63993ed67
%global debug_package %{nil}
%global __os_install_post %{nil}
%global _build_id_links none

Name:           cutefish-video-player
Version:        1.0
Release:        1.git.6d8b46a%{?dist}
Summary:        CutefishOS video player
License:        GPL-3.0-or-later
URL:            https://github.com/cutefishos/video-player
ExclusiveArch:  aarch64
Source0:        video-player-%{commit}.tar.gz

%description
CutefishOS video player (commit 6d8b46a).

%prep
%autosetup -n video-player-%{commit}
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

find %{buildroot} -mindepth 1 \( -type f -o -type l \) | sed 's|^%{buildroot}||' | sort > %{_builddir}/cutefish-video-player.files



%files -f %{_builddir}/cutefish-video-player.files
