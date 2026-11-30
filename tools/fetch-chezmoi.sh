#!/bin/sh
set -eu
# The pinned chezmoi for tests on the host, checked against ci/chezmoi.sha256; never installed system-wide.
repository_root=$(cd "$(dirname "$0")/.." && pwd)
target="$repository_root/build/tools"
mkdir -p "$target"
cd "$target"
for archive in $(awk '{print $2}' "$repository_root/ci/chezmoi.sha256"); do
    version=$(echo "$archive" | cut -d_ -f2)
    [ -f "$archive" ] || curl --fail --silent --show-error --location --remote-name \
        "https://github.com/twpayne/chezmoi/releases/download/v$version/$archive"
done
sha256sum --check "$repository_root/ci/chezmoi.sha256"
case "$(uname -s)" in
    MINGW* | MSYS* | CYGWIN*) unzip -o -q chezmoi_*_windows_amd64.zip chezmoi.exe && echo "$target/chezmoi.exe" ;;
    *) tar -xzf chezmoi_*_linux_amd64.tar.gz chezmoi && echo "$target/chezmoi" ;;
esac
