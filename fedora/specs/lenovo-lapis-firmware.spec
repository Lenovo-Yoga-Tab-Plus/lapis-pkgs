Name:           lenovo-lapis-firmware
Version:        1.0
Release:        6%{?dist}
Summary:        Firmware staging helper for the Lenovo Yoga Tab Plus
License:        GPL-2.0-only
URL:            https://github.com/Lenovo-Yoga-Tab-Plus/lapis-pkgs
BuildArch:      noarch

BuildRequires:  tar
BuildRequires:  zstd
Requires:       linux-firmware
Requires:       qcom-firmware
Requires:       atheros-firmware
Requires:       bash
Requires:       python3
# The DSP objects are Hexagon blobs. Scanning them adds host sonames.
AutoReqProv:    no

%global debug_package %{nil}
%global __os_install_post %{nil}

%description
Device firmware for the Lenovo Yoga Tab Plus (TB520FU), plus the helper
that stages a newer dump, and the FastRPC file root hexagonrpcd needs
for the SSC sensors. Bluetooth, SQE, and GMU files that Fedora's
qcom-firmware and atheros-firmware already install are left out.

%prep
# Files are read from lapis_sourcedir at install time.

%build

%install
install -Dm755 %{lapis_sourcedir}/stage-lapis-firmware.sh \
    %{buildroot}/usr/lib/lapis/stage-lapis-firmware.sh
install -Dm755 %{lapis_sourcedir}/pil_squash.py \
    %{buildroot}/usr/lib/lapis/pil_squash.py
install -d %{buildroot}/var/lib/lapis-ssc/root
# CI tar is linked against an older libzstd than the image. The
# standalone zstd binary accepts 1.6 frames; tar -xf .zst does not.
zstd -d -c %{lapis_sourcedir}/ssc-root.tar.zst |
    tar -C %{buildroot}/var/lib/lapis-ssc/root -xf -

firmware_root="${LAPIS_FIRMWARE_ROOT:-%{lapis_sourcedir}/firmware}"
if [ ! -d "$firmware_root/usr/lib/firmware" ] && [ ! -d "$firmware_root/qcom" ]; then
    echo "Device firmware tree not available; shipping the staging scripts only."
else

if [ -d "$firmware_root/usr/lib/firmware" ]; then
    src_fw="$firmware_root/usr/lib/firmware"
    src_share="$firmware_root/usr/share/qcom"
else
    src_fw="$firmware_root"
    src_share=""
fi

mkdir -p %{buildroot}/usr/lib/firmware
cp -a "$src_fw/." %{buildroot}/usr/lib/firmware/

for owned in \
    qca/hmtbtfw20.tlv \
    qca/hmtnv20.b10f \
    qca/hmtnv20.b112 \
    qca/hmtnv20.bin \
    qcom/gen70900_sqe.fw \
    qcom/gmu_gen70900.bin
do
    rm -f \
        %{buildroot}/usr/lib/firmware/"$owned" \
        %{buildroot}/usr/lib/firmware/"$owned".zst \
        %{buildroot}/usr/lib/firmware/"$owned".xz
done
find %{buildroot}/usr/lib/firmware -type d -empty -delete

if [ -n "$src_share" ] && [ -d "$src_share" ]; then
    mkdir -p %{buildroot}/usr/share/qcom
    cp -a "$src_share/." %{buildroot}/usr/share/qcom/
fi
fi

find %{buildroot} \( -type f -o -type l \) | sed 's|^%{buildroot}||' | sort \
    > %{_builddir}/firmware.files

%files -f %{_builddir}/firmware.files
