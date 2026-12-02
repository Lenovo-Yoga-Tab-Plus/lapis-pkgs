%global commit 8f9b2bc3b60f59ecc9e6193764fa885cdef7f0ce

Name:           qrtr
Epoch:          1
Version:        1.1
Release:        3%{?dist}
Summary:        Qualcomm IPC Router userspace tools
License:        BSD-3-Clause
URL:            https://github.com/linux-msm/qrtr
ExclusiveArch:  aarch64
Source0:        https://github.com/linux-msm/qrtr/archive/%{commit}.tar.gz

Requires:       systemd

%global debug_package %{nil}
%global __os_install_post %{nil}

%description
Qualcomm IPC Router name service used by the sensors on the Lenovo Yoga
Tab Plus. This is qrtr commit %{commit}, which still builds qrtr-ns.

%prep
%autosetup -n qrtr-%{commit}

%build
meson setup build --prefix=%{_prefix} --sysconfdir=%{_sysconfdir} \
    -Dqrtr-ns=enabled -Dsystemd-service=disabled
meson compile -C build

%install
meson install -C build --destdir=%{buildroot}
install -Dm644 %{lapis_sourcedir}/qrtr-ns.service \
    %{buildroot}/usr/lib/systemd/system/qrtr-ns.service
if [ ! -x %{buildroot}/usr/bin/qrtr-ns ]; then
    found=$(find %{buildroot} -type f -name qrtr-ns -perm -111 | head -n1)
    if [ -z "$found" ]; then
        echo "qrtr-ns was not installed" >&2
        find %{buildroot} -type f -print >&2
        exit 1
    fi
    install -Dm755 "$found" %{buildroot}/usr/bin/qrtr-ns
fi

find %{buildroot} \( -type f -o -type l \) | sed 's|^%{buildroot}||' | sort \
    > %{_builddir}/qrtr.files

%files -f %{_builddir}/qrtr.files
