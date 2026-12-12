%global lapis_rel 10
%global karch arm64
%global kver 7.4-rc6

Name:           kernel-lapis
Version:        7.4.0
Release:        0.rc6.%{lapis_rel}%{?dist}
Summary:        Kernel for the Lenovo Yoga Tab Plus (TB520FU)
License:        GPL-2.0-only
URL:            https://github.com/torvalds/linux/archive/refs/tags/v7.4-rc6.tar.gz
Source0:        https://github.com/torvalds/linux/archive/refs/tags/v7.4-rc6.tar.gz
ExclusiveArch:  aarch64

# Do not Provides: kernel. DNF treats that provide as installonly and
# keeps the previous kernel-lapis installed. This image has one
# /boot/Image, so the old modules pin blocks the upgrade and offline
# updates reboot without changing the kernel.
Requires:       kernel-lapis-modules = %{version}-%{release}
Requires:       coreutils
Requires:       dracut
Requires:       kmod
Requires:       lenovo-lapis-firmware
AutoReqProv:    no

BuildRequires:  bc
BuildRequires:  bison
BuildRequires:  cpio
BuildRequires:  flex
BuildRequires:  gcc
BuildRequires:  make
BuildRequires:  kmod
BuildRequires:  dwarves
BuildRequires:  python3
BuildRequires:  patch
BuildRequires:  tar
BuildRequires:  xz
BuildRequires:  openssl-devel
BuildRequires:  elfutils-libelf-devel
BuildRequires:  zstd
BuildRequires:  perl
BuildRequires:  findutils
BuildRequires:  diffutils
BuildRequires:  hostname

%global debug_package %{nil}
%global __os_install_post %{nil}
%global _build_id_links none

%description
Linux kernel and boot image for the Lenovo Yoga Tab Plus (TB520FU).
/boot/Image and /boot/dtbs/qcom are what GRUB loads. Modules are in
kernel-lapis-modules. This package does not change the active slot.

%package modules
Summary:        Kernel modules for the Lenovo Yoga Tab Plus
Requires:       kmod
AutoReqProv:    no

%description modules
Kernel modules for the Lenovo Yoga Tab Plus kernel.

%package devel
Summary:        Headers for building modules against the TB520FU kernel
Requires:       kernel-lapis-modules = %{version}-%{release}
Requires:       dwarves
AutoReqProv:    no

%description devel
Header files and scripts for building out-of-tree modules for the
TB520FU kernel.

%prep
%setup -q -n linux-%{kver}
if [ ! -f %{lapis_sourcedir}/0001-lenovo-tb520fu-lapis.patch ]; then
    echo "Lapis patch not found next to the linux-lapis PKGBUILD" >&2
    exit 1
fi
patch -Np1 -i %{lapis_sourcedir}/0001-lenovo-tb520fu-lapis.patch
patch -Np1 -i %{lapis_sourcedir}/0002-bore-cachy.patch
cd %{_builddir}/linux-%{kver}
make ARCH=%{karch} lapis_defconfig
./scripts/config --file .config -d LOCALVERSION_AUTO
./scripts/config --file .config --set-str LOCALVERSION "-lapis"
./scripts/config --file .config -d QCOM_OCMEM
./scripts/config --file .config -e DRM_MSM
./scripts/config --file .config -m PCI_PWRCTRL_PWRSEQ
./scripts/config --file .config -m KEYBOARD_LENOVO_TB520FU_POGO
./scripts/config --file .config -m REGULATOR_WL2868C
./scripts/config --file .config -m CHARGER_LENOVO_TB520FU_PEN
./scripts/config --file .config -m QCOMTEE
./scripts/config --file .config -m TEE_QSEECOM
./scripts/config --file .config -m INPUT_GOODIX_FP_SPI
./scripts/config --file .config -e QCOM_MDT_LOADER
./scripts/config --file .config -e PSI
./scripts/config --file .config -e ANDROID_BINDER_IPC
./scripts/config --file .config -e ANDROID_BINDERFS
./scripts/config --file .config --set-str ANDROID_BINDER_DEVICES ""
./scripts/config --file .config --set-str INITRAMFS_SOURCE ""
make ARCH=%{karch} olddefconfig

%build
cd %{_builddir}/linux-%{kver}
unset LDFLAGS
make ARCH=%{karch} KBUILD_BUILD_VERSION="%{lapis_rel}-lapis" -j"$(nproc)" \
    Image Image.gz modules dtbs

%install
cd %{_builddir}/linux-%{kver}
unset LDFLAGS
kernver="$(make ARCH=%{karch} KBUILD_BUILD_VERSION="%{lapis_rel}-lapis" -s kernelrelease)"
modulesdir=%{buildroot}/usr/lib/modules/$kernver

make ARCH=%{karch} KBUILD_BUILD_VERSION="%{lapis_rel}-lapis" \
    INSTALL_MOD_PATH=%{buildroot}/usr \
    INSTALL_MOD_STRIP=1 \
    modules_install
rm -f %{buildroot}/usr/lib/modules/*/build %{buildroot}/usr/lib/modules/*/source

mkdir -p %{buildroot}/boot/dtbs/qcom "$modulesdir/devicetree"
install -Dm644 arch/arm64/boot/Image.gz %{buildroot}/boot/vmlinuz-$kernver
install -Dm644 arch/arm64/boot/Image %{buildroot}/boot/Image
install -Dm644 System.map %{buildroot}/boot/System.map-$kernver
install -Dm644 .config %{buildroot}/boot/config-$kernver

for dtb in sm8650-lenovo-tb520fu.dtb \
           sm8650-lenovo-tb520fu-kms.dtb \
           sm8650-lenovo-tb520fu-simplefb.dtb
do
    if [ -f "arch/arm64/boot/dts/qcom/$dtb" ]; then
        install -Dm644 "arch/arm64/boot/dts/qcom/$dtb" %{buildroot}/boot/dtbs/qcom/$dtb
        install -Dm644 "arch/arm64/boot/dts/qcom/$dtb" "$modulesdir/devicetree/$dtb"
    fi
done
if [ ! -f %{buildroot}/boot/dtbs/qcom/sm8650-lenovo-tb520fu.dtb ]; then
    echo "sm8650-lenovo-tb520fu.dtb was not built" >&2
    exit 1
fi
if [ -f "$modulesdir/devicetree/sm8650-lenovo-tb520fu-kms.dtb" ]; then
    ln -s devicetree/sm8650-lenovo-tb520fu-kms.dtb "$modulesdir/dtb"
fi
cp arch/arm64/boot/Image.gz "$modulesdir/vmlinuz"
install -Dm644 include/config/kernel.release \
    %{buildroot}/usr/share/kernel/lenovo-lapis/kernel.release

find %{buildroot}/usr/lib/modules \( -type f -o -type l \) \
    | sed 's|^%{buildroot}||' | sort > %{_builddir}/modules.files

builddir=%{buildroot}/usr/lib/modules/$kernver/build
install -Dt "$builddir" -m644 .config Makefile Module.symvers System.map
install -Dt "$builddir/kernel" -m644 kernel/Makefile
install -Dt "$builddir/arch/%{karch}" -m644 arch/%{karch}/Makefile
cp -a scripts "$builddir/"
if [ -e tools/objtool/objtool ]; then
    install -Dt "$builddir/tools/objtool" tools/objtool/objtool
fi
cp -a include "$builddir/"
mkdir -p "$builddir/arch/%{karch}"
cp -a arch/%{karch}/include "$builddir/arch/%{karch}/"
if [ -f "arch/%{karch}/kernel/asm-offsets.h" ]; then
    install -Dt "$builddir/arch/%{karch}/kernel" -m644 \
        arch/%{karch}/kernel/asm-offsets.h
fi
find . -name 'Kconfig*' -exec install -Dm644 {} "$builddir/{}" \;
for archdir in "$builddir"/arch/*/; do
    [ "$(basename "$archdir")" = "%{karch}" ] && continue
    rm -rf "$archdir"
done
rm -rf "$builddir/Documentation"
find -L "$builddir" -type l -delete
find "$builddir" -type f -name '*.o' -delete
mkdir -p %{buildroot}/usr/src
ln -sr "$builddir" %{buildroot}/usr/src/linux

{
    echo "/usr/lib/modules/$kernver/build"
    echo /usr/src/linux
} > %{_builddir}/devel.files

%posttrans
if [ -x /usr/bin/lapis-refresh-initramfs ]; then
    if /usr/bin/lapis-refresh-initramfs; then
        exit 0
    fi
fi
release_file=/usr/share/kernel/lenovo-lapis/kernel.release
if [ -f "$release_file" ]; then
    kernver=$(tr -d '\n' < "$release_file")
else
    kernver=$(ls -1d /usr/lib/modules/*lapis* 2>/dev/null | head -n1 || true)
    kernver=${kernver##*/}
fi
if [ -n "$kernver" ] && [ -d "/usr/lib/modules/$kernver" ]; then
    initramfs="/usr/lib/modules/$kernver/initramfs-$kernver.img"
    dracut --force --no-hostonly --no-kernel --add plymouth \
        --omit "firmware kernel-modules kernel-modules-extra kernel-network-modules bluetooth crypt systemd-cryptsetup dm lvm mdraid multipath nfs nbd iscsi fcoe fips cifs qemu qemu-net hwdb resume qcom-adsp devicetree-firmware" \
        --kver "$kernver" "$initramfs" || :
    if [ -d /boot ] && [ -f "$initramfs" ]; then
        # Do not write /boot/initramfs.img. That name is EndeavourOS on the
        # shared linuxboot partition. Fedora GRUB loads this file.
        cp -f "$initramfs" /boot/initramfs-linux-lapis.img || :
        cp -f "$initramfs" "/boot/initramfs-${kernver}.img" || :
        if [ -x /usr/bin/lapis-refresh-grub-config ]; then
            LAPIS_INITRAMFS_SOURCE="$initramfs" /usr/bin/lapis-refresh-grub-config || :
        fi
    fi
fi

%files
/boot/Image
/boot/vmlinuz-*
/boot/System.map-*
/boot/config-*
/boot/dtbs
/usr/share/kernel/lenovo-lapis

%files modules -f %{_builddir}/modules.files

%files devel -f %{_builddir}/devel.files
