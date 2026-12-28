Name:           libcamera
Epoch:          1
Version:        0.7.2
Release:        3%{?dist}
Summary:        Patched libcamera with TB520FU sensor helpers, CDAF autofocus, and anti-banding
License:        LGPL-2.1-or-later AND GPL-2.0-or-later
URL:            https://libcamera.org/
ExclusiveArch:  aarch64
# Mirror of upstream v0.7.2 tarball on Fedora's lookaside cache;
# gitlab.freedesktop.org serves an anti-bot HTML page to GitHub Actions runners.
Source0:        https://src.fedoraproject.org/repo/pkgs/libcamera/libcamera-v%{version}.tar.bz2/sha512/b25a4df03ee193f60b5ab4675315f5857b3f779a3acc360dae2eff19af207400ca78b16295f8660fa1297019813a4b397416fa8ec8925748d5456459c04506ef/libcamera-v%{version}.tar.bz2

Requires:       %{name}-ipa%{?_isa} = %{epoch}:%{version}-%{release}

%global debug_package %{nil}
%global __os_install_post %{nil}

%description
libcamera 0.7.2 built for the Lenovo Yoga Tab Plus (TB520FU) with GC13A0,
GC13A2, and SC202CS sensor helpers, faster Soft ISP AGC convergence, 50/60 Hz
anti-banding exposure quantization, on-demand VCM actuator power, Soft ISP
focus figure of merit, and contrast-detect autofocus (CDAF).

%package ipa
Summary:        Signed IPA modules for patched libcamera
Requires:       %{name}%{?_isa} = %{epoch}:%{version}-%{release}

%description ipa
Signed Soft ISP IPA module and tuning files for libcamera on TB520FU.

%package gstreamer
Summary:        GStreamer plugin for patched libcamera
Requires:       %{name}%{?_isa} = %{epoch}:%{version}-%{release}

%description gstreamer
GStreamer libcamerasrc plugin built against patched libcamera.

%package tools
Summary:        Command-line tools for patched libcamera
Requires:       %{name}%{?_isa} = %{epoch}:%{version}-%{release}

%description tools
Command-line camera test tools (cam) built against patched libcamera.

%prep
%autosetup -n libcamera-v%{version} -p1 -N
for p in \
    %{lapis_sourcedir}/patches/0001-gc13-sensor-helper-and-faster-agc.patch \
    %{lapis_sourcedir}/patches/0002-sc202cs-sensor-helper-and-properties.patch \
    %{lapis_sourcedir}/patches/0003-soft-isp-agc-antibanding.patch \
    %{lapis_sourcedir}/patches/0004-pipeline-simple-add-native-manual-focus-control.patch \
    %{lapis_sourcedir}/patches/0005-libcamera-camera_lens-power-actuator-while-streaming.patch \
    %{lapis_sourcedir}/patches/0006-software-isp-report-focus-figure-of-merit.patch \
    %{lapis_sourcedir}/patches/0007-pipeline-simple-add-contrast-detect-autofocus.patch; do
    patch -p1 < "$p"
done

%build
meson setup build \
    --prefix=%{_prefix} \
    --libdir=%{_libdir} \
    --libexecdir=%{_libexecdir} \
    --buildtype=release \
    -Dpipelines=simple \
    -Dipas=simple \
    -Dgstreamer=enabled \
    -Dcam=enabled \
    -Dqcam=disabled \
    -Dv4l2=disabled \
    -Dlc-compliance=disabled \
    -Dpycamera=disabled \
    -Ddocumentation=disabled \
    -Dtest=false \
    -Dwerror=false
meson compile -C build

%install
meson install -C build --destdir=%{buildroot}
rm -rf \
    %{buildroot}%{_includedir} \
    %{buildroot}%{_libdir}/pkgconfig \
    %{buildroot}%{_libdir}/libcamera.so \
    %{buildroot}%{_libdir}/libcamera-base.so

%files
%license LICENSES/LGPL-2.1-or-later.txt
%{_libdir}/libcamera.so.0.7*
%{_libdir}/libcamera-base.so.0.7*
%{_libexecdir}/libcamera

%files ipa
%{_libdir}/libcamera
%{_datadir}/libcamera

%files gstreamer
%{_libdir}/gstreamer-1.0/libgstlibcamera.so

%files tools
%{_bindir}/cam
%{_bindir}/libcamera-bug-report
