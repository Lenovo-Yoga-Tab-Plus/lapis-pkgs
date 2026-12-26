%global debug_package %{nil}
%global __brp_strip %{nil}
%global __brp_strip_lto %{nil}
%global __brp_strip_comment_note %{nil}
%global __brp_strip_static_archive %{nil}
%global __os_install_post %{nil}
%global _build_id_links none
%global zigver 0.17.1

Name:           cutefish-ghostty-vt
Version:        1.0.1
Release:        1%{?dist}
Summary:        Static libghostty-vt for Cutefish Terminal
License:        MIT
URL:            https://github.com/ghostty-org/ghostty
ExclusiveArch:  aarch64
Source0:        https://release.files.ghostty.org/libghostty-vt/%{version}/libghostty-vt-%{version}.tar.gz
Source1:        https://release.files.ghostty.org/libghostty-vt/%{version}/libghostty-vt-%{version}-deps.tar.gz
Source2:        https://ziglang.org/download/%{zigver}/zig-aarch64-linux-%{zigver}.tar.xz

%description
Static libghostty-vt library and headers installed in private Cutefish paths.

%prep
%setup -q -n libghostty-vt-%{version}
mkdir -p zigdeps zig-tool
tar -xzf %{SOURCE1} -C zigdeps --strip-components=1 2>/dev/null || tar -xzf %{SOURCE1} -C zigdeps
tar -xJf %{SOURCE2} -C zig-tool --strip-components=1

%build
export PATH="$PWD/zig-tool:$PATH"
export ZIG_GLOBAL_CACHE_DIR="$PWD/.zig-global-cache"
mkdir -p "$ZIG_GLOBAL_CACHE_DIR"
SYS_DIR="$PWD/zigdeps"
if [ -d "$PWD/zigdeps/p" ]; then
  SYS_DIR="$PWD/zigdeps/p"
fi
DESTDIR="$PWD/stage" zig build --prefix %{_prefix} \
  --prefix-lib-dir "%{_lib}/cutefish-ghostty-vt" \
  --prefix-include-dir "include/cutefish-ghostty-vt" \
  --system "$SYS_DIR" \
  -Dcpu=baseline \
  -Doptimize=ReleaseFast

%install
export PATH="$PWD/zig-tool:$PATH"
export ZIG_GLOBAL_CACHE_DIR="$PWD/.zig-global-cache"
SYS_DIR="$PWD/zigdeps"
if [ -d "$PWD/zigdeps/p" ]; then
  SYS_DIR="$PWD/zigdeps/p"
fi
DESTDIR="%{buildroot}" zig build --prefix %{_prefix} \
  --prefix-lib-dir "%{_lib}/cutefish-ghostty-vt" \
  --prefix-include-dir "include/cutefish-ghostty-vt" \
  --system "$SYS_DIR" \
  -Dcpu=baseline \
  -Doptimize=ReleaseFast
rm -f %{buildroot}%{_libdir}/cutefish-ghostty-vt/libghostty-vt.so*
rm -rf %{buildroot}%{_libdir}/cutefish-ghostty-vt/cmake %{buildroot}%{_libdir}/cutefish-ghostty-vt/pkgconfig
rm -rf %{buildroot}%{_prefix}/share/pkgconfig %{buildroot}%{_libdir}/pkgconfig %{buildroot}%{_libdir}/cmake
mkdir -p %{buildroot}%{_libdir}/pkgconfig
cat > %{buildroot}%{_libdir}/pkgconfig/cutefish-ghostty-vt.pc <<'PCEOF'
libdir=%{_libdir}/cutefish-ghostty-vt
includedir=%{_includedir}/cutefish-ghostty-vt

Name: cutefish-ghostty-vt
Description: libghostty-vt, static, for building Cutefish
URL: https://github.com/ghostty-org/ghostty
Version: 1.0.1
Cflags: -I${includedir} -DGHOSTTY_STATIC
Libs: -L${libdir} -lghostty-vt -lm
PCEOF

%files
%{_libdir}/cutefish-ghostty-vt/libghostty-vt.a
%{_includedir}/cutefish-ghostty-vt
%{_libdir}/pkgconfig/cutefish-ghostty-vt.pc
