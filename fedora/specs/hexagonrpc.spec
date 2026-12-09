%global commit 40e50412812adce9dddc2be9a4510ebce05eef89

Name:           hexagonrpc
Epoch:          1
Version:        0.4.0
Release:        6%{?dist}
Summary:        FastRPC file server for the TB520FU ADSP sensor process
License:        GPL-3.0-only
URL:            https://github.com/linux-msm/hexagonrpc
ExclusiveArch:  aarch64
Source0:        https://github.com/linux-msm/hexagonrpc/archive/%{commit}.tar.gz

Requires:       systemd

%global debug_package %{nil}
%global __os_install_post %{nil}

%description
FastRPC file server for the ADSP sensor process on the Lenovo Yoga Tab
Plus, plus the resume and iio-sensor-proxy drop-ins this port uses.

%prep
%autosetup -N -n hexagonrpc-%{commit}
patch -p1 < %{lapis_sourcedir}/0001-apps_std-reject-fseek-whence-past-the-table.patch

%build
meson setup build --prefix=%{_prefix} --libexecdir=lib
meson compile -C build

%install
DESTDIR=%{buildroot} meson install -C build
if [ ! -x %{buildroot}/usr/bin/hexagonrpcd ]; then
    found=$(find %{buildroot} -type f -name hexagonrpcd -perm -111 | head -n1)
    if [ -z "$found" ]; then
        echo "hexagonrpcd was not installed" >&2
        find %{buildroot} -type f -print >&2
        exit 1
    fi
    install -Dm755 "$found" %{buildroot}/usr/bin/hexagonrpcd
fi
install -Dm644 %{lapis_sourcedir}/hexagonrpcd-adsp-sensorspd.service \
    %{buildroot}/usr/lib/systemd/system/hexagonrpcd-adsp-sensorspd.service
install -Dm644 %{lapis_sourcedir}/hexagonrpcd-sleep.conf \
    %{buildroot}/usr/lib/systemd/system/hexagonrpcd-adsp-sensorspd.service.d/sleep.conf
install -Dm644 %{lapis_sourcedir}/lapis-ssc-resume.service \
    %{buildroot}/usr/lib/systemd/system/lapis-ssc-resume.service
mkdir -p %{buildroot}/usr/lib/systemd/system/sleep.target.wants
ln -s ../lapis-ssc-resume.service \
    %{buildroot}/usr/lib/systemd/system/sleep.target.wants/lapis-ssc-resume.service
install -Dm644 %{lapis_sourcedir}/iio-sensor-proxy-ssc.conf \
    %{buildroot}/usr/lib/systemd/system/iio-sensor-proxy.service.d/lapis-ssc.conf
install -Dm644 %{lapis_sourcedir}/90-lapis-ssc.rules \
    %{buildroot}/usr/lib/udev/rules.d/90-lapis-ssc.rules

find %{buildroot} \( -type f -o -type l \) | sed 's|^%{buildroot}||' | sort \
    > %{_builddir}/hexagonrpc.files

%files -f %{_builddir}/hexagonrpc.files
