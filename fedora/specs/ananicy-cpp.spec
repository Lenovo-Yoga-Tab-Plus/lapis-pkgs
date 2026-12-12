Name:           ananicy-cpp
Version:        1.1.1
Release:        1%{?dist}
Summary:        ANother Auto NICe daemon (CachyOS-style process nice/ionice tuning)
License:        GPL-3.0-or-later
URL:            https://gitlab.com/ananicy-cpp/ananicy-cpp
Source0:        %{url}/-/archive/v%{version}/ananicy-cpp-v%{version}.tar.gz
ExclusiveArch:  aarch64

BuildRequires:  gcc-c++
BuildRequires:  cmake
BuildRequires:  ninja-build
BuildRequires:  systemd-devel
BuildRequires:  systemd-rpm-macros
BuildRequires:  zlib-devel
BuildRequires:  patch
BuildRequires:  bpftool
BuildRequires:  libbpf-devel
BuildRequires:  elfutils-libelf-devel
BuildRequires:  llvm
BuildRequires:  clang
BuildRequires:  fmt-devel
BuildRequires:  spdlog-devel
BuildRequires:  json-devel

Requires:       systemd
Requires:       fmt
Requires:       spdlog
Requires:       libbpf
Requires:       elfutils-libelf

%description
Ananicy Cpp: auto nice daemon applying per-process nice, ionice,
scheduler and OOM policies from rules (upstream ananicy-rules plus
99-lapis.rules for Waydroid/PUBG on the Lenovo Yoga Tab Plus).

%prep
%autosetup -n ananicy-cpp-v%{version}
patch -Np1 < %{lapis_sourcedir}/modern-toolchain.patch

%build
%cmake \
    -GNinja \
    -DUSE_EXTERNAL_JSON=ON \
    -DUSE_EXTERNAL_FMTLIB=ON \
    -DUSE_EXTERNAL_SPDLOG=ON \
    -DENABLE_SYSTEMD=ON \
    -DUSE_BPF_PROC_IMPL=ON \
    -DBPF_BUILD_LIBBPF=OFF \
    -DBUILD_SHARED_LIBS=OFF \
    -DVERSION=%{version}
%cmake_build

%install
%cmake_install
install -dm755 %{buildroot}/etc/ananicy.d
tar -xzf %{lapis_sourcedir}/ananicy-rules.tar.gz -C %{buildroot}/etc/ananicy.d --strip-components=1
install -Dm644 %{lapis_sourcedir}/99-lapis.rules %{buildroot}/etc/ananicy.d/99-lapis.rules

%files
%license LICENSE
%doc README.md
%{_bindir}/ananicy-cpp
%{_unitdir}/ananicy-cpp.service
/etc/ananicy.d

%changelog
* Sat Dec 12 2026 Ayman Ragab - 1.1.1-1
- Initial lapis package: upstream ananicy-cpp 1.1.1 with upstream
  rules plus 99-lapis.rules (Waydroid/PUBG on TB520FU).
