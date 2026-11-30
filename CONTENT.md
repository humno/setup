## What it does

`humno-setup` compares one device with what its data repo says it should be, the way `git status` compares a
worktree with a commit, and takes each difference either way: `keep` writes the machine's state into the device's
overlay, the settings store or the sync layout, `drop` puts the machine back. It runs natively on Windows and Linux and reads the
same [catalog](https://github.com/humno/catalog) as the [installer](https://github.com/humno/installer), whose core
it is built on.

    humno-setup init --device NAME --data DIR --catalog DIR [--chezmoi PATH] [--layout FILE]
                      remember this device, create its age key, write its recipient into its overlay
    humno-setup status            what differs between this machine and its overlay
    humno-setup keep <thing>      write the machine's state into the overlay or the settings store
    humno-setup drop <thing>      put the machine back to what the overlay and the store say
    humno-setup apply             write every stored setting onto this machine and link every carried path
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
| `undeclared` | `portable:`, `backup:` with no folder in the layout | the folder appended to the layout | refused |
| `unlinked` | `portable:`, `backup:` whose path on the machine is not a link to its synced folder | the machine's files moved into the synced folder, then linked | the machine's files moved aside (`<name>.humno-<time>`), then linked |
| `unshared` | `session:` a Claude Code project of a working directory on the drive, under this device's key | its files moved under the shared name, then this key linked to it | moved aside, then linked |
| `unlinked` | `session:` a shared Claude Code project without this device's key | the key linked | the key linked |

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
  path inside its location. A path in the catalog's `files.encrypted` is stored as `<path>.age`. A file that differs
  per OS is stored as `<path>.tmpl`, a chezmoi template (`{{ if eq .chezmoi.os "windows" }}...{{ end }}`): `drop`
  and `apply` render it, and `keep` refuses it, since it is edited in the store.

## Settings, chezmoi and age

Each run renders a chezmoi source directory from the store into a temporary folder, placing every file at the
app's location on this OS as the catalog's `locations` says, and lets chezmoi compare, apply, encrypt and decrypt.
chezmoi's built-in age is used, one identity per device, made by `init`; a secret is encrypted to every device's
`age_recipient`, and `rekey` re-encrypts the store after a device joins. No age binary is needed.

| where | what |
|---|---|
| `HUMNO_STATE`, else `%LOCALAPPDATA%/humno`, `$XDG_STATE_HOME/humno` or `~/.local/state/humno` | `setup.toml`, `age.key` (never in git), chezmoi's state |
| `HUMNO_DEVICE`, `HUMNO_DATA`, `HUMNO_CATALOG`, `HUMNO_CHEZMOI`, `HUMNO_LAYOUT` | override `setup.toml`, so `status` runs without `init` |

## App data and the layered sync

The catalog's `portable` paths (at the entry's `files.priority`) and `backup` paths (at priority 0, which the
layered sync keeps on the device and copies to the cluster per device) are carried as synced folders of
storage-compose's layered sync. Its layout, `drive-sync.toml` in its setup repo, is the file `--layout` names;
without one nothing is carried.

- Each carried path is the layout folder `App Data/<app>/<path>` (`App Data/<app>` for `.`). `keep` of an
  `undeclared` one appends `[folders."App Data/..."]` with its priority, and an `ignore` line for every more specific
  path of the app in another class, so a setting or a local folder inside it never leaves the device. A folder that
  is already in the layout is never rewritten: a priority changed in the dashboard stays.
- On this device the folder is at its `[devices.<device>.paths]` entry, else below the device's `root`; the device
  is found under its humno name. The app's path on the machine becomes a link to it: a symlink, a junction on
  Windows.
- A carried path below the threshold of this device's node, with no pin, would be handed off from the device:
  status notes it.
- Claude Code's `projects/` holds a folder per working directory, named by its path. A working directory below the
  drive root is shared as `drive-<the rest of its key>`, and each device links its own key to it, one mapping per
  root; the layout folder lets only `drive-*` through, so the links and the sessions of other folders stay local.

## Building

Clone with `git clone --recursive`: `installer/` is [humno/installer](https://github.com/humno/installer) pinned
to one commit, and its core, its vendored libraries and its catalog are what this tool builds on and reads. Build
and test as CI does with `sh tools/in-container.sh sh ci/build-and-test.sh` (Linux with sanitizers, Windows through
wine, static musl) and `HUMNO_DOCKERFILE=arch.Dockerfile sh tools/in-container.sh sh ci/test-arch.sh` (real pacman
and systemctl). `tests/integration/carried.sh` carries Claude Code's projects and a template between two
throwaway devices and drives, on Linux in CI and natively on Windows: wine makes no junctions, so under wine the unit
tests that link are skipped. `sh tools/fetch-chezmoi.sh` downloads the pinned chezmoi into `build/tools/`, checked
against `ci/chezmoi.sha256`.
