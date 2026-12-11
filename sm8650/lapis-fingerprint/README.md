# Lenovo TB520FU Goodix TEE fingerprint support (`lapis-fingerprint`)

Hardware-backed fingerprint enrollment, verification, template management, and
GNOME (`fprintd` / GDM) unlock for the Lenovo Yoga Tab Plus (TB520FU, `lapis`).

## Architecture

- **TEE path:** Communicates with the signed `goodixfp64` QSEECOM TA via
  Qualcomm `minkipc` (`/dev/tee0`, `CQSEEComCompatAppLoader` UID 122) and the
  resident `keymaster64` TA.
- **`lapis-qtee.service`:** Runs `qtee_supplicant` providing RPMB
  (`/dev/bsg/*`) and GPFS/FS secure-storage listeners
  (`/var/lib/qtee_supplicant/vendor/tzstorage`). `librpmbservice` retries
  an RPMB read when the UFS device reports a unit attention.
  `rpmb-unit-attention.patch` is that change.
- **Enrollment & Authentication:**
  - Initializes the TA (`set_hmac_key` `2/0x6d`, `1000`, `1001`, series-46
    ASP/palm models via `1113`, `1005`, `1014` `set_active_group`).
  - Enrollment requests a live `1006` challenge, mints a hardware auth token
    via Gatekeeper (`keymaster64`), authorizes `1007`, streams 20 real-time
    capture stages over netlink IRQ + `1016`, and commits the encrypted
    template in the TEE via `1012` (`save`) + `1008` (`post_enroll`).
  - Identification/verification arms `1010` (`authenticate`) and awaits a
    genuine TEE match (`status=0, type=1, fid!=0`) via `1016`.
  - Template enumeration (`1015`) and deletion (`1013`) keep `fprintd` and TEE
    storage synchronized.
- **GNOME integration:** Ships a patched `libfprint-2.so.2` (`v1.94.100`) loaded
  only by `fprintd.service` via `/usr/lib/systemd/system/fprintd.service.d/90-lapis-fingerprint.conf`.
  Works directly with **GNOME Settings -> System -> Users -> Fingerprint Login**
  and **GDM / GNOME Shell lockscreen**.
