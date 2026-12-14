Name:           lapis-fingerprint
Version:        0.2.0
Release:        10%{?dist}
Summary:        Goodix TEE fingerprint support for the Lenovo Yoga Tab Plus
License:        LGPL-2.1-or-later AND BSD-3-Clause AND BSD-3-Clause-Clear AND LicenseRef-Goodix-Firmware
URL:            https://github.com/Lenovo-Yoga-Tab-Plus/lapis-pkgs
ExclusiveArch:  aarch64

Requires:       libfprint
Requires:       fprintd
Requires:       glib2
Requires:       libgusb
Requires:       libgudev
Requires:       pixman
Requires:       openssl
Requires:       procps-ng
Requires:       gawk
Requires:       coreutils
Requires:       systemd
# Private TEE libraries live outside the default linker path.
AutoReqProv:    no

BuildRequires:  meson
BuildRequires:  ninja-build
BuildRequires:  gcc
BuildRequires:  pkgconf
BuildRequires:  glib2-devel
BuildRequires:  libgusb-devel
BuildRequires:  libgudev-devel
BuildRequires:  pixman-devel
BuildRequires:  openssl-devel
BuildRequires:  nss-devel

%global debug_package %{nil}
%global __brp_check_rpaths %{nil}
%global __brp_strip %{nil}
%global __os_install_post %{nil}
%global _build_id_links none

%description
Goodix TEE fingerprint driver and fprintd integration for the Lenovo
Yoga Tab Plus (TB520FU). fprintd loads the private libfprint from
/usr/lib/lapis-fingerprint. lapis-qtee.service runs the QTEE supplicant.

%prep
rm -rf %{_builddir}/lapis-fingerprint
mkdir -p %{_builddir}/lapis-fingerprint
cd %{_builddir}/lapis-fingerprint
cp -a %{lapis_sourcedir}/. .
tar -xzf libfprint-v1.94.100.tar.gz
tar -xzf runtime.tar.gz
cd libfprint-v1.94.100
patch -p1 < ../libfprint-1.94.100.patch
cp ../lapis.c libfprint/drivers/
# Fedora's Meson rejects a one-variable foreach over a dict. This loop
# only registers skipped tests when introspection is disabled.
sed -i 's/foreach driver_test: drivers_tests/foreach driver_test, _driver_args: drivers_tests/' \
    tests/meson.build

%build
cd %{_builddir}/lapis-fingerprint
meson setup build libfprint-v1.94.100 -Ddoc=false \
    -Dintrospection=false -Dinstalled-tests=false \
    -Dudev_rules_dir=/usr/lib/udev/rules.d \
    -Dudev_hwdb_dir=/usr/lib/udev/hwdb.d \
    --buildtype=debugoptimized
ninja -C build libfprint/libfprint-2.so.2.0.0
gcc -Wall -Wextra -Werror -O2 -Iruntime/include \
    gf_probe.c -o gf_probe -Lruntime/lib \
    -Wl,-rpath,/usr/lib/lapis-fingerprint/lib -Wl,-rpath-link,runtime/lib \
    -l:libminkadaptor.so.1 runtime/lib/libqcbor.a -lm

%install
cd %{_builddir}/lapis-fingerprint
base=%{buildroot}/usr/lib/lapis-fingerprint
licenses=%{buildroot}/usr/share/licenses/%{name}
install -d "$base"/{bin,lib,share} "$licenses"
cp -a runtime/bin/* "$base/bin/"
cp -a runtime/lib/*.so* "$base/lib/"
cp -a runtime/share/* "$base/share/"
install -m755 gf_probe "$base/bin/gf_probe"
ln -sf gf_probe "$base/bin/gf_probe_model"
install -m755 build/libfprint/libfprint-2.so.2.0.0 "$base/lib/libfprint-2.so.2"
sed -e 's@/opt/minkipc@/usr/lib/lapis-fingerprint@g' \
    -e 's@/lib/firmware/goodixfp64.mbn@"$root/share/goodixfp64.mbn"@' \
    lapis-fp-init.sh > "$base/bin/lapis-fp-init"
chmod 755 "$base/bin/lapis-fp-init"
install -m755 lapis-fp-enroll.sh "$base/bin/lapis-fp-enroll"
install -m755 lapis-fp-verify.sh "$base/bin/lapis-fp-verify"
install -m755 lapis-fp-list.sh "$base/bin/lapis-fp-list"
install -m755 lapis-fp-delete.sh "$base/bin/lapis-fp-delete"
install -m755 lapis-gk-state "$base/bin/lapis-gk-state"
install -Dm644 lapis-gk-state.service \
    %{buildroot}/usr/lib/systemd/system/lapis-gk-state.service
mkdir -p %{buildroot}/usr/lib/systemd/system/multi-user.target.wants
ln -s ../lapis-gk-state.service \
    %{buildroot}/usr/lib/systemd/system/multi-user.target.wants/lapis-gk-state.service
install -Dm644 lapis-qtee.service \
    %{buildroot}/usr/lib/systemd/system/lapis-qtee.service
mkdir -p %{buildroot}/usr/lib/systemd/system/multi-user.target.wants
ln -s ../lapis-qtee.service \
    %{buildroot}/usr/lib/systemd/system/multi-user.target.wants/lapis-qtee.service
install -Dm644 90-lapis-fingerprint.conf \
    %{buildroot}/usr/lib/systemd/system/fprintd.service.d/90-lapis-fingerprint.conf
install -Dm644 lapis-fingerprint.modprobe \
    %{buildroot}/usr/lib/modprobe.d/lapis-fingerprint.conf
install -Dm644 lapis-fingerprint.modules-load \
    %{buildroot}/usr/lib/modules-load.d/lapis-fingerprint.conf
install -Dm644 lapis-fingerprint.tmpfiles \
    %{buildroot}/usr/lib/tmpfiles.d/lapis-fingerprint.conf
install -Dm644 40-lapis-fprint.rules \
    %{buildroot}/usr/share/polkit-1/rules.d/40-lapis-fprint.rules
install -Dm644 lapis_fprintd.te \
    %{buildroot}/usr/share/selinux/packages/%{name}/lapis_fprintd.te
cp runtime/licenses/* "$licenses/"
install -m644 libfprint-v1.94.100/COPYING "$licenses/libfprint"
install -Dm644 README.md %{buildroot}/usr/share/doc/%{name}/driver.md

%post
if command -v semanage >/dev/null 2>&1; then
    semanage fcontext -a -t bin_t '/usr/lib/lapis-fingerprint/bin(/.*)?' >/dev/null 2>&1 || \
        semanage fcontext -m -t bin_t '/usr/lib/lapis-fingerprint/bin(/.*)?' >/dev/null 2>&1 || :
    semanage fcontext -a -t fprintd_var_lib_t '/var/lib/lapis-fingerprint(/.*)?' >/dev/null 2>&1 || \
        semanage fcontext -m -t fprintd_var_lib_t '/var/lib/lapis-fingerprint(/.*)?' >/dev/null 2>&1 || :
fi
if command -v restorecon >/dev/null 2>&1; then
    restorecon -RF /usr/lib/lapis-fingerprint/bin /var/lib/lapis-fingerprint >/dev/null 2>&1 || :
fi
if command -v checkmodule >/dev/null 2>&1 && command -v semodule_package >/dev/null 2>&1 && command -v semodule >/dev/null 2>&1; then
    _sel_tmp=$(mktemp -d)
    if checkmodule -M -m -o "$_sel_tmp/lapis_fprintd.mod" /usr/share/selinux/packages/%{name}/lapis_fprintd.te >/dev/null 2>&1 && \
       semodule_package -o "$_sel_tmp/lapis_fprintd.pp" -m "$_sel_tmp/lapis_fprintd.mod" >/dev/null 2>&1; then
        semodule -i "$_sel_tmp/lapis_fprintd.pp" >/dev/null 2>&1 || :
    fi
    rm -rf "$_sel_tmp"
fi
systemd-tmpfiles --create lapis-fingerprint.conf >/dev/null 2>&1 || :
systemctl daemon-reload >/dev/null 2>&1 || :
systemctl enable --now lapis-qtee.service >/dev/null 2>&1 || :
systemctl enable --now lapis-gk-state.service >/dev/null 2>&1 || :
if [ "$1" -ge 2 ]; then
    rm -f /etc/systemd/system/fprintd.service.d/60-lapis.conf
    systemctl try-restart lapis-qtee.service fprintd.service >/dev/null 2>&1 || :
fi

%preun
if [ "$1" -eq 0 ]; then
    systemctl stop fprintd.service lapis-qtee.service lapis-gk-state.service >/dev/null 2>&1 || :
    systemctl disable lapis-qtee.service lapis-gk-state.service >/dev/null 2>&1 || :
fi

%postun
systemctl daemon-reload >/dev/null 2>&1 || :

%files
/usr/lib/lapis-fingerprint
/usr/lib/systemd/system/lapis-qtee.service
/usr/lib/systemd/system/multi-user.target.wants/lapis-qtee.service
/usr/lib/systemd/system/lapis-gk-state.service
/usr/lib/systemd/system/multi-user.target.wants/lapis-gk-state.service
/usr/lib/systemd/system/fprintd.service.d/90-lapis-fingerprint.conf
/usr/lib/modprobe.d/lapis-fingerprint.conf
/usr/lib/modules-load.d/lapis-fingerprint.conf
/usr/lib/tmpfiles.d/lapis-fingerprint.conf
/usr/share/polkit-1/rules.d/40-lapis-fprint.rules
/usr/share/selinux/packages/%{name}/lapis_fprintd.te
/usr/share/licenses/%{name}
/usr/share/doc/%{name}
