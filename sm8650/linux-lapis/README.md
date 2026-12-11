# linux-lapis

Arch package for the Lenovo Yoga Tab Plus kernel.

The source is the kernel.org [linux-7.4-rc6](https://git.kernel.org/torvalds/t/linux-7.4-rc6.tar.gz) tarball. `0001-lenovo-tb520fu-lapis.patch` is the lapis port on that tarball: the board device tree, panel, audio, fingerprint, and the DSI PHY bias mux. `makepkg` downloads the tarball and applies the patch. The built release is `7.4.0-rc6-lapis`.

The config is `arch/arm64/configs/lapis_defconfig`, with `LOCALVERSION` set to `-lapis`. The package installs the kernel, modules, and board DTB. Dracut builds the initramfs when the package is installed; `makepkg` does not.

```bash
makepkg -s
```
