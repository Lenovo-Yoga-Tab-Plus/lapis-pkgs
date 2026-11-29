# libcamera-lapis

Patch set for Arch `libcamera` / `libcamera-ipa` 0.7.2 on the TB520FU.

## Why

Soft ISP AGC starts from the sensor V4L2 defaults and only walks exposure/gain
by a small factor each frame. Without a `CameraSensorHelper`, gain codes are
treated as opaque integers with a 1.0 step, so the first Snapshot open fades
in from near-black on both GC13A0 and GC13A2.

## Patch

`patches/0001-gc13-sensor-helper-and-faster-agc.patch`

- Registers linear gain helpers for `gc13a0` (1024 = 1x) and `gc13a2` (8192 = 1x)
- Adds sensor delay properties for both
- Raises Soft ISP `kExpMaxStep` from 0.15 to 0.50 so large errors close faster

Apply on top of upstream `v0.7.2`, rebuild `libcamera` + `libcamera-ipa`, and
re-sign the IPA modules with the distro key (or the package will isolate them).

## Companion kernel change

`gc13a0.c` now defaults analogue gain to 8x on both sensors so the first
preview frame is already usable before AGC finishes. That is in
`linux-lapis` pkgrel 12.
