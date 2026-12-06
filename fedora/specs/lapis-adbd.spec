Name:           lapis-adbd
Version:        34.0.5
Release:        3%{?dist}
Summary:        ADB gadget on the Lenovo Yoga Tab Plus USB NCM interface
License:        Apache-2.0 AND BSD-3-Clause
URL:            https://github.com/Lenovo-Yoga-Tab-Plus/lapis-pkgs
ExclusiveArch:  aarch64

Requires:       bash
# Debian android libraries are loaded from /usr/lib/lapis-adbd.
AutoReqProv:    no

%global debug_package %{nil}
%global __brp_check_rpaths %{nil}
%global __brp_strip %{nil}
%global _build_id_links none

%description
ADB gadget daemon for the Lenovo Yoga Tab Plus USB NCM interface.
The adbd binary and its private libraries come from Debian's
android-platform-tools packages.

%prep
set -e -o pipefail
mkdir -p %{_builddir}/lapis-adbd
cd %{_builddir}/lapis-adbd
cp -a %{lapis_sourcedir}/lapis-adbd-gadget .
cp -a %{lapis_sourcedir}/lapis-adbd-run .
cp -a %{lapis_sourcedir}/lapis-adbd.service .
cp -a %{lapis_sourcedir}/lapis-usb-gadget .
cp -a %{lapis_sourcedir}/lapis-usb-gadget.service .
curl -fsSL -O https://deb.debian.org/debian/pool/main/a/android-platform-tools/adbd_%{version}-13_arm64.deb
curl -fsSL -O https://deb.debian.org/debian/pool/main/a/android-platform-tools/android-libbase_%{version}-13_arm64.deb
curl -fsSL -O https://deb.debian.org/debian/pool/main/a/android-platform-tools/android-libcutils_%{version}-13_arm64.deb
curl -fsSL -O https://deb.debian.org/debian/pool/main/a/android-platform-tools/android-liblog_%{version}-13_arm64.deb
curl -fsSL -O https://deb.debian.org/debian/pool/main/a/android-platform-external-boringssl/android-libboringssl_14.0.0+r45-3+b2_arm64.deb
curl -fsSL -O https://deb.debian.org/debian/pool/main/p/protobuf/libprotobuf32t64_3.21.12-11+deb13u1_arm64.deb
sha256sum -c --strict <<'EOF'
502357a4ba2beea0412dee705219dca855c705cbde4307a0d03efdeb2a2fbbca  adbd_%{version}-13_arm64.deb
eda3383b0948e9d83c05de2580b9e7abc91043f5a5eda720ac78613de91eff69  android-libbase_%{version}-13_arm64.deb
bc080151a31ae569634e64101fe8769c4e142a12dbdcc28f41e7c437fb2b6c36  android-libcutils_%{version}-13_arm64.deb
891458f051560a51d2e3b0458b8437529d05b4f216ed4350b821dbbfcb86e4b1  android-liblog_%{version}-13_arm64.deb
d91e99628c49781f53277a5ba06ae3e6f7b1d5b1bb46661762bb7fd3ee7edf64  android-libboringssl_14.0.0+r45-3+b2_arm64.deb
51bf38fcca667be0deef732a903563ee6ffa9bfc04433310c2c49e4c92d06b09  libprotobuf32t64_3.21.12-11+deb13u1_arm64.deb
EOF
rm -rf extract
mkdir extract
set -o pipefail
for deb in *.deb; do
    ar p "$deb" data.tar.xz | tar -xJf - -C extract
done

%build

%install
cd %{_builddir}/lapis-adbd
install -Dm755 lapis-adbd-gadget %{buildroot}/usr/bin/lapis-adbd-gadget
install -Dm755 lapis-adbd-run %{buildroot}/usr/bin/lapis-adbd-run
install -Dm644 lapis-adbd.service %{buildroot}/usr/lib/systemd/system/lapis-adbd.service
install -Dm755 lapis-usb-gadget %{buildroot}/usr/bin/lapis-usb-gadget
install -Dm644 lapis-usb-gadget.service %{buildroot}/usr/lib/systemd/system/lapis-usb-gadget.service
install -Dm755 extract/usr/lib/android-sdk/platform-tools/adbd %{buildroot}/usr/bin/adbd
install -d %{buildroot}/usr/lib/lapis-adbd
for lib in \
    extract/usr/lib/aarch64-linux-gnu/android/libbase.so.0 \
    extract/usr/lib/aarch64-linux-gnu/android/libcutils.so.0 \
    extract/usr/lib/aarch64-linux-gnu/android/liblog.so.0 \
    extract/usr/lib/aarch64-linux-gnu/android/libcrypto.so.0 \
    extract/usr/lib/aarch64-linux-gnu/android/libssl.so.0 \
    extract/usr/lib/aarch64-linux-gnu/libprotobuf.so.32.0.12
do
    install -m0644 "$lib" %{buildroot}/usr/lib/lapis-adbd/
done
ln -s libprotobuf.so.32.0.12 %{buildroot}/usr/lib/lapis-adbd/libprotobuf.so.32

%files
/usr/bin/lapis-adbd-gadget
/usr/bin/lapis-adbd-run
/usr/bin/lapis-usb-gadget
/usr/bin/adbd
/usr/lib/systemd/system/lapis-adbd.service
/usr/lib/systemd/system/lapis-usb-gadget.service
/usr/lib/lapis-adbd
