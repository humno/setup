#!/bin/sh
# Runs humno-setup against the real pacman and systemctl of a throwaway Arch container: status, keep and drop.
set -eu

binary=$(realpath "$1")
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
catalog=$work/catalog
data=$work/data
overlay=$data/devices/container.toml

fail() {
    echo "FAIL: $*" >&2
    cat "$work/status.txt" >&2 || true
    exit 1
}

install_package() {
    pacman -S --noconfirm --needed --disable-download-timeout "$1" >/dev/null
}

status() {
    "$binary" status >"$work/status.txt" 2>&1 || fail "status exited with $?"
}

shows() {
    grep -Eq "^$1 +$2( |\$)" "$work/status.txt"
}

humno() {
    "$binary" "$@" >"$work/action.txt" 2>&1 || { cat "$work/action.txt" >&2; fail "humno-setup $* exited with $?"; }
}

mkdir -p "$catalog/curated/apps" "$catalog/curated/distros" "$catalog/curated/window-managers" \
    "$catalog/curated/bootloaders" "$catalog/generated/apps" "$data/setups" "$data/devices" "$work/state"
printf '%s\n' 'id = "git"' 'name = "Git"' 'category = "development"' '' '[install.arch]' 'packages = ["git"]' \
    >"$catalog/curated/apps/git.toml"
printf '%s\n' 'id = "arch"' 'name = "Arch Linux"' 'package_manager = "pacman"' >"$catalog/curated/distros/arch.toml"
printf '%s\n' 'id = "grub"' 'name = "GRUB"' 'mkconfig_command = "grub-mkconfig -o /boot/grub/grub.cfg"' \
    >"$catalog/curated/bootloaders/grub.toml"
printf '%s\n' 'distro = "arch"' 'apps = ["git"]' >"$data/setups/integration.toml"
printf '%s\n' 'setup = "integration"' >"$overlay"
export HUMNO_STATE="$work/state" HUMNO_DATA="$data" HUMNO_CATALOG="$catalog" HUMNO_DEVICE=container

status
echo "clean container:"
cat "$work/status.txt"

install_package tree
status
shows extra package:tree || fail "a package installed by hand is not extra"
humno keep package:tree
grep -q '"tree"' "$overlay" || fail "keep package:tree did not write the overlay"
status
shows extra package:tree && fail "a kept package is still extra"
echo "ok: keep package:tree"

install_package which
status
shows extra package:which || fail "which is not extra"
humno drop package:which
pacman -Q which >/dev/null 2>&1 && fail "drop package:which left it installed"
echo "ok: drop package:which"

echo '# humno-setup integration' >>/etc/pacman.conf
status
shows changed file:/etc/pacman.conf || fail "an edited pacman.conf is not changed"
humno keep file:/etc/pacman.conf
grep -q '"/etc/pacman.conf"' "$overlay" || fail "keep file:/etc/pacman.conf did not write the overlay"
status
shows changed file:/etc/pacman.conf && fail "a kept file is still changed"
echo "ok: keep file:/etc/pacman.conf"

pacman -Sw --noconfirm --disable-download-timeout pacman >/dev/null
echo '# humno-setup integration' >>/etc/makepkg.conf
status
shows changed file:/etc/makepkg.conf || fail "an edited makepkg.conf is not changed"
humno drop file:/etc/makepkg.conf
grep -q 'humno-setup integration' /etc/makepkg.conf && fail "drop file:/etc/makepkg.conf did not restore it"
echo "ok: drop file:/etc/makepkg.conf"

rm -f /var/cache/pacman/pkg/filesystem-*
status
shows changed file:/etc/shells || fail "the container's /etc/shells is not changed"
"$binary" drop file:/etc/shells >"$work/action.txt" 2>&1 && fail "drop restored a file whose package is not cached"
grep -q "is not in the package cache" "$work/action.txt" || fail "the refusal does not say the package is not cached"
echo "ok: drop of an uncached file is refused"

echo 'humno=test' >/etc/humno-test.conf
status
shows unowned file:/etc/humno-test.conf || fail "a file no package owns is not unowned"
humno drop file:/etc/humno-test.conf
[ -e /etc/humno-test.conf ] && fail "drop file:/etc/humno-test.conf did not delete it"
echo "ok: drop of an unowned file"

systemctl enable systemd-networkd.socket >/dev/null 2>&1
systemctl enable systemd-networkd-varlink.socket >/dev/null 2>&1
status
shows enabled service:systemd-networkd.socket || fail "a unit enabled by hand is not enabled"
humno keep service:systemd-networkd.socket
grep -q '"systemd-networkd.socket"' "$overlay" || fail "keep service: did not write the overlay"
humno drop service:systemd-networkd-varlink.socket
[ "$(systemctl is-enabled systemd-networkd-varlink.socket 2>/dev/null)" = enabled ] && fail "drop left the unit enabled"
status
shows enabled service:systemd-networkd.socket && fail "a kept unit is still enabled"
shows enabled service:systemd-networkd-varlink.socket && fail "a dropped unit is still enabled"
echo "ok: keep and drop of a service"

echo "arch integration: all passed"
