#!/bin/sh
# Carries Claude Code's projects and a per-OS settings template between two throwaway devices, each with a drive of
# its own, the sync between the drives done by copying what the layout's ignore lines let through.
# Usage: carried.sh <humno-setup> <chezmoi>. HUMNO_TEST_RUNNER=wine runs a Windows build under wine;
# HUMNO_CARRIED_WORK names the throwaway folder instead of a new temporary one; HUMNO_CARRIED_DRIVES puts the drives
# in a folder of their own, on another file system to prove a move across them.
set -eu

humno_setup=$1
chezmoi=$2
runner=${HUMNO_TEST_RUNNER:-}
repository_root=$(cd "$(dirname "$0")/../.." && pwd)
fixture=$repository_root/tests/fixtures/settings
if [ -n "${HUMNO_CARRIED_WORK:-}" ]; then
    work=$HUMNO_CARRIED_WORK
    rm -rf "$work"
    mkdir -p "$work"
else
    work=$(mktemp -d "${TMPDIR:-/tmp}/humno-carried-XXXXXX")
fi
drives=$work/drives
if [ -n "${HUMNO_CARRIED_DRIVES:-}" ]; then
    drives=$HUMNO_CARRIED_DRIVES
    rm -rf "$drives"
fi
log=$work/output.log
trap 'rm -rf "$work" "$drives"' EXIT

unset HUMNO_DEVICE HUMNO_DATA HUMNO_CATALOG HUMNO_CHEZMOI HUMNO_LAYOUT XDG_STATE_HOME

fail() {
    printf 'carried.sh: %s\n' "$*" >&2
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

# wine sets USERPROFILE from its prefix whatever the caller exports, so each device is a prefix of its own.
home_of() {
    if [ "$runner" = wine ]; then
        echo "$work/$1/wine/drive_c/users/$(id -un)"
    else
        echo "$work/$1/home"
    fi
}

run_on_device() {
    device=$1
    shift
    home=$(home_of "$device")
    printf '$ [%s] humno-setup %s\n' "$device" "$*" >>"$log"
    status=0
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
    ) >"$work/last.log" 2>&1 || status=$?
    cat "$work/last.log" >>"$log"
    return $status
}

on_device() {
    run_on_device "$@" || fail "humno-setup $* failed"
}

expect_refused() {
    if run_on_device "$@"; then
        fail "humno-setup $* was not refused"
    fi
}

expect_line() {
    grep -q "$1" "$work/last.log" || fail "expected '$1' in: $(cat "$work/last.log")"
}

expect_no_line() {
    if grep -q "$1" "$work/last.log"; then
        fail "expected no '$1' in: $(cat "$work/last.log")"
    fi
}

# Claude Code's key of a path below the device's drive root, as humno-setup spells the root.
key_of() {
    printf '%s/%s' "$(native "$drives/$1" | tr '\\' '/')" "$2" | sed 's/[^A-Za-z0-9]/-/g'
}

projects=App\ Data/claude-code/projects

mkdir -p "$work/catalog" "$work/data/devices" "$work/data/settings/claude-code"
cp -R "$fixture/catalog/." "$work/catalog/"
cp -R "$fixture/data/setups" "$work/data/"
cat >"$work/data/settings/claude-code/settings.json.tmpl" <<'EOF'
{ "shell": "{{ if eq .chezmoi.os "windows" }}powershell{{ else }}sh{{ end }}" }
EOF
{
    printf '# the layout, kept as written\n'
    for device in one two; do
        printf "[devices.%s]\nid = \"%s\"\nroot = '%s'\njoined = true\n\n" "$device" "$device" \
            "$(native "$drives/$device")"
    done
} >"$work/drive-sync.toml"
for device in one two; do
    mkdir -p "$drives/$device" "$work/$device/state"
    if [ "$runner" = wine ]; then
        WINEPREFIX="$work/$device/wine" wineboot --init >/dev/null 2>&1
    fi
    mkdir -p "$(home_of $device)/AppData/Roaming" "$(home_of $device)/AppData/Local"
    printf 'setup = "workstation"\n\n[apps]\nadd = ["claude-code"]\n' >"$work/data/devices/$device.toml"
done
data=$(native "$work/data")
catalog=$(native "$work/catalog")
layout=$(native "$work/drive-sync.toml")
chezmoi_native=$(native "$chezmoi")

for device in one two; do
    on_device $device init --device $device --data "$data" --catalog "$catalog" --chezmoi "$chezmoi_native" \
        --layout "$layout"
done

project_one=$(key_of one Documents/compose)
home_one=$(home_of one)
mkdir -p "$home_one/.claude/projects/$project_one/memory" "$home_one/.claude/projects/C--elsewhere"
printf '{"type":"user"}\n' >"$home_one/.claude/projects/$project_one/session-a.jsonl"
printf -- '- remembered\n' >"$home_one/.claude/projects/$project_one/memory/MEMORY.md"
printf '{"type":"user"}\n' >"$home_one/.claude/projects/C--elsewhere/session-b.jsonl"

on_device one status
expect_line 'undeclared *portable:claude-code/projects/'
on_device one keep portable:claude-code/projects/
grep -q '^\[folders."App Data/claude-code/projects"\]$' "$work/drive-sync.toml" || fail "keep wrote no layout table"
grep -q '"!/drive-\*",' "$work/drive-sync.toml" || fail "the layout table does not let shared names through"
head -n 1 "$work/drive-sync.toml" | grep -q 'kept as written' || fail "the layout lost its first line"

on_device one status
expect_line 'unlinked *portable:claude-code/projects/'
on_device one keep portable:claude-code/projects/
[ -f "$drives/one/$projects/$project_one/session-a.jsonl" ] || fail "the sessions were not moved onto the drive"
[ -f "$home_one/.claude/projects/$project_one/session-a.jsonl" ] || fail "projects/ does not lead to the drive"

on_device one status
expect_line "unshared *session:$project_one"
expect_no_line 'session:C--elsewhere'
on_device one keep "session:$project_one"
[ -f "$drives/one/$projects/drive-Documents-compose/memory/MEMORY.md" ] || fail "the project was not shared"
[ -f "$home_one/.claude/projects/$project_one/session-a.jsonl" ] || fail "the alias does not lead to the project"

on_device one status
expect_no_line 'portable:'
expect_no_line 'session:'
expect_line 'absent *setting:claude-code/settings.json'

mkdir -p "$drives/two/$projects"
cp -R "$drives/one/$projects/drive-Documents-compose" "$drives/two/$projects/"

on_device two apply
expect_line 'linked 1 carried path'
expect_line 'linked 1 shared Claude project'
project_two=$(key_of two Documents/compose)
home_two=$(home_of two)
[ -f "$home_two/.claude/projects/$project_two/memory/MEMORY.md" ] || fail "two does not see the shared project"
case $humno_setup in
    *.exe) shell=powershell ;;
    *) shell=sh ;;
esac
grep -q "\"shell\": \"$shell\"" "$home_two/.claude/settings.json" || fail "the template was not rendered for this OS"

on_device two status
expect_no_line 'portable:'
expect_no_line 'session:'
expect_no_line 'setting:claude-code'

printf '{ "shell": "changed" }\n' >"$home_two/.claude/settings.json"
on_device two status
expect_line 'modified *setting:claude-code/settings.json'
expect_refused two keep setting:claude-code/settings.json
expect_line 'is a template, which keep cannot write back'
on_device two drop setting:claude-code/settings.json
grep -q "\"shell\": \"$shell\"" "$home_two/.claude/settings.json" || fail "drop did not render the template again"
echo "carried integration: passed"
