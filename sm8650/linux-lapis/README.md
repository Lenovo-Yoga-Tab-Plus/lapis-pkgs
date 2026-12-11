# linux-lapis

Arch package for the Lenovo Yoga Tab Plus kernel.

The source is Linus's [v7.4-rc6](https://github.com/torvalds/linux/archive/refs/tags/v7.4-rc6.tar.gz) tag archive. `0001-lenovo-tb520fu-lapis.patch` is the lapis port on that tree: the board device tree, panel, audio, fingerprint, and the DSI PHY bias mux. `makepkg` downloads the tarball and applies the patch. The built release is `7.4.0-rc6-lapis`.

The config is `arch/arm64/configs/lapis_defconfig`, with `LOCALVERSION` set to `-lapis`. The package installs the kernel, modules, and board DTB. Dracut builds the initramfs when the package is installed; `makepkg` does not.

```bash
makepkg -s
```
