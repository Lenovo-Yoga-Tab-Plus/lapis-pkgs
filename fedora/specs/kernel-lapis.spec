%global lapis_rel 48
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
# keeps the previous kernel-lapis installed. The exact module dependency
# then blocks upgrades. The boot publisher manages rollback separately.
Requires:       kernel-lapis-modules = %{version}-%{release}
Requires:       coreutils
Requires(pre):  lapis-grub-config >= 1.0-14
Requires:       lapis-grub-config >= 1.0-14
Requires:       lapis-dracut >= 1.0-12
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
GRUB loads a complete kernel, DTB and initramfs set. Modules are in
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
patch -Np1 -i %{lapis_sourcedir}/0003-lapis-touch-wake.patch
patch -Np1 -i %{lapis_sourcedir}/0004-lapis-early-gesture.patch
patch -Np1 -i %{lapis_sourcedir}/0005-lapis-backlight-resume.patch
patch -Np1 -i %{lapis_sourcedir}/0006-lapis-x4-cooling.patch
patch -Np1 -i %{lapis_sourcedir}/0007-lapis-stock-thermal.patch
patch -Np1 -i %{lapis_sourcedir}/0008-lapis-cpu-thermal-lmh.patch
patch -Np1 -i %{lapis_sourcedir}/0009-lapis-geni-uart-mask-io-data-irqs.patch
patch -Np1 -i %{lapis_sourcedir}/0010-lapis-dpu-vrr.patch
patch -Np1 -i %{lapis_sourcedir}/0011-lapis-security-and-driver-fixes.patch
patch -Np1 -i %{lapis_sourcedir}/0012-lapis-stock-battery-pm.patch
patch -Np1 -i %{lapis_sourcedir}/0013-lapis-single-video-ctl-flush.patch
patch -Np1 -i %{lapis_sourcedir}/0014-lapis-tdm-tx-iv-sense.patch
patch -Np1 -i %{lapis_sourcedir}/0015-dwc3-qcom-host-connect-resume.patch
patch -Np1 -i %{lapis_sourcedir}/0016-quiet-expected-device-conditions.patch
patch -Np1 -i %{lapis_sourcedir}/0017-dwc3-replay-role.patch
patch -Np1 -i %{lapis_sourcedir}/0018-dwc3-lapis-runtime-pm.patch
patch -Np1 -i %{lapis_sourcedir}/0019-q6apm-calibration-errors.patch
patch -Np1 -i %{lapis_sourcedir}/0020-nt36532e-finger-axes.patch
patch -Np1 -i %{lapis_sourcedir}/0021-nt36532e-restore-edge-settings.patch
patch -Np1 -i %{lapis_sourcedir}/0022-ath12k-power-up-errors.patch
patch -Np1 -i %{lapis_sourcedir}/0023-lapis-battery-current-limit.patch
patch -Np1 -i %{lapis_sourcedir}/0024-lapis-ufs-reference-supplies.patch
patch -Np1 -i %{lapis_sourcedir}/0025-lapis-splash-pen-rtc.patch
patch -Np1 -i %{lapis_sourcedir}/0026-lapis-early-mapping.patch
patch -Np1 -i %{lapis_sourcedir}/0027-lapis-apm-calibration.patch
patch -Np1 -i %{lapis_sourcedir}/0028-lapis-soundwire-tx.patch
patch -Np1 -i %{lapis_sourcedir}/0029-lapis-geni-uart-suspend-irq.patch
patch -Np1 -i %{lapis_sourcedir}/0030-lapis-dpu-vrr-seamless-switch.patch
patch -Np1 -i %{lapis_sourcedir}/0031-lapis-touch-watchdog.patch
patch -Np1 -i %{lapis_sourcedir}/0032-lapis-nt36532-disable-continuous-avr.patch
patch -Np1 -i %{lapis_sourcedir}/0033-lapis-tianma-native-vrr.patch
patch -Np1 -i %{lapis_sourcedir}/0034-lapis-ufs-resume.patch
patch -Np1 -i %{lapis_sourcedir}/0035-ath12k-stats-completion.patch
cd %{_builddir}/linux-%{kver}
make ARCH=%{karch} lapis_defconfig
./scripts/config --file .config -d LOCALVERSION_AUTO
./scripts/config --file .config --set-str LOCALVERSION "-lapis"
./scripts/config --file .config -d QCOM_OCMEM
./scripts/config --file .config -e DRM_MSM
./scripts/config --file .config -e PCIEASPM_POWER_SUPERSAVE
./scripts/config --file .config -m PCI_PWRCTRL_PWRSEQ
./scripts/config --file .config -m KEYBOARD_LENOVO_TB520FU_POGO
./scripts/config --file .config -m REGULATOR_WL2868C
./scripts/config --file .config -m CHARGER_LENOVO_TB520FU_PEN
./scripts/config --file .config -e QCOMTEE
./scripts/config --file .config -m TEE_QSEECOM
./scripts/config --file .config -e INPUT_GOODIX_FP_SPI
./scripts/config --file .config -e QCOM_MDT_LOADER
./scripts/config --file .config -e PSI
./scripts/config --file .config -e ANDROID_BINDER_IPC
./scripts/config --file .config -e ANDROID_BINDERFS
./scripts/config --file .config --set-str ANDROID_BINDER_DEVICES ""
./scripts/config --file .config -e AUDIT
./scripts/config --file .config -e AUDITSYSCALL
./scripts/config --file .config -e TMPFS_XATTR
./scripts/config --file .config -e SECURITY
./scripts/config --file .config -e SECURITYFS
./scripts/config --file .config -e SECURITY_NETWORK
./scripts/config --file .config -e SECURITY_PATH
./scripts/config --file .config -e SECURITY_DMESG_RESTRICT
./scripts/config --file .config -e SECURITY_SELINUX
./scripts/config --file .config -e SECURITY_SELINUX_BOOTPARAM
./scripts/config --file .config -e SECURITY_SELINUX_DEVELOP
./scripts/config --file .config -e SECURITY_SELINUX_AVC_STATS
./scripts/config --file .config -e SECURITY_YAMA
./scripts/config --file .config -e SECURITY_LANDLOCK
./scripts/config --file .config -e SECURITY_LOCKDOWN_LSM
./scripts/config --file .config -e HARDENED_USERCOPY
./scripts/config --file .config -e FORTIFY_SOURCE
./scripts/config --file .config -e SLAB_FREELIST_HARDENED
./scripts/config --file .config -e SLAB_FREELIST_RANDOM
./scripts/config --file .config -e INIT_ON_ALLOC_DEFAULT_ON
./scripts/config --file .config -e LIST_HARDENED
./scripts/config --file .config -e BUG_ON_DATA_CORRUPTION
./scripts/config --file .config -e SCHED_STACK_END_CHECK
./scripts/config --file .config -e SHUFFLE_PAGE_ALLOCATOR
./scripts/config --file .config -e IO_STRICT_DEVMEM
./scripts/config --file .config -d LEGACY_PTYS
./scripts/config --file .config --set-str LSM "landlock,lockdown,yama,loadpin,safesetid,selinux,ipe,bpf"
./scripts/config --file .config --set-str INITRAMFS_SOURCE ""
make ARCH=%{karch} olddefconfig
for symbol in MEDIA_SUPPORT VIDEO_QCOM_IRIS QCOMTEE INPUT_GOODIX_FP_SPI QCOM_Q6V5_PAS PCIEASPM_POWER_SUPERSAVE SECURITY_SELINUX SECURITY_LANDLOCK SECURITY_YAMA SECURITY_LOCKDOWN_LSM HARDENED_USERCOPY FORTIFY_SOURCE SLAB_FREELIST_HARDENED; do
  grep -qx "CONFIG_${symbol}=y" .config || { echo "Expected built-in $symbol" >&2; exit 1; }
done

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

mkdir -p %{buildroot}/usr/share/kernel/lenovo-lapis/boot/dtbs/qcom "$modulesdir/devicetree"
install -Dm644 arch/arm64/boot/Image.gz %{buildroot}/usr/share/kernel/lenovo-lapis/boot/vmlinuz-$kernver
install -Dm644 arch/arm64/boot/Image %{buildroot}/usr/share/kernel/lenovo-lapis/boot/Image
install -Dm644 System.map %{buildroot}/usr/share/kernel/lenovo-lapis/boot/System.map-$kernver
install -Dm644 .config %{buildroot}/usr/share/kernel/lenovo-lapis/boot/config-$kernver

for dtb in sm8650-lenovo-tb520fu.dtb \
           sm8650-lenovo-tb520fu-kms.dtb \
           sm8650-lenovo-tb520fu-simplefb.dtb
do
    if [ -f "arch/arm64/boot/dts/qcom/$dtb" ]; then
        install -Dm644 "arch/arm64/boot/dts/qcom/$dtb" %{buildroot}/usr/share/kernel/lenovo-lapis/boot/dtbs/qcom/$dtb
        install -Dm644 "arch/arm64/boot/dts/qcom/$dtb" "$modulesdir/devicetree/$dtb"
    fi
done
if [ ! -f %{buildroot}/usr/share/kernel/lenovo-lapis/boot/dtbs/qcom/sm8650-lenovo-tb520fu.dtb ]; then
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

%pre
if [ "$1" -gt 1 ]; then
    /usr/bin/lapis-refresh-grub-config --preserve || exit 1
fi

%posttrans
/usr/bin/lapis-refresh-initramfs

%files
/usr/share/kernel/lenovo-lapis

%files modules -f %{_builddir}/modules.files

%files devel -f %{_builddir}/devel.files
