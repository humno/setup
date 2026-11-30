#!/bin/sh
set -eu
# Git Bash prints /f/... for pwd, which Docker Desktop cannot mount; pwd -W prints F:/...
repository_root=$(cd "$(dirname "$0")/.." && (pwd -W 2>/dev/null || pwd))
dockerfile=${HUMNO_DOCKERFILE:-Dockerfile}
tag=humno-setup-$(echo "$dockerfile" | tr 'A-Z.' 'a-z-')
docker build --quiet --file "$repository_root/ci/$dockerfile" --tag "$tag" "$repository_root/ci" >/dev/null
MSYS_NO_PATHCONV=1 docker run --rm --volume "$repository_root:/work" --workdir /work "$tag" "$@"
