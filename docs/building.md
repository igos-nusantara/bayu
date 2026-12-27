# Building Bayu

Everything Bayu ships is built from this repository with `make`. Each target
runs one of the scripts in `build.sh`, `packaging/` and `builder/`; the
release workflow (`.github/workflows/release.yml`) runs the same scripts in
the same order, so a local build is what a release builds.

```shell
make            # lists the targets
make all        # every package, then the live ISO
```

## Requirements

- A Linux host with **Podman**. The packages and images are built inside an
  AlmaLinux 10 container (`packaging/Containerfile`, image `bayu-builder`),
  so the host distribution does not matter.
- **sudo** for the ISO and disk image (loop devices, a privileged container).
- **KVM** and QEMU to boot them (`make vm`, `make iso-vm`, `make e2e`,
  `make kernel-test`).
- Plenty of disk space: the kernel build is the largest.

The first build downloads and compiles Skia (for `bayu-toolkit`) and takes a
while; later builds reuse it.

## Outputs

| Path | What |
|---|---|
| `out/rpms/` | the Bayu RPMs (one per component, see [RPM packages](#rpm-packages)) and the .src.rpm |
| `out/repo/` | a dnf repository of everything the system installs from this build: the RPMs above, the kernel, `wl`, `usb_modeswitch`, lapis |
| `out/igos-bayu-live.iso` | the live ISO (`PROFILE=almalinux`: `out/alma-bayu-live.iso`) |
| `out/igos-bayu.qcow2` | the disk image |
| `build/`, `out/stage/` | the development build of `make desktop` |
| `~/.cache/bayu-kernel/`, `~/.cache/bayu-wl/`, ... | kernel, wl and usb_modeswitch builds, reused until their version changes |

## RPM packages

`packaging/bayu-desktop.spec` builds the whole monorepo once and splits it into
one package per component. A file the build installs that no package lists
fails the build.

| Package | Component | What |
|---|---|---|
| `bayu-desktop` | | Metapackage: every package below except the `-devel` ones and `nabau`, of the same build, and the system services (NetworkManager, PipeWire, CUPS, fonts...). Images install it; its `%post` makes the system-wide fixes and enables printing. |
| `bayu-toolkit`, `bayu-toolkit-devel` | `bayu-toolkit` | The UI libraries every Bayu application links; headers, CMake package, `.so` links |
| `bayu-framework`, `bayu-framework-devel` | `bayu-framework` | The client libraries (accounts, audio, NetworkManager...) and file operations; headers, CMake packages |
| `bayu-qt-plugins` | `qt-plugins` | Qt platform theme, style, image formats |
| `bayu-core` | `bayu-core` | Session, services, polkit agent, app runtime, default fonts |
| `bayu-compositor` | `bayu-compositor` | Compositor and shell |
| `bayu-dm` | `bayu-dm` | Display manager, its PAM files and the `bayu-greeter` user |
| `bayu-filemanager` | `filemanager` | File manager and mount daemon |
| `bayu-terminal` | `terminal` | Terminal |
| `bayu-settings` | `settings` | Settings, its admin helper, the driver database, the zram configuration |
| `bayu-system-monitor` | `system-monitor` | System monitor |
| `bayu-text-editor` | `text-editor` | Text editor |
| `bayu-calendar` | `calendar` | Calendar and reminders |
| `bayu-store` | `bayu-store` | Store and welcome screen; adds the Flathub and IGOS Flatpak remotes |
| `xdg-desktop-portal-bayu` | `xdg-desktop-portal-bayu` | Portal backend |
| `bayu-computer-use` | `bayu-computer-use` | The client that drives the desktop for an agent |
| `bayu-icons` (noarch) | `icons` | Icon theme |
| `bayu-gtk-theme` (noarch) | `gtk-theme` | GTK 3 and GTK 4 themes |
| `bayu-wallpapers` (noarch) | `wallpapers` | Wallpapers |
| `nabau` | `nabau` | The installer, on live media only; requires only `bayu-toolkit` |

Every component package requires `bayu-toolkit` (and `bayu-framework` where it
links it) of exactly the same version and release, because their ABI is not
versioned, and conflicts with an older `bayu-desktop`: up to 0.3.37
`bayu-desktop` held every file, and `dnf upgrade` moves them to the component
packages in one transaction. A new component needs its own `%package` and
`%files` in the spec, and a `Requires` on the metapackage.

## Targets

### Packages

| Target | Runs | Does |
|---|---|---|
| `make rpm` | `packaging/build-rpm.sh` | Builds the `bayu-builder` container and the Bayu RPMs ([RPM packages](#rpm-packages)) into `out/rpms` and `out/repo`. A `vX.Y.Z` tag on HEAD gives version X.Y.Z-1; otherwise a dated snapshot of the last tag; `BAYU_VERSION` and `BAYU_RELEASE` override them. |
| `make kernel` | `packaging/kernel/build-kernel.sh`, `packaging/wl/build-wl.sh`, `packaging/usb-modeswitch/build-usb-modeswitch.sh` | AlmaLinux's kernel rebuilt with `packaging/kernel/kernel-local` and `cs8409-macbookpro.patch`; RPM Fusion's `wl` for it; Fedora's `usb_modeswitch`. |
| `make kernel-test` | `packaging/kernel/test-kernel.sh` | Checks the kernel build before anything uses it: its config (binder, PSI), every driver of `wireless-modules.txt`, MacBook Pro keyboard and sound, that `wl` builds, and that it boots in QEMU and loads them. A pass is remembered next to the build. |
| `make lapis` | `packaging/fetch-lapis.sh` | Adds the latest lapis release (Android apps), checked against its `SHA256SUMS`. `packaging/fetch-lapis.sh 0.7.0` takes a given version. |
| `make packages` | | `rpm`, `kernel`, `kernel-test` and `lapis`. |
| `make sign` | `builder/sign-rpms.sh` | Signs `out/rpms` and `out/repo` with the IGOS repository key, from `BAYU_REPO_GPG_KEY`. Only releases need it. |

### System

| Target | Runs | Does |
|---|---|---|
| `make iso` | `builder/build-iso.sh` | The live ISO of `PROFILE` (`igos` by default, or `almalinux`), from `out/repo` and the profile's repositories. It boots on BIOS and UEFI, from a DVD or a USB stick written with `dd`, and carries its own checksum for the installer's media check. |
| `make image` | `builder/build-image.sh` | A bootable disk image of `PROFILE`. |
| `make all` | | `packages`, then `iso`. |

### Running and testing

| Target | Runs | Does |
|---|---|---|
| `make vm` | `builder/run-vm.sh` | Boots the disk image, screen over VNC on the Tailscale address (`VNC_ADDR`, `VNC_DISPLAY`). |
| `make iso-vm` | `UEFI=yes builder/run-vm.sh` | Boots the live ISO with UEFI firmware, as a Mac would. |
| `make serve` | `packaging/serve-repo.sh` | Serves `out/repo` over HTTP (port 8090), so running systems take new builds with `sudo dnf upgrade --refresh` instead of a new image. |
| `make e2e` | `tests/installer/e2e.py` | Installs the ISO in VMs through the installer's window and checks what it installed; `SCENARIOS="blank luks"` picks scenarios (`tests/installer/e2e.py --list`). See `tests/installer/README.md`. |

### Development

| Target | Runs | Does |
|---|---|---|
| `make desktop` | `build.sh` | Builds the components on this host into `STAGE` (`out/stage`), each finding the ones before it there; `COMPONENTS="terminal settings"` builds only those. Needs their build dependencies on the host: on AlmaLinux 10, `sudo dnf builddep packaging/bayu-desktop.spec`. |
| `make clean` | | Removes `build/` and `out/`; the caches in `~/.cache` stay. |

## Variables

| Variable | Default | For |
|---|---|---|
| `PROFILE` | `igos` | `iso`, `image`, `vm`, `iso-vm`, `e2e`: the profile in `builder/profiles/` |
| `ISO`, `IMAGE` | from the profile's `IMAGE_NAME` | the file `vm`, `iso-vm` and `e2e` use |
| `STAGE`, `COMPONENTS` | `out/stage`, all | `desktop` |
| `SCENARIOS` | all | `e2e` |
| `CONFIG`, `REPOS` | the profile's | another `profile.conf` or `repos.d` for `iso` and `image` |
| `KERNEL`, `BUILD` | in `build-kernel.sh` | `kernel`: another Fedora kernel (Koji), or Bayu's build number of it |
| `WL_BUILD` | in `build-wl.sh` | `kernel`: Bayu's build number of akmod-wl |
| `ALMA_MIRROR`, `EPEL_MIRROR` | | `rpm`: mirrors for the build container |
| `BAYU_REPO_GPG_KEY` | | `sign` |

Variables go on the command line (`make iso PROFILE=almalinux`) or in the
environment; the scripts read the same names.

## Changing the kernel

- A config option: add it to `packaging/kernel/kernel-local`, which the
  kernel spec merges over Fedora's config. The spec checks every
  architecture's config: an option that brings new ones needs them set
  too (`# CONFIG_X is not set`), or the build stops at %prep.
- A source change: `packaging/kernel/cs8409-macbookpro.patch` is applied by
  the kernel spec as `linux-kernel-test.patch`; changes go into it, as one
  patch with `a/` and `b/` paths from the kernel tree.
- Either way, raise `BUILD` in `build-kernel.sh`: the build is cached by
  kernel version and `BUILD`, and the new release must sort above the last.
- Add a check for it to `packaging/kernel/test-kernel.sh`, then
  `make kernel kernel-test`.
- `make kernel` writes the build's whole config to
  `packaging/kernel/config-x86_64`, and its driver database to
  `packaging/kernel/drivers.db` (`driver-db.sh`: the firmware each module
  loads and its package, the modules outside `kernel-modules`, and the
  proprietary drivers of `proprietary-drivers`, as NVIDIA's), which Settings >
  Drivers & Hardware reads; commit both with the change, so the difference to
  the last kernel shows in the diff.

The kernel is Fedora's (its source RPM from Koji), built for EL10 with the
Fedora config (issue #133). A workflow opens a pull request when Fedora 44
publishes a newer kernel, after building and testing it. A change to
`packaging/wl`'s patches raises `WL_BUILD` in `build-wl.sh`, so installed
systems get the new akmod-wl.

## Releases

A `vX.Y.Z` tag starts the release workflow on the self-hosted runner. It runs
`make packages`, `make sign` and `make iso` in effect, then:

- publishes the RPMs as a GitHub release;
- uploads the ISO to R2 as `iso/nightly/ign26-bayu-harian-<timestamp>.iso`
  and `ign26-bayu-harian-latest.iso` (`builder/publish-nightly.sh`);
- adds the RPMs to the Bayu dnf repository, `repo/26/bayu` on R2, which the
  IGOS mirror host then pulls (`builder/publish-repo.sh`).

Publishing needs the R2 credentials and the signing key, which only the
workflow has.

IGOS Nusantara's own packages (`ign-release`, `ign-logos`, `ign-config`...)
are built and published from
[igos-nusantara/ign-packages](https://github.com/igos-nusantara/ign-packages)
with its `build.sh` and `publish.sh`.
