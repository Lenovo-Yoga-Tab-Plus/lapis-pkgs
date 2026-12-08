# libcamera-lapis

Patch set for Arch `libcamera` / `libcamera-ipa` 0.7.2 on the TB520FU.

## Why

Soft ISP AGC starts from the sensor V4L2 defaults and only walks exposure/gain
by a small factor each frame. Without a `CameraSensorHelper`, gain codes are
treated as opaque integers with a 1.0 step, so the first Snapshot open fades
in from near-black on both GC13A0 and GC13A2. The rear 2 MP macro sensor
(SC202CS) also needs sensor delay properties and a black-level helper so Soft
ISP does not fall back to uncalibrated defaults.

## Patches

1. `patches/0001-gc13-sensor-helper-and-faster-agc.patch`
   - Registers linear gain helpers for `gc13a0` (1024 = 1x) and `gc13a2` (8192 = 1x)
   - Adds sensor delay properties for both
   - Raises Soft ISP `kExpMaxStep` from 0.15 to 0.50 so large errors close faster

2. `patches/0002-sc202cs-sensor-helper-and-properties.patch`
   - Registers `CameraSensorHelperSc202cs` (`blackLevel_ = 4096`, `1024 = 1x`)
   - Adds `sc202cs` sensor properties (1.75 µm pixel pitch, 2-frame exposure/vblank delays)

3. `patches/0003-soft-isp-agc-antibanding.patch`
   - Adds optional `Agc.flickerPeriod` (in µs, e.g. `10000` for 50 Hz mains, `8333` for 60 Hz)
   - Quantizes Soft ISP exposure to integer multiples of `flickerPeriod` once exposure reaches one period, absorbing the remainder in analogue gain to stop indoor rolling-shutter banding

4. `patches/0004-pipeline-simple-add-native-manual-focus-control.patch`
   - Adds `controls::draft::FocusAbsolute` for native V4L2 lens actuator manual focus

5. `patches/0005-libcamera-camera_lens-power-actuator-while-streaming.patch`
   - Keeps the VCM actuator subdev closed while idle and powers it only while streaming, restoring focus position on start

6. `patches/0006-software-isp-report-focus-figure-of-merit.patch`
   - Computes luminance-normalized horizontal gradient Focus Figure of Merit (`FocusFoM`) in the centre half of the Soft ISP stats window

7. `patches/0007-pipeline-simple-add-contrast-detect-autofocus.patch`
   - Implements coarse+fine Contrast-Detect Autofocus (CDAF) in the `simple` pipeline handler (`AfModeContinuous` default, `AfModeAuto`, `AfModeManual`)

Apply all patches in order on top of upstream `v0.7.2`, rebuild `libcamera` +
`libcamera-ipa`, and re-sign the IPA modules with the distro key (or the
package will isolate them).

## Companion kernel and config changes

- `gc13a0.c` defaults analogue gain to 8x on both sensors so the first preview
  frame is already usable before AGC finishes.
- `sc202cs.c` exposes `V4L2_CID_LINK_FREQ` (288 MHz), writable `V4L2_CID_VBLANK`
  (with dynamic exposure bounds), and registers as `"sc202cs"` for tuning lookup.
- `lapis-configs` ships Soft ISP YAML tuning files for `gc13a0`, `gc13a2`, and
  `sc202cs` under `/usr/share/libcamera/ipa/simple/`.
