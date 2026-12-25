# lapis-git: https://github.com/lzfse/lzfse.git e634ca58b4821d9f3d560cdc6df5dec02ffc93fd lzfse-e634ca58b4821d9f3d560cdc6df5dec02ffc93fd
%global commit e634ca58b4821d9f3d560cdc6df5dec02ffc93fd
%global debug_package %{nil}

Name:           lzfse
Version:        1.0
Release:        1.git.e634ca5%{?dist}
Summary:        LZFSE compression library and command line tool
License:        BSD-3-Clause
URL:            https://github.com/lzfse/lzfse
ExclusiveArch:  aarch64
Source0:        lzfse-%{commit}.tar.gz

%description
Reference C implementation of the LZFSE compressor/decompressor.

%package devel
Summary:        Development files for lzfse
Requires:       %{name}%{?_isa} = %{version}-%{release}

%description devel
Headers and library for building against lzfse.

%prep
%autosetup -n lzfse-%{commit}

%build
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=%{_prefix} -DCMAKE_INSTALL_LIBDIR=%{_libdir} \
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  -DBUILD_SHARED_LIBS=ON
cmake --build build -j"$(nproc)"

%install
DESTDIR=%{buildroot} cmake --install build

%files
%{_bindir}/lzfse
%{_libdir}/liblzfse.so*

%files devel
%{_includedir}/lzfse.h
