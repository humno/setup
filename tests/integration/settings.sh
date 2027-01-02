#!/bin/sh
# Carries settings between two throwaway devices with the real chezmoi: keep, encrypt, rekey, apply, drop.
# Usage: settings.sh <humno-setup> <chezmoi>. HUMNO_TEST_RUNNER=wine runs a Windows build under wine;
# HUMNO_SETTINGS_WORK names the throwaway folder (homes, states, data) instead of a new temporary one.
set -eu

humno_setup=$1
chezmoi=$2
runner=${HUMNO_TEST_RUNNER:-}
repository_root=$(cd "$(dirname "$0")/../.." && pwd)
fixture=$repository_root/tests/fixtures/settings
if [ -n "${HUMNO_SETTINGS_WORK:-}" ]; then
    work=$HUMNO_SETTINGS_WORK
    rm -rf "$work"
    mkdir -p "$work"
else
    work=$(mktemp -d "${TMPDIR:-/tmp}/humno-settings-XXXXXX")
fi
log=$work/output.log

# A wine server outlives its last program for a moment and still writes its prefix, so each is stopped first.
clean_up() {
    for prefix in "$work"/*/wine; do
        [ -d "$prefix" ] || continue
        WINEPREFIX=$prefix wineserver --kill || true
        WINEPREFIX=$prefix wineserver --wait
    done
    rm -rf "$work"
}
trap clean_up EXIT

unset HUMNO_DEVICE HUMNO_DATA HUMNO_CATALOG HUMNO_CHEZMOI XDG_STATE_HOME

fail() {
    printf 'settings.sh: %s\n' "$*" >&2
    echo "--- output so far:" >&2
    cat "$log" >&2
    exit 1
}

native() {
    if [ "$runner" = wine ]; then
        winepath -w "$1" 2>/dev/null
    elif command -v cygpath >/dev/null 2>&1; then
        cygpath -m "$1"
    else
        echo "$1"
    fi
}

case $humno_setup in
    *.exe) code_folder=AppData/Roaming/Code/User ;;
    *) code_folder=.config/Code/User ;;
esac
git_folder=.config/git

# wine sets USERPROFILE and APPDATA from its prefix whatever the caller exports, so each device is a prefix of its own.
home_of() {
    if [ "$runner" = wine ]; then
        echo "$work/$1/wine/drive_c/users/$(id -un)"
    else
        echo "$work/$1/home"
    fi
}

on_device() {
    device=$1
    shift
    home=$(home_of "$device")
    printf '$ [%s] humno-setup %s\n' "$device" "$*" >>"$log"
    (
        if [ "$runner" = wine ]; then
            export WINEPREFIX="$work/$device/wine"
        else
            export HOME="$(native "$home")"
            export USERPROFILE="$(native "$home")"
            export APPDATA="$(native "$home/AppData/Roaming")"
            export LOCALAPPDATA="$(native "$home/AppData/Local")"
        fi
        export HUMNO_STATE="$(native "$work/$device/state")"
        $runner "$humno_setup" "$@"
    ) >"$work/last.log" 2>&1 || {
        cat "$work/last.log" >>"$log"
        fail "humno-setup $* failed on $device"
    }
    cat "$work/last.log" >>"$log"
}

expect_line() {
    grep -q "$1" "$work/last.log" || fail "expected '$1' in: $(cat "$work/last.log")"
}

expect_no_setting() {
    if grep -q "setting:" "$work/last.log"; then
        fail "expected no setting difference in: $(cat "$work/last.log")"
    fi
}

expect_same() {
    cmp -s "$(home_of one)/$1" "$(home_of two)/$1" || fail "$1 differs between the devices"
}

mkdir -p "$work/catalog" "$work/data/devices"
cp -R "$fixture/catalog/." "$work/catalog/"
cp -R "$fixture/data/setups" "$work/data/"
for device in one two; do
    mkdir -p "$work/$device"
    if [ "$runner" = wine ]; then
        WINEPREFIX="$work/$device/wine" wineboot --init >/dev/null 2>&1
    fi
    mkdir -p "$(home_of $device)/AppData/Roaming" "$(home_of $device)/AppData/Local" "$work/$device/state"
    printf 'setup = "workstation"\n' >"$work/data/devices/$device.toml"
done
data=$(native "$work/data")
catalog=$(native "$work/catalog")
chezmoi_native=$(native "$chezmoi")

on_device one init --device one --data "$data" --catalog "$catalog" --chezmoi "$chezmoi_native"
grep -q '^age_recipient = "age1' "$work/data/devices/one.toml" || fail "init wrote no recipient for one"

home_one=$(home_of one)
mkdir -p "$home_one/$code_folder" "$home_one/$git_folder"
printf '{ "editor.fontSize": 14 }\n' >"$home_one/$code_folder/settings.json"
printf 'token=one-secret\n' >"$home_one/$git_folder/credentials"

on_device one status
expect_line 'new *setting:visual-studio-code/settings.json'
expect_line 'new *setting:git/credentials'
on_device one keep setting:visual-studio-code/settings.json
on_device one keep setting:git/credentials
[ -f "$work/data/settings/visual-studio-code/settings.json" ] || fail "the plain setting was not stored"
head -n 1 "$work/data/settings/git/credentials.age" | grep -q 'BEGIN AGE ENCRYPTED FILE' ||
    fail "the secret was not stored as age ciphertext"
if grep -q 'one-secret' "$work/data/settings/git/credentials.age"; then
    fail "the secret was stored in plain text"
fi
on_device one status
expect_no_setting

on_device two init --device two --data "$data" --catalog "$catalog" --chezmoi "$chezmoi_native"
on_device one rekey
expect_line 'encrypted 1 secret'

on_device two apply
expect_line 'applied 2 settings'
expect_same "$code_folder/settings.json"
expect_same "$git_folder/credentials"
if [ -z "$runner" ] && [ "$(uname -s)" = Linux ]; then
    [ "$(stat -c %a "$(home_of two)/$git_folder/credentials")" = 600 ] || fail "the applied secret is not owner-only"
fi
on_device two status
expect_no_setting

home_two=$(home_of two)
printf '{ "editor.fontSize": 20 }\n' >"$home_two/$code_folder/settings.json"
on_device two status
expect_line 'modified *setting:visual-studio-code/settings.json'
on_device two drop setting:visual-studio-code/settings.json
expect_same "$code_folder/settings.json"

rm "$home_two/$git_folder/credentials"
on_device two status
expect_line 'absent *setting:git/credentials'
on_device two keep setting:git/credentials
grep -q 'git/credentials' "$work/data/devices/two.toml" || fail "keep of an absent setting did not remove it"

if grep -r -q 'AGE-SECRET-KEY' "$work/data" "$log"; then
    fail "an age identity reached the output or the data repo"
fi
echo "settings integration: passed"
