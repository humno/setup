# setup

Keeps one setup across a person's devices, the way git status keeps a worktree, against the humno catalog and a data repo you own.

## What it does

`humno-setup` compares one device with what its data repo says it should be, the way `git status` compares a
worktree with a commit, and takes each difference either way: `keep` writes the machine's state into the device's
overlay or the settings store, `drop` puts the machine back. It runs natively on Windows and Linux and reads the
same [catalog](https://github.com/humno/catalog) as the [installer](https://github.com/humno/installer), whose core
it is built on.

    humno-setup init --device NAME --data DIR --catalog DIR [--chezmoi PATH]
                      remember this device, create its age key, write its recipient into its overlay
    humno-setup status            what differs between this machine and its overlay
    humno-setup keep <thing>      write the machine's state into the overlay or the settings store
    humno-setup drop <thing>      put the machine back to what the overlay and the store say
    humno-setup apply             write every stored setting onto this machine
    humno-setup rekey             encrypt every stored secret to every device's recipient

## What status reports

| word | thing | keep | drop |
|---|---|---|---|
| `extra` | `package:`, `flatpak:`, `winget:` installed outside the overlay | into the overlay, as the catalog app when one installs it | uninstalled |
| `missing` | `app:` the overlay wants and nothing of it is installed | `apps.remove` | installed (not from the AUR) |
| `changed` | `file:` a package file that differs from its package (`pacman -Qkk`, not only its time) | `files.keep` | restored from the cached package |
| `unowned` | `file:` under `/etc` that no package owns and the system did not generate | `files.keep` | deleted |
| `enabled` | `service:`, `user-service:` enabled by hand, not by its preset | `services.system`, `services.user` | disabled and stopped |
| `modified` | `setting:` stored, and different on the machine | the machine's copy into the store | the stored copy onto the machine |
| `absent` | `setting:` stored, and not on the machine | `settings.remove` | the stored copy onto the machine |
| `new` | `setting:` on the machine, a setting by the catalog, not stored | into the store | deleted from the machine |

Packages come from `pacman -Qqe` and `flatpak list` on Linux and `winget export` on Windows. `keep` only writes
files in the data repo and says which; commit and push them with `git` yourself. On a btrfs root a `drop` that
changes the system outside pacman is wrapped in a snapper pre and post snapshot (snap-pac takes them around pacman),
so undo is snapper's and grub-btrfs's.

## The data repo

- `devices/<device>.toml`, the device's overlay, written whole by `keep` (sorted lists, no comments kept):

      setup = "workstation"        # the setup this device follows; required on Linux
      age_recipient = "age1..."    # this device's public key, written by init

      [apps]
      add = []                     # catalog app ids on top of the setup's
      remove = []
      [packages]                   # what no catalog app covers: pacman, flatpak, winget
      [services]                   # system, user
      [files]
      keep = []                    # /etc paths whose difference is intended; the content is not copied
      [settings]
      add = []                     # "<app>/<path>": a setting the catalog does not list
      remove = []                  # "<app>/<path>": a stored setting this device does not take

  A missing overlay is an empty one. On Windows only the apps with an `install.windows` count.
- `settings/<app>/<path>`, the settings class: one copy per file whatever the OS, keyed by the catalog app and the
  path inside its location. A path in the catalog's `files.encrypted` is stored as `<path>.age`.

## Settings, chezmoi and age

Each run renders a chezmoi source directory from the store into a temporary folder, placing every file at the
app's location on this OS as the catalog's `locations` says, and lets chezmoi compare, apply, encrypt and decrypt.
chezmoi's built-in age is used, one identity per device, made by `init`; a secret is encrypted to every device's
`age_recipient`, and `rekey` re-encrypts the store after a device joins. No age binary is needed.

| where | what |
|---|---|
| `HUMNO_STATE`, else `%LOCALAPPDATA%/humno`, `$XDG_STATE_HOME/humno` or `~/.local/state/humno` | `setup.toml`, `age.key` (never in git), chezmoi's state |
| `HUMNO_DEVICE`, `HUMNO_DATA`, `HUMNO_CATALOG`, `HUMNO_CHEZMOI` | override `setup.toml`, so `status` runs without `init` |

## Building

Clone with `git clone --recursive`: `installer/` is [humno/installer](https://github.com/humno/installer) pinned
to one commit, and its core, its vendored libraries and its catalog are what this tool builds on and reads. Build
and test as CI does with `sh tools/in-container.sh sh ci/build-and-test.sh` (Linux with sanitizers, Windows through
wine, static musl) and `HUMNO_DOCKERFILE=arch.Dockerfile sh tools/in-container.sh sh ci/test-arch.sh` (real pacman
and systemctl). `sh tools/fetch-chezmoi.sh` downloads the pinned chezmoi into `build/tools/`, checked against
`ci/chezmoi.sha256`.
