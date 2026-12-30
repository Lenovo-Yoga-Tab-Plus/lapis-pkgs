# lapis-pkgs

Pacman repository for the Lenovo Yoga Tab Plus (TB520FU, codename lapis, SM8650P). The EndeavourOS image builder is the sibling `endeavouros-lapis` tree. It installs `lapis-metapkg` from this repo.

## Layout

`common/` has the two userspace tools this port built. `qrtr` is the sensor name service, and `hexagonrpc` (commit `40e50412812a`) is the ADSP sensor file server.

`qbootctl` is not packaged and must not be installed. `qbootctl -s` moves the active flag without the partition type GUIDs, and this tablet's bootloader then refuses every boot and stays in fastboot. `lapis-slot` in `lapis-utils` reads the slot state and marks the booted slot successful. Slots are switched from fastboot with `fastboot set_active`.

`sm8650/` has the kernel package, the firmware helper, ALSA UCM, WirePlumber, the topology, network and session config, the slot and charge tools, the hotspot, the ADB gadget, Goodix TEE fingerprint support (`lapis-fingerprint`), and `lapis-metapkg`.

`config/packages.local.txt` is the package list `scripts/build-local-packages.sh` builds. `config/packages.upstream.txt` is empty. This port does not mirror another tablet repo. `config/repo.env` holds the repo name, the architecture, and the kernel version.

`scripts/` builds the pacman repo and the Fedora RPM repo, writes both databases, and stages a Pages site. `.github/workflows/publish.yml` runs both builds on an ARM runner. The site goes out when both succeed.

The kernel package builds Linux 7.4-rc6 from the v7.4-rc6 tag archive and the ordered patch series in `sm8650/linux-lapis/PKGBUILD`. `sn.img`, keys, partition backups, and packed boot images stay out of this tree. The Lenovo device firmware is in `sm8650/lenovo-lapis-firmware/firmware`.

## Cutefish performance settings

The performance profile allows the GPU to idle at 231 MHz and keeps the
903 MHz peak. On supported Tianma panels, select 144 Hz and enable VRR in
Cutefish to use adaptive refresh in fullscreen apps. See the
[kernel notes](sm8650/linux-lapis/README.md#native-variable-refresh) for the boot override.

To skip KDE Calendar reminders only in Cutefish, copy
`/etc/xdg/autostart/org.kde.kalendarac.desktop` to
`~/.config/autostart/org.kde.kalendarac.desktop` if you have no user override.
Add `NotShowIn=Cutefish;` under `[Desktop Entry]` or append `Cutefish;` to
the existing exclusion list. Remove that entry to restore reminders at
the next sign-in. This preference is per user.

## Lapis Control Center

Open **Lapis Control Center** from the launcher or run `lapis-control` in a graphical session.

- **Overview** shows CPU, GPU and board temperatures, memory use, USB input, power profiles, battery health and charging presets. USB input includes charging and other tablet loads.
- **Gaming** requests the desktop performance profile, inhibits idle blanking and asks the active seat’s pen service to use Novatek gaming input. Minimize the window while playing. Select **End** or close the window to release the requests. The pen service reapplies the current saved touch preference on its next poll. Game Mode works across applications and leaves thermal limits and display timing alone.
- **Device** provides panel contrast, supported desktop display switches, flashlight, pen and audio controls.
- **Tools** shows touch counters and wake status, tests motion and identifies the decoder used for local videos.

Game Mode needs the desktop power profiles D-Bus service and a performance profile. The touch override requires the updated `lapis-pen-button` service. Monitor values marked with a dash are unavailable. Linux cooling states do not include every firmware limit.

Run `python3 tests/game-tablet.py` in an active tablet desktop to test activation and both exit paths. Close other Game Mode sessions first. Run `python3 tests/control-tablet.py` for the battery, gyroscope and video checks.

## Local build

Keep reusable archives under `build-output/`. Start with a clean publication
directory for each full build. Move any existing `repo/repo` or
`repo/ultramarine` directory aside first. The release selector checks the
current package lists and records each archive digest. It needs Python 3.11
or newer. The signing job verifies those digests again before using its key.

On an aarch64 host, from this directory:

```bash
docker build -t lapis-pkgs-builder .
mkdir -p build-output/repo

docker run --rm \
  -e LOCAL_BUILDER_ROOT=/work \
  -v "$PWD/build-output:/repo" \
  -v "$PWD/config:/config" \
  -v "$PWD/common:/work/common" \
  -v "$PWD/sm8650:/work/sm8650" \
  lapis-pkgs-builder /usr/local/bin/build-local-packages.sh

python3 scripts/fetch-upstream.py
python3 scripts/release-files.py stage local
docker run --rm -v "$PWD:/work" -w /work lapis-pkgs-builder scripts/compose-repo.sh
scripts/stage-pages.sh
```

The builder does not install `linux-firmware-qcom`. The image build does. `lenovo-lapis-firmware` packs the device blobs from `firmware/` next to its PKGBUILD. It leaves out the generic Bluetooth, SQE, and GMU files that `linux-firmware-atheros` and `linux-firmware-qcom` already install. Set `LAPIS_FIRMWARE_ROOT` to use a different tree.

One package on the host:

```bash
cd sm8650/alsa-ucm-conf-sm8650
makepkg -s
```

## Fedora

The Fedora 45 image installs the same device stack from the dnf repository at `repo/ultramarine/`. `config/packages.fedora.txt` is the package list. The specs are in `fedora/specs/`. Package names follow the image: `kernel-lapis` and `kernel-lapis-modules` are the `linux-lapis` sources, and `lapis-metapkg` pulls the rest.

`qbootctl` is not built. `lapis-utils` obsoletes it. `lapis-slot` reads the slot and marks the booted slot successful.

`lapis-sensor-proxy` is also a Fedora package. It carries `libssc` and replaces the daemon that Fedora's `iio-sensor-proxy` runs, so rotation works on a fresh image.

On an aarch64 host, from this directory:

```bash
docker build -f fedora/Dockerfile -t lapis-pkgs-fedora .
mkdir -p build-output/ultramarine

docker run --rm \
  -v "$PWD:/work" \
  -e OUTPUT_ROOT=/work/build-output \
  lapis-pkgs-fedora /usr/local/bin/build-fedora-packages.sh

python3 scripts/release-files.py stage fedora

docker run --rm -v "$PWD:/work" -w /work \
  lapis-pkgs-fedora /usr/local/bin/compose-fedora-repo.sh
```

`FEDORA_ONLY=lapis-configs,lapis-dracut` builds those packages and leaves the others. The kernel package downloads the v7.4-rc6 tag archive during its build.


## Boot updates

Build and deploy the matching image builders before publishing the staged kernel
packages. Both builders accept older packages too. The kernel installs files in
`/usr/share/kernel/lenovo-lapis/boot`. The image builders copy those files into
their initial boot volumes. On an installed tablet the upgrade helper checks
the mounted boot label and preserves the legacy set before package replacement.
EndeavourOS also needs the EOSLAPIS ESP mounted at `/boot/efi`.

The post-transaction publisher builds a fresh initramfs and places the matching
kernel and DTBs in a content-addressed directory under `/boot/lapis/eos` or
`/boot/lapis/fedora`. It replaces the menu after the files are complete.
The previous entry covers boot files only. Package upgrades can remove modules
from the root filesystem, so it does not restore the entire operating system.
If publication fails, correct the reported error and run
`lapis-refresh-initramfs` again before rebooting.

Run `bash tests/kernel-behavior.sh /path/to/patched/linux` to check USB
role replay, runtime suspend and audio calibration with simulated hardware.
Run `bash tests/kernel-inputs.sh` and `bash tests/boot-update.sh` from the
repository root. The upgrade tests use temporary directories and simulated
mounts and dracut output.

### Release verification

The Pages job signs both package formats and their databases after building.
The release fingerprint is `E8C73999696CF46270F0D0FFCB5F57315C476DE6`.
Verify it independently before trusting config/lapis.asc. For DNF, install that
file as /etc/pki/rpm-gpg/RPM-GPG-KEY-lapis before enabling lapis-pkgs.repo.
For pacman, add the key with pacman-key --add, locally sign the fingerprint
with pacman-key --lsign-key and set SigLevel = Required TrustedOnly for lapis-pkgs.
Unsigned local build output is for staging only.
