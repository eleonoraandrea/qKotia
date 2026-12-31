#!/usr/bin/env bash
# docker.sh linux|windows [part...]: builds a package of qKotia in the right build system, see README.md.
# JOBS=<number> in front of it limits how many compilers run at the same time. Normally it is one for each processor core.
export LC_ALL=C.UTF-8
set -euo pipefail

cd "$(dirname "$0")/../.."
system=${1:-}
case "$system" in
  linux|windows) ;;
  *)
    echo "docker.sh linux|windows [part...]" >&2
    exit 1
    ;;
esac

# All files in a package get the time of the commit
SOURCE_DATE_EPOCH=${SOURCE_DATE_EPOCH:-$(git log -1 --format=%ct)}

contrib/release/run.sh "$system-system" \
  docker build --tag "qkotia-build-$system" --file "contrib/release/$system.Dockerfile" contrib/release
docker run --rm --user "$(id -u):$(id -g)" --volume "$PWD:/src" \
  --env SOURCE_DATE_EPOCH="$SOURCE_DATE_EPOCH" --env JOBS --env GITHUB_ACTIONS \
  "qkotia-build-$system" contrib/release/build.sh "$@"
