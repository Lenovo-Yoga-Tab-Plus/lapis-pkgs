Name:           lapis-sensor-proxy
Version:        3.9
Release:        10%{?dist}
Summary:        Sensor-core iio-sensor-proxy for the Lenovo Yoga Tab Plus
License:        GPL-3.0-or-later
URL:            https://gitlab.freedesktop.org/hadess/iio-sensor-proxy
ExclusiveArch:  aarch64
# Mirror of upstream 3.9 tarball on Fedora's lookaside cache; gitlab.freedesktop.org
# serves an anti-bot HTML page to GitHub Actions runners on archive URLs.
Source0:        https://src.fedoraproject.org/repo/pkgs/iio-sensor-proxy/iio-sensor-proxy-%{version}.tar.bz2/sha512/397f8a6cf6757d18e6a1d1744abf88617636566a302c189e13d3079ccbed470899d1963378eb50483c585b3aabbe67691cfe5580b030337781c7e3dbf3f69695/iio-sensor-proxy-%{version}.tar.bz2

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
BuildRequires:  checkpolicy
BuildRequires:  policycoreutils-devel
Requires:       (%{name}-selinux = %{version}-%{release} if selinux-policy-targeted)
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

%package selinux
Summary:        SELinux rules for the Lapis Waydroid sensor bridge
Requires:       selinux-policy-targeted
Requires(post): policycoreutils
Requires(postun): policycoreutils

%description selinux
Permit the Waydroid sensor bridge to communicate with the Qualcomm sensor core.
The rule becomes active when the Waydroid policy defines waydroid_t.

%prep
%autosetup -n iio-sensor-proxy-%{version} -p1
patch -p1 < %{lapis_sourcedir}/claim-before-open.patch
# 3.9 still calls meson.source_root(), which current Meson removed.
# Meson only reaches that line when xmllint is installed.
sed -i 's/meson\.source_root()/meson.project_source_root()/' data/meson.build

%build
checkmodule -M -m -o lapis_waydroid_sensors.mod %{lapis_sourcedir}/lapis_waydroid_sensors.te
semodule_package -o lapis_waydroid_sensors.pp -m lapis_waydroid_sensors.mod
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
install -Dm644 lapis_waydroid_sensors.pp \
    %{buildroot}/usr/share/selinux/packages/%{name}/lapis_waydroid_sensors.pp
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

%post selinux
# Replace the module installed at the default priority by older proxy builds.
semodule -i /usr/share/selinux/packages/%{name}/lapis_waydroid_sensors.pp

%postun selinux
if [ "$1" -eq 0 ]; then
    semodule -r lapis_waydroid_sensors
fi

%files selinux
/usr/share/selinux/packages/%{name}/lapis_waydroid_sensors.pp

%files
/usr/bin/lapis-gyro
/usr/bin/waydroid-sensord
/usr/lib/lapis/iio-sensor-proxy
/usr/lib64/libssc.so.2
/usr/lib64/libssc.so
/usr/lib/systemd/system/iio-sensor-proxy.service.d/lapis-sensor-proxy.conf

%changelog
* Wed Dec 02 2026 Lapis <lapis@users.noreply.github.com> - 3.9-2
- Drop the build-tree runpath so rpmbuild accepts the binary.
* Wed Dec 02 2026 Lapis <lapis@users.noreply.github.com> - 3.9-1
- Ship the sensor-core proxy so rotation works on a fresh Fedora install.
