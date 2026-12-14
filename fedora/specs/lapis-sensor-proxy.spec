Name:           lapis-sensor-proxy
Version:        3.9
Release:        6%{?dist}
Summary:        Sensor-core iio-sensor-proxy for the Lenovo Yoga Tab Plus
License:        GPL-3.0-or-later
URL:            https://gitlab.freedesktop.org/hadess/iio-sensor-proxy
ExclusiveArch:  aarch64
Source0:        https://gitlab.freedesktop.org/hadess/iio-sensor-proxy/-/archive/%{version}/iio-sensor-proxy-%{version}.tar.gz

BuildRequires:  meson
BuildRequires:  ninja-build
BuildRequires:  gcc
BuildRequires:  pkgconfig(glib-2.0)
BuildRequires:  pkgconfig(gudev-1.0)
BuildRequires:  pkgconfig(polkit-gobject-1)
BuildRequires:  pkgconfig(qmi-glib)
BuildRequires:  pkgconfig(libgbinder)
BuildRequires:  protobuf-c
BuildRequires:  patchelf
Requires:       iio-sensor-proxy
Requires:       glib2
Requires:       libgbinder
Requires:       libgudev
Requires:       polkit
Requires:       libqmi
Requires:       libqrtr-glib
Requires:       protobuf-c

%description
Fedora's iio-sensor-proxy is built without the Qualcomm sensor core,
so the tablet reports no accelerometer and automatic rotation stays
off. This package installs libssc and a proxy that opens the sensor
core, including a sensor claimed while the proxy is still starting.

%prep
%autosetup -n iio-sensor-proxy-%{version} -p1
patch -p1 < %{lapis_sourcedir}/claim-before-open.patch
# 3.9 still calls meson.source_root(), which current Meson removed.
# Meson only reaches that line when xmllint is installed.
sed -i 's/meson\.source_root()/meson.project_source_root()/' data/meson.build

%build
cat > libssc.pc <<EOF
prefix=/usr
libdir=%{lapis_sourcedir}/libssc
includedir=%{lapis_sourcedir}/libssc/include

Name: libssc
Description: Qualcomm Sensor Core sensors
Version: 0.4.4
Requires: glib-2.0, gobject-2.0, gio-2.0, qmi-glib
Libs: -L\${libdir} -lssc
Cflags: -I\${includedir}/libssc
EOF
export PKG_CONFIG_PATH="$PWD${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
meson setup build --prefix=/usr --libexecdir=lib --buildtype=plain \
    -Dssc-support=enabled \
    -Dsystemdsystemunitdir=/usr/lib/systemd/system \
    -Dudevrulesdir=/usr/lib/udev/rules.d
meson compile -C build
gcc %{build_cflags} %{build_ldflags} -o build/lapis-gyro %{lapis_sourcedir}/lapis-gyro.c $(pkg-config --cflags --libs libssc)
gcc %{build_cflags} %{build_ldflags} -Wall -Wextra -o build/waydroid-sensord %{lapis_sourcedir}/waydroid-sensord.c $(pkg-config --cflags --libs glib-2.0 libgbinder) -lm

%install
install -Dm755 build/lapis-gyro %{buildroot}/usr/bin/lapis-gyro
install -Dm755 build/waydroid-sensord %{buildroot}/usr/bin/waydroid-sensord
install -Dm644 %{lapis_sourcedir}/lapis_waydroid_sensors.te \
    %{buildroot}/usr/share/selinux/packages/%{name}/lapis_waydroid_sensors.te
install -Dm755 build/src/iio-sensor-proxy \
    %{buildroot}/usr/lib/lapis/iio-sensor-proxy
# Meson records the build-tree -L as RUNPATH. libssc.so.2 is in /usr/lib64.
patchelf --remove-rpath %{buildroot}/usr/lib/lapis/iio-sensor-proxy
install -Dm755 %{lapis_sourcedir}/libssc/libssc.so.2 \
    %{buildroot}/usr/lib64/libssc.so.2
ln -s libssc.so.2 %{buildroot}/usr/lib64/libssc.so
install -Dm644 %{lapis_sourcedir}/lapis-sensor-proxy.conf \
    %{buildroot}/usr/lib/systemd/system/iio-sensor-proxy.service.d/lapis-sensor-proxy.conf

%post
if command -v semanage >/dev/null 2>&1; then
    semanage fcontext -a -t bin_t '/usr/lib/lapis/iio-sensor-proxy' >/dev/null 2>&1 || \
        semanage fcontext -m -t bin_t '/usr/lib/lapis/iio-sensor-proxy' >/dev/null 2>&1 || :
fi
if command -v restorecon >/dev/null 2>&1; then
    restorecon -F /usr/lib/lapis/iio-sensor-proxy /usr/bin/waydroid-sensord >/dev/null 2>&1 || :
fi
if command -v checkmodule >/dev/null 2>&1 && command -v semodule_package >/dev/null 2>&1 && command -v semodule >/dev/null 2>&1; then
    _sel_tmp=$(mktemp -d)
    if checkmodule -M -m -o "$_sel_tmp/lapis_waydroid_sensors.mod" /usr/share/selinux/packages/%{name}/lapis_waydroid_sensors.te >/dev/null 2>&1 && \
       semodule_package -o "$_sel_tmp/lapis_waydroid_sensors.pp" -m "$_sel_tmp/lapis_waydroid_sensors.mod" >/dev/null 2>&1; then
        semodule -i "$_sel_tmp/lapis_waydroid_sensors.pp" >/dev/null 2>&1 || :
    fi
    rm -rf "$_sel_tmp"
fi

%files
/usr/bin/lapis-gyro
/usr/bin/waydroid-sensord
/usr/share/selinux/packages/%{name}/lapis_waydroid_sensors.te
/usr/lib/lapis/iio-sensor-proxy
/usr/lib64/libssc.so.2
/usr/lib64/libssc.so
/usr/lib/systemd/system/iio-sensor-proxy.service.d/lapis-sensor-proxy.conf

%changelog
* Wed Dec 02 2026 Lapis <lapis@users.noreply.github.com> - 3.9-2
- Drop the build-tree runpath so rpmbuild accepts the binary.
* Wed Dec 02 2026 Lapis <lapis@users.noreply.github.com> - 3.9-1
- Ship the sensor-core proxy so rotation works on a fresh Fedora install.
